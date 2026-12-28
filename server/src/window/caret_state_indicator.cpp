#include "window/caret_state_indicator.h"
#include "english/commit_gloss.h"
#include "config/ime_config.h"
#include "defines/globals.h"
#include "skin/candidate_skin_catalog.h"
#include "utils/common_utils.h"
#include "utils/window_utils.h"
#include "window/small_windows.h"
#include "window/candidate_skin_palette.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <optional>

namespace
{
constexpr UINT_PTR kHideTimer = 1;
constexpr UINT kHideDelayMs = 1500;
constexpr int kCaretGapDip = 6;
constexpr int kCaretLineHeightDip = 24;
constexpr int kFontSizeDip = 20;

struct PaletteCache
{
    std::string skinId;
    std::string textColor;
    bool light = false;
    std::string layout;
    uint64_t revision = 0;
    CandidateSkinPalette palette{};
    bool valid = false;
};

PaletteCache g_paletteCache;

// Mirrors CandidatePresenter::ApplySkin so the badge matches the candidate
// window. Called from Show only: Paint must stay free of disk I/O.
void RefreshPalette()
{
    const bool light = ResolveConfiguredTheme(GetConfiguredThemeCand()) == "light";
    const std::string skinId = GetConfiguredCandidateSkin();
    const std::string textColor = GetConfiguredCandidateTextColor();
    const std::string layout = GetConfiguredCandidateWindowLayout();
    const uint64_t revision = GetCandidateSkinReloadRevision();
    if (g_paletteCache.valid && g_paletteCache.skinId == skinId && g_paletteCache.textColor == textColor &&
        g_paletteCache.light == light && g_paletteCache.layout == layout && g_paletteCache.revision == revision)
        return;

    // 外部皮肤在当前布局/主题下不生效时不套用，与两个候选窗后端同一条判定；
    // 布局因此要进缓存键，切换布局后徽标才会跟着回退。
    const std::filesystem::path skinsRoot = std::filesystem::path(CommonUtils::get_ime_data_path_w()) / L"skins";
    std::optional<CandidateSkinCatalog::Package> package;
    if (!CandidateSkinCatalog::IsBuiltIn(skinId))
        package = CandidateSkinCatalog::LoadSupported(skinsRoot, skinId, layout, light ? "light" : "dark");
    const CandidateSkinCatalog::CandidateColors *packageColors =
        package ? &(light ? package->light : package->dark) : nullptr;
    const CandidateSkinCatalog::Package baseLook =
        CandidateSkinCatalog::ResolveBuiltInLook(skinsRoot, package ? package->base : skinId);
    const CandidateSkinPalette resolved = ResolveCandidateSkinPalette(baseLook, light, textColor, packageColors);
    // GDI cannot blend with what is behind the window, so a translucent skin
    // surface is flattened onto its opaque built-in base.
    const CandidateSkinPalette opaqueBase = ResolveCandidateSkinPalette(baseLook, light, textColor);
    g_paletteCache = {skinId, textColor, light,
                      layout, revision,  FlattenCandidateSkinPaletteForGdi(resolved, opaqueBase.surface),
                      true};
}

struct State
{
    FanyImeUi::CaretStateBadge badge;
    UINT dpi = 96;
};

State g_state;

HWND g_glossOwner = nullptr;
constexpr UINT kGlossFormat = DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL;
constexpr UINT_PTR kGlossTimer = 2;

HFONT GlossFont(UINT dpi)
{
    return CreateFontW(-MulDiv(15, static_cast<int>(dpi), 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                       L"Microsoft YaHei UI");
}

int PixelSize(int dip, UINT dpi)
{
    return dip == 0 ? 0 : (std::max)(1, static_cast<int>(std::lround(dip * static_cast<double>(dpi) / 96.0)));
}

bool PositionWindow(HWND hwnd, POINT caret, bool topmost, bool show)
{
    const float scale = GetScaleForPoint(caret);
    g_state.dpi = static_cast<UINT>(std::lround((scale > 0.0f ? scale : 1.0f) * 96.0f));
    if (g_glossOwner)
    {
        MONITORINFO monitor{sizeof(monitor)};
        if (!GetMonitorInfoW(MonitorFromPoint(caret, MONITOR_DEFAULTTONULL), &monitor))
            return false;
        const RECT &work = monitor.rcWork;
        const auto &text = g_state.badge.text;
        const int padding = PixelSize(8, g_state.dpi);
        const int limit = (std::min)(PixelSize(520, g_state.dpi), static_cast<int>(work.right - work.left));
        if (limit <= 2 * padding)
            return false;
        RECT bounds{0, 0, limit - 2 * padding, 0};
        HDC dc = GetDC(hwnd);
        if (!dc)
            return false;
        HFONT font = GlossFont(g_state.dpi);
        auto old = font ? SelectObject(dc, font) : nullptr;
        const int measured = DrawTextW(dc, text.c_str(), -1, &bounds, kGlossFormat | DT_CALCRECT);
        if (old)
            SelectObject(dc, old);
        if (font)
            DeleteObject(font);
        ReleaseDC(hwnd, dc);
        if (!measured)
            return false;
        const int width = (std::min)(limit, static_cast<int>(bounds.right) + 2 * padding);
        const int height = (std::min)(measured + 2 * PixelSize(4, g_state.dpi),
                                      static_cast<int>(work.bottom - work.top));
        const auto pos = MsimeGloss::Place(caret.x, caret.y, width, height, PixelSize(5, g_state.dpi),
                                           work.left, work.top, work.right, work.bottom);
        HWND after = topmost ? HWND_TOPMOST : HWND_TOP;
        if (::global_hwnd && IsWindow(::global_hwnd) &&
            ((GetWindowLongPtrW(::global_hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0) == topmost)
            after = ::global_hwnd;
        return SetWindowPos(hwnd, after, pos.x, pos.y, width, height,
                            SWP_NOACTIVATE | (show ? SWP_SHOWWINDOW : 0)) != FALSE;
    }
    const int height = PixelSize(FanyImeUi::kCaretStateBadgeHeightDip, g_state.dpi);
    const int width = g_state.badge.HasModeSlot()
                          ? PixelSize(FanyImeUi::kCaretStatePunctuationSlotWidthDip, g_state.dpi) +
                                PixelSize(FanyImeUi::kCaretStatePunctuationModeGapDip, g_state.dpi) +
                                PixelSize(FanyImeUi::kCaretStatePunctuationModeSlotWidthDip, g_state.dpi)
                          : PixelSize(FanyImeUi::CaretStateBadgeWidthDip(g_state.badge), g_state.dpi);
    const int gap = PixelSize(kCaretGapDip, g_state.dpi);
    const int caretLineHeight = PixelSize(kCaretLineHeightDip, g_state.dpi);

    RECT work{};
    MONITORINFO info{sizeof(info)};
    const HMONITOR monitor = MonitorFromPoint(caret, MONITOR_DEFAULTTONEAREST);
    if (monitor && GetMonitorInfoW(monitor, &info))
        work = info.rcWork;
    else
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);

    const std::string &position = GetConfiguredCaretStateIndicatorPosition();
    const std::optional<int> y = FanyImeUi::CaretStateIndicatorPlacementY(
        FanyImeUi::IsBelowCaretPosition(position), caret.y, height, caretLineHeight, gap, work.top, work.bottom);
    if (!y)
        return false;
    const int preferredX = FanyImeUi::CaretStateIndicatorX(position, caret.x, width, gap);
    const int x = (std::max)(static_cast<int>(work.left), (std::min)(preferredX, static_cast<int>(work.right) - width));
    const UINT flags = SWP_NOACTIVATE | (show ? SWP_SHOWWINDOW : 0);
    // Slot the badge directly beneath the candidate host so an overlapping
    // candidate window always stays on top. Only when both share a z-band:
    // inserting after a window in the other band would move the badge across it.
    HWND insertAfter = topmost ? HWND_TOPMOST : HWND_TOP;
    const HWND candidate = ::global_hwnd;
    if (candidate && candidate != hwnd && IsWindow(candidate) &&
        ((GetWindowLongPtrW(candidate, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0) == topmost)
        insertAfter = candidate;
    return SetWindowPos(hwnd, insertAfter, x, *y, width, height, flags) != FALSE;
}

void DrawSlot(HDC dc, const wchar_t *text, int length, RECT rect)
{
    DrawTextW(dc, text, length, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}
} // namespace

namespace CaretStateIndicator
{
bool HasGloss()
{
    return g_glossOwner != nullptr;
}

bool ShowGloss(HWND hwnd, const ShowRequest &request, bool topmost)
{
    Hide(hwnd);
    g_glossOwner = request.glossOwner;
    g_state.badge = request.badge;
    RefreshPalette();
    if (!PositionWindow(hwnd, request.caret, topmost, true) || !SetTimer(hwnd, kGlossTimer, 100, nullptr))
    {
        Hide(hwnd);
        return false;
    }
    InvalidateRect(hwnd, nullptr, FALSE);
    return true;
}

bool Show(HWND hwnd, const FanyImeUi::CaretStateBadge &badge, POINT caret, bool topmost)
{
    if (!hwnd || !IsWindow(hwnd) || badge.text.empty())
        return false;

    if (HasGloss())
        Hide(hwnd);
    g_state.badge = badge;
    RefreshPalette();
    if (!PositionWindow(hwnd, caret, topmost, true))
    {
        Hide(hwnd);
        return false;
    }
    // Re-arming restarts the countdown when switches arrive in quick succession.
    SetTimer(hwnd, kHideTimer, kHideDelayMs, nullptr);
    InvalidateRect(hwnd, nullptr, FALSE);
    return true;
}

bool Reposition(HWND hwnd, POINT caret, bool topmost)
{
    if (!hwnd || !IsWindow(hwnd) || !IsWindowVisible(hwnd) || !PositionWindow(hwnd, caret, topmost, false))
        return false;
    InvalidateRect(hwnd, nullptr, FALSE);
    return true;
}

void Hide(HWND hwnd)
{
    if (!hwnd)
        return;
    KillTimer(hwnd, kHideTimer);
    KillTimer(hwnd, kGlossTimer);
    if (HasGloss())
    {
        g_glossOwner = nullptr;
        g_state.badge.text.clear();
    }
    ShowWindow(hwnd, SW_HIDE);
}

bool HandleTimer(HWND hwnd, WPARAM timerId)
{
    if (HasGloss())
    {
        // The timer only checks focus and settings. There is no display timeout.
        if (timerId == kGlossTimer && (GetForegroundWindow() != g_glossOwner || !CommitPreviewEnabled()))
        {
            Hide(hwnd);
            return true;
        }
        return false;
    }
    if (timerId != kHideTimer)
        return false;
    Hide(hwnd);
    return true;
}

void Paint(HWND hwnd, HDC dc)
{
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const CandidateSkinPalette palette =
        g_paletteCache.valid ? g_paletteCache.palette : ResolveCandidateSkinPalette("fluent", false, "auto");
    HBRUSH background = CreateSolidBrush(FlattenCandidateColor(palette.surface, palette.surface));
    FillRect(dc, &rc, background);
    DeleteObject(background);
    HBRUSH border = CreateSolidBrush(FlattenCandidateColor(palette.border, palette.surface));
    FrameRect(dc, &rc, border);
    DeleteObject(border);

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, FlattenCandidateColor(palette.text, palette.surface));
    if (HasGloss())
    {
        HFONT hintFont = GlossFont(g_state.dpi);
        auto old = hintFont ? SelectObject(dc, hintFont) : nullptr;
        InflateRect(&rc, -PixelSize(8, g_state.dpi), -PixelSize(4, g_state.dpi));
        DrawTextW(dc, g_state.badge.text.c_str(), -1, &rc, kGlossFormat);
        if (old)
            SelectObject(dc, old);
        if (hintFont)
            DeleteObject(hintFont);
        return;
    }
    HFONT font =
        CreateFontW(-PixelSize(kFontSizeDip, g_state.dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
    const HGDIOBJ previousFont = font ? SelectObject(dc, font) : nullptr;

    const FanyImeUi::CaretStateBadge &badge = g_state.badge;
    if (badge.HasModeSlot())
    {
        RECT modeRect = rc;
        modeRect.left =
            (std::max)(rc.left, rc.right - PixelSize(FanyImeUi::kCaretStatePunctuationModeSlotWidthDip, g_state.dpi));
        RECT textRect = rc;
        textRect.right =
            (std::max)(rc.left, modeRect.left - PixelSize(FanyImeUi::kCaretStatePunctuationModeGapDip, g_state.dpi));
        DrawSlot(dc, badge.text.c_str(), static_cast<int>(badge.text.size()), textRect);
        DrawSlot(dc, &badge.mode, 1, modeRect);
    }
    else
    {
        DrawSlot(dc, badge.text.c_str(), static_cast<int>(badge.text.size()), rc);
    }

    if (previousFont)
        SelectObject(dc, previousFont);
    if (font)
        DeleteObject(font);
}
} // namespace CaretStateIndicator

#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>

// A receipt uses the otherwise unused keycode and wch
// of a move packet. It never transports text, only a length and an anchor.
namespace MsimeGloss
{
inline constexpr std::uint32_t kAnchor = 0x474C5353u;
inline bool Han(wchar_t ch)
{
    return (ch >= 0x3400 && ch <= 0x9fff) || (ch >= 0xf900 && ch <= 0xfaff);
}

inline constexpr std::size_t kMaxSentenceChars = 128;

inline bool Eligible(std::wstring_view word)
{
    if (word.empty() || word.size() > kMaxSentenceChars)
        return false;
    bool hasHan = false;
    for (wchar_t c : word)
    {
        if (Han(c))
            hasHan = true;
        else if (std::wstring_view(L" ，。？！、；：…,.?!;:‘’“”（）《》").find(c) == std::wstring_view::npos)
            return false;
    }
    return hasHan;
}
} // namespace MsimeGloss

#pragma once
#include "engine/contracts/commit_gloss.h"
#include <algorithm>
#include <string>
#include <utility>

namespace MsimeGloss
{
// Accessed only by the serialized IPC worker. Never read the host document.
struct Pending
{
    std::wstring word;
    std::uint64_t client = 0, epoch = 0, issued = 0;

    wchar_t punctuation = 0;

    void Stage(const std::wstring &value, std::uint64_t id, std::uint64_t session, std::uint64_t now)
    {
        *this = {};
        if (id && session && Eligible(value))
        {
            word = value;
            client = id;
            epoch = session;
            issued = now;
        }
    }

    std::wstring Take(std::uint64_t id, std::uint64_t session, size_t size, std::uint64_t now)
    {
        // TSF may append a punctuation mark to the Server's highlighted candidate.
        if (punctuation && size == word.size() + 1 && !word.empty())
            word.push_back(punctuation);
        const bool valid = id == client && session == epoch && word.size() == size && now - issued <= 900;
        std::wstring result;
        if (valid)
            result.swap(word);
        *this = {};
        return result;
    }
};

inline bool EndsSentence(wchar_t c)
{
    return std::wstring_view(L"。！？.!?").find(c) != std::wstring_view::npos;
}

// Only keep acknowledged commits from one focused editor. Never query surrounding text.
struct Sentence
{
    std::wstring text;
    std::uint64_t last = 0;
    std::uintptr_t owner = 0;

    std::wstring Append(const std::wstring &part, std::uintptr_t window, std::uint64_t now)
    {
        if (!window || !Eligible(part))
        {
            *this = {};
            return {};
        }
        if (window != owner || now - last > 30000 || text.size() + part.size() > kMaxSentenceChars)
            text.clear();
        owner = window;
        last = now;
        text += part;
        auto result = text;
        const auto stop = text.find_last_of(L"。！？.!?");
        if (stop != std::wstring::npos)
            text.erase(0, stop + 1);
        return result;
    }
};

// Only exact dictionary hits are presented as the translation of the full
// commit. A fallback gloss always names the part that actually matched.
template <class Lookup> std::wstring Resolve(std::wstring_view word, Lookup lookup)
{
    if (!Eligible(word))
        return {};
    while (!word.empty() && !Han(word.back()))
        word.remove_suffix(1);
    while (!word.empty() && !Han(word.front()))
        word.remove_prefix(1);
    const auto sense = [&](std::wstring_view query) {
        std::wstring gloss = lookup(std::wstring(query));
        const auto split = gloss.find_first_of(L";；\r\n");
        if (split != std::wstring::npos)
            gloss.resize(split);
        if (gloss.size() > 80)
            gloss = gloss.substr(0, 79) + L"…";
        return gloss;
    };
    auto full = sense(word);
    if (!full.empty())
        return L"(" + full + L")";
    const size_t maxSuffix = (std::min)(size_t{8}, word.size() - 1);
    for (size_t len = maxSuffix; len > 0; --len)
    {
        const auto suffix = word.substr(word.size() - len);
        auto gloss = sense(suffix);
        if (!gloss.empty())
            return std::wstring(suffix) + L" · " + gloss;
    }
    return {};
}

struct Position
{
    int x, y;
};

inline Position Place(int x, int bottom, int w, int h, int gap, int left, int top, int right, int low)
{
    const bool inlineFits = x + gap + w <= right;
    const int preferred = inlineFits ? bottom - h : bottom + gap;
    const int y = preferred + h <= low ? preferred : bottom - 2 * h - gap;
    return {std::clamp(inlineFits ? x + gap : right - w, left, (std::max)(left, right - w)),
            std::clamp(y, top, (std::max)(top, low - h))};
}
} // namespace MsimeGloss

#include "lyrics.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <optional>
#include <utility>

namespace {
std::optional<double> timestamp(std::wstring_view s) {
    size_t i{};
    const auto number = [&]() {
        int value{};
        const size_t start = i;
        while (i < s.size() && s[i] >= L'0' && s[i] <= L'9' && i - start < 4) {
            value = value * 10 + (s[i++] - L'0');
        }
        return i == start ? -1 : value;
    };
    const int minutes = number();
    if (minutes < 0 || i == s.size() || s[i++] != L':') return std::nullopt;
    const int seconds = number();
    if (seconds < 0 || seconds > 59) return std::nullopt;
    double result = 60.0 * minutes + seconds;
    if (i == s.size()) return result;
    if (s[i] != L'.' && s[i] != L':') return std::nullopt;
    const auto start = ++i;
    const int fraction = number();
    if (fraction < 0 || i != s.size()) return std::nullopt;
    result += fraction / std::pow(10.0, static_cast<double>(i - start));
    return result;
}
}

std::vector<Lyrics::Line> Lyrics::parse(std::wstring_view text) {
    std::vector<Line> result;
    while (!text.empty()) {
        const auto newline = text.find(L'\n');
        auto line = text.substr(0, newline);
        text.remove_prefix(newline == std::wstring_view::npos ? text.size() : newline + 1);
        if (line.ends_with(L'\r')) line.remove_suffix(1);
        std::vector<double> times;
        while (line.starts_with(L'[')) {
            const auto end = line.find(L']');
            if (end == std::wstring_view::npos) break;
            const auto time = timestamp(line.substr(1, end - 1));
            if (!time) break;
            times.push_back(*time);
            line.remove_prefix(end + 1);
        }
        if (times.empty()) continue;
        Line parsed{times.front(), {}, {}};
        for (size_t i = 0; i < line.size();) {
            if (line[i] == L'<') {
                const auto end = line.find_first_of(L"<>", i + 1);
                if (end != std::wstring_view::npos && line[end] == L'>') {
                    if (const auto at = timestamp(line.substr(i + 1, end - i - 1))) {
                        if (*at >= parsed.at && (parsed.cues.empty() || *at >= parsed.cues.back().at))
                            parsed.cues.push_back({parsed.text.size(), *at});
                        i = end + 1;
                        continue;
                    }
                }
            }
            parsed.text.push_back(line[i++]);
        }
        for (const auto at : times) {
            auto copy = parsed;
            copy.at = at;
            for (auto& cue : copy.cues) cue.at += at - parsed.at;
            result.push_back(std::move(copy));
        }
    }
    std::ranges::stable_sort(result, {}, &Line::at);
    return result;
}

std::vector<Lyrics::Word> Lyrics::timeWords(const Line& line, double nextAt) {
    std::vector<Word> words;
    // Leave room for a breath before the next line, but do not stretch over instrumental gaps.
    const double span = std::clamp(nextAt - line.at, 0.0, 6.0);
    const double estimatedEnd = line.at + span - std::min(0.35, span * 0.12);
    size_t cursor{};
    const auto space = [](wchar_t c) { return std::iswspace(c) || c == L'\u00A0'; };
    const auto append = [&](size_t end, double from, double until) {
        const auto first = words.size();
        while (cursor < end) {
            while (cursor < end && space(line.text[cursor])) ++cursor;
            if (cursor == end) break;
            words.push_back({cursor, from});
            while (cursor < end && !space(line.text[cursor])) ++cursor;
        }
        for (size_t i = first; i < words.size(); ++i)
            words[i].at = std::lerp(from, until, static_cast<double>(i - first) / (words.size() - first));
    };
    double from = line.at;
    for (const auto& cue : line.cues) {
        append(cue.offset, from, cue.at);
        from = cue.at;
    }
    append(line.text.size(), from, std::max(from, estimatedEnd));
    return words;
}

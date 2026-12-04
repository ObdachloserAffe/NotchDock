#include "lyrics.h"

#include <algorithm>
#include <cmath>
#include <optional>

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
        for (const auto time : times) result.push_back({time, std::wstring(line)});
    }
    std::ranges::stable_sort(result, {}, &Line::at);
    return result;
}

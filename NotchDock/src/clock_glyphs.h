#pragma once

#include <array>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>

namespace desktop_clock {

inline constexpr int width = 520;
inline constexpr int height = 132;
inline constexpr float dayWidth = 24;
inline constexpr float dayHeight = 34;
inline constexpr float dayGap = 15;
inline constexpr float dayStroke = 2.8f;
inline constexpr float dateEm = 18;
inline constexpr float timeEm = 20;
inline constexpr float detailTracking = 0.10f;

struct Segment { float x1, y1, x2, y2; };
struct Glyph {
    wchar_t letter;
    std::array<Segment, 8> lines;
    size_t count;
};

// Original single-stroke drawings on a 0–10 grid, with intentional breaks.
constexpr Glyph glyph(wchar_t letter, std::initializer_list<Segment> lines) {
    Glyph result{letter, {}, lines.size()};
    size_t i = 0;
    for (const auto& line : lines)
        result.lines[i++] = {line.x1 / 10, line.y1 / 10, line.x2 / 10, line.y2 / 10};
    return result;
}

inline constexpr auto glyphs = std::array{
    glyph(L'A', {{0,10,5,0}, {5,0,10,10}, {7.7f,8,8.5f,8}}),
    glyph(L'C', {{9,1,6,0}, {6,0,2,1.5f}, {2,1.5f,0,5}, {0,5,2,8.5f}, {2,8.5f,6,10}, {6,10,9,9}}),
    glyph(L'D', {{0,1.5f,0,8.3f}, {2.5f,0,5,0}, {5,0,8.5f,1.5f}, {8.5f,1.5f,10,5},
                 {10,5,8.5f,8.5f}, {8.5f,8.5f,5,10}, {5,10,2.5f,10}}),
    glyph(L'E', {{0,0,0,10}, {0,0,10,0}, {2,5,8,5}, {0,10,10,10}}),
    glyph(L'F', {{0,10,0,0}, {0,0,10,0}, {3,5,8.5f,5}}),
    glyph(L'G', {{9,1,6,0}, {6,0,2,1.5f}, {2,1.5f,0,5}, {0,5,2,8.5f}, {2,8.5f,6,10},
                 {6,10,10,8.8f}, {10,8.8f,10,5.5f}, {10,5.5f,6.6f,5.5f}}),
    glyph(L'H', {{0,0,0,10}, {10,0,10,10}, {2.5f,5,10,5}}),
    glyph(L'I', {{5,0,5,10}}),
    glyph(L'M', {{0,10,0,0}, {0,0,5,5.5f}, {5,5.5f,10,0}, {10,0,10,10}}),
    glyph(L'N', {{0,10,0,0}, {0,0,10,10}, {10,10,10,2.3f}}),
    glyph(L'O', {{2,1,5,0}, {5,0,8,1}, {8,1,10,4}, {10,4,10,6}, {10,6,8,9},
                 {8,9,5,10}, {5,10,1,8}, {1,8,0,4}}),
    glyph(L'R', {{0,10,0,0}, {0,0,6.5f,0}, {6.5f,0,9.5f,1.5f}, {9.5f,1.5f,9.5f,3.8f},
                 {9.5f,3.8f,6.5f,5}, {6.5f,5,3.2f,5}, {6.5f,6.5f,10,10}}),
    glyph(L'S', {{9,1,6,0}, {6,0,2,0.8f}, {2,0.8f,0.5f,3}, {0.5f,3,2,4.7f}, {2,4.7f,8.2f,5.5f},
                 {8.2f,5.5f,10,7.5f}, {10,7.5f,7.2f,10}, {7.2f,10,0,9}}),
    glyph(L'T', {{0,0,10,0}, {5,2.4f,5,10}}),
    glyph(L'U', {{0,0,0,7}, {0,7,2.3f,9.3f}, {2.3f,9.3f,5,10}, {5,10,7.7f,9.3f},
                 {7.7f,9.3f,10,7}, {10,7,10,0}}),
    glyph(L'W', {{0,0,2,10}, {2,10,5,5}, {5,5,8,10}, {8,10,10,0}}),
    glyph(L'Y', {{0,0,5,5}, {10,0,5,5}, {5,5,5,10}})
};

constexpr std::span<const Segment> strokes(wchar_t letter) {
    for (const auto& entry : glyphs)
        if (entry.letter == letter) return {entry.lines.data(), entry.count};
    return {};
}

inline std::wstring formatDate(int day, std::wstring_view uppercaseMonth, int year) {
    return std::to_wstring(day) + L" " + std::wstring(uppercaseMonth) + L", " + std::to_wstring(year) + L".";
}

inline std::wstring formatTime(int hour, int minute) {
    const int twelveHour = hour % 12 ? hour % 12 : 12;
    return L"- " + std::to_wstring(twelveHour) + L":" + (minute < 10 ? L"0" : L"") +
        std::to_wstring(minute) + (hour < 12 ? L" AM -" : L" PM -");
}

}

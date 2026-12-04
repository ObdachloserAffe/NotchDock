#pragma once

#include <array>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>

namespace desktop_clock {

inline constexpr int width = 520;
inline constexpr int height = 132;
inline constexpr float dayHeight = 34;
inline constexpr float dateEm = 18;
inline constexpr float timeEm = 20;
inline constexpr float detailTracking = 0.10f;

enum class EndCap { Flat, Round };
struct LetterStyle {
    float stroke = 0.12f * dayHeight;
    float gapInStrokes = 0.7f;
    float tracking = 0.52f;
    float widthScale = 1.12f;
    EndCap cap = EndCap::Flat;
};
inline constexpr LetterStyle clockStyle{};
inline constexpr LetterStyle boldStyle{0.14f * dayHeight, 1.0f};
inline constexpr float radiusUnit = 0.225f;
struct ShadowLayer { float x, y, opacity; };
inline constexpr ShadowLayer clockShadow[]{{-1, 1, 0.12f}, {1, 2, 0.18f}, {0, 1, 0.26f}};

struct Point {
    float x, y;
    constexpr bool operator==(const Point&) const = default;
};
enum class SegmentKind { Line, Clockwise, Counterclockwise };
struct Segment {
    Point from, to;
    SegmentKind kind{SegmentKind::Line};
    float radius{};
};
struct Glyph {
    wchar_t letter;
    float advance;
    std::array<Segment, 8> segments;
    size_t count;
};

constexpr Segment line(float x1, float y1, float x2, float y2) {
    return {{x1, y1}, {x2, y2}};
}
constexpr Segment arc(Point from, Point to, float radius, SegmentKind kind) {
    return {from, to, kind, radius};
}
constexpr Glyph glyph(wchar_t letter, std::initializer_list<Segment> segments, float advance = 1) {
    Glyph result{letter, advance, {}, segments.size()};
    size_t i = 0;
    for (const auto& segment : segments) result.segments[i++] = segment;
    return result;
}

// Original square-grid construction. Arc-to-line joints stop the straight
// member short. At acute diagonal-to-upright joints, trim the diagonal so
// its normal distance from the upright is the same. Add one stroke to the
// centerline separation for round caps, keeping the visible opening constant.
// Square joints, T-joints and tangent arc-to-arc joins stay continuous.
constexpr auto makeGlyphs(LetterStyle style) {
    const float stroke = style.stroke / dayHeight;
    const float gap = stroke * (style.gapInStrokes + (style.cap == EndCap::Round ? 1 : 0));
    const float horizontalGap = gap / style.widthScale;
    const float diagonalGap = horizontalGap + (style.cap == EndCap::Flat ? stroke * 0.85f : 0);
    constexpr float r = radiusUnit, R = 2 * r;
    constexpr auto cw = SegmentKind::Clockwise, ccw = SegmentKind::Counterclockwise;
    constexpr float top = 0.5f - R, bottom = 0.5f + R;
    return std::array{
        glyph(L'A', {line(0.10f,bottom,0.10f,0.45f), line(0.10f,0.45f,0.50f,top), line(0.50f,top,0.90f,0.45f),
                     line(0.90f,0.45f,0.90f,bottom), line(0.10f,0.62f,0.63f,0.62f)}),
        glyph(L'D', {line(0.06f,bottom,0.06f,top), line(0.06f,top,0.48f-horizontalGap,top),
                     arc({0.48f,top},{0.48f,bottom},R,cw), line(0.06f,bottom,0.48f-horizontalGap,bottom)}),
        glyph(L'E', {line(0.90f,top,0.10f,top), line(0.10f,top,0.10f,bottom), line(0.10f,bottom,0.90f,bottom),
                     line(0.10f,0.48f,0.64f,0.48f)}),
        glyph(L'F', {line(0.10f,bottom,0.10f,top), line(0.10f,top,0.90f,top), line(0.10f,0.48f,0.73f,0.48f)}),
        glyph(L'H', {line(0.10f,top,0.10f,bottom), line(0.10f,0.53f,0.90f,0.53f), line(0.90f,top,0.90f,bottom)}),
        glyph(L'I', {line(0.21f,top,0.21f,bottom)}, 0.42f),
        glyph(L'M', {line(0.10f,bottom,0.10f,top), line(0.10f+diagonalGap,top+diagonalGap,0.50f,0.45f),
                     line(0.50f,0.45f,0.90f-diagonalGap,top+diagonalGap), line(0.90f,top,0.90f,bottom)}),
        glyph(L'N', {line(0.10f,bottom,0.10f,top), line(0.10f+diagonalGap,0.10f+diagonalGap,0.90f-diagonalGap,0.90f-diagonalGap),
                     line(0.90f,bottom,0.90f,top)}),
        glyph(L'O', {arc({0.50f,top},{0.50f,bottom},R,cw), arc({0.50f,bottom},{0.50f,top},R,cw)}),
        glyph(L'R', {line(0.10f,bottom,0.10f,top), line(0.10f,top,0.62f-horizontalGap,top),
                     arc({0.62f,top},{0.62f,0.50f},r,cw), line(0.10f,0.50f,0.62f-horizontalGap,0.50f),
                     line(0.47f+diagonalGap,0.50f+diagonalGap,0.92f,bottom)}),
        glyph(L'S', {line(0.50f+horizontalGap,top,0.91f,top), arc({0.50f,top},{0.50f,0.50f},r,ccw),
                     arc({0.50f,0.50f},{0.50f,bottom},r,cw), line(0.09f,bottom,0.50f-horizontalGap,bottom)}),
        glyph(L'T', {line(0.06f,top,0.94f,top), line(0.50f,top,0.50f,bottom)}),
        glyph(L'U', {line(0.05f,top,0.05f,0.50f-gap), arc({0.05f,0.50f},{0.95f,0.50f},R,ccw),
                     line(0.95f,0.50f-gap,0.95f,top)}),
        glyph(L'W', {line(0.06f,top,0.06f,0.68f), line(0.06f,0.68f,0.28f,0.90f), line(0.28f,0.90f,0.50f,0.68f),
                     line(0.50f,0.68f,0.72f,0.90f), line(0.72f,0.90f,0.94f,0.68f), line(0.94f,0.68f,0.94f,top)}),
        glyph(L'Y', {line(0.08f,0.08f,0.50f,0.50f), line(0.92f,0.08f,0.50f,0.50f), line(0.50f,0.50f,0.50f,bottom)})
    };
}

inline constexpr auto glyphs = makeGlyphs(clockStyle);
inline constexpr auto boldGlyphs = makeGlyphs(boldStyle);

constexpr const Glyph* findGlyph(wchar_t letter, const std::array<Glyph, 15>& table = glyphs) {
    for (const auto& entry : table)
        if (entry.letter == letter) return &entry;
    return nullptr;
}

struct PairAdjustment { wchar_t first, second; float adjustment; };
inline constexpr PairAdjustment kerning[]{
    {L'A',L'Y',-0.060f}, {L'D',L'A',-0.045f}, {L'F',L'R',-0.040f},
    {L'T',L'U',-0.045f}, {L'T',L'H',-0.035f}, {L'I',L'D',-0.025f},
    {L'W',L'E',-0.050f}, {L'E',L'D',-0.035f}, {L'S',L'D',-0.035f}
};
constexpr float letterGap(wchar_t first, wchar_t second, LetterStyle style = clockStyle) {
    for (const auto& pair : kerning)
        if (pair.first == first && pair.second == second) return style.tracking * style.widthScale + pair.adjustment;
    return style.tracking * style.widthScale;
}

inline constexpr std::wstring_view weekdays[]{
    L"SUNDAY", L"MONDAY", L"TUESDAY", L"WEDNESDAY", L"THURSDAY", L"FRIDAY", L"SATURDAY"
};
inline constexpr std::wstring_view months[]{
    L"JANUARY", L"FEBRUARY", L"MARCH", L"APRIL", L"MAY", L"JUNE",
    L"JULY", L"AUGUST", L"SEPTEMBER", L"OCTOBER", L"NOVEMBER", L"DECEMBER"
};

constexpr std::wstring_view weekdayName(unsigned dayOfWeek) {
    return dayOfWeek < std::size(weekdays) ? weekdays[dayOfWeek] : std::wstring_view{};
}

inline std::wstring formatDate(int day, unsigned month, int year) {
    if (!month || month > std::size(months)) return {};
    return std::to_wstring(day) + L" " + std::wstring(months[month - 1]) + L", " + std::to_wstring(year) + L".";
}

inline std::wstring formatTime(int hour, int minute) {
    const int twelveHour = hour % 12 ? hour % 12 : 12;
    return L"- " + std::to_wstring(twelveHour) + L":" + (minute < 10 ? L"0" : L"") +
        std::to_wstring(minute) + (hour < 12 ? L" AM -" : L" PM -");
}

}

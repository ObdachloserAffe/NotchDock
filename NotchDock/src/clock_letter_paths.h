#pragma once

#include "clock_glyphs.h"
#include <d2d1.h>
#include <wrl/client.h>

namespace desktop_clock {

inline Microsoft::WRL::ComPtr<ID2D1StrokeStyle> makeStroke(ID2D1Factory& factory, EndCap cap) {
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> stroke;
    const auto end = cap == EndCap::Round ? D2D1_CAP_STYLE_ROUND : D2D1_CAP_STYLE_FLAT;
    const auto style = D2D1::StrokeStyleProperties(end, end, end, D2D1_LINE_JOIN_ROUND);
    factory.CreateStrokeStyle(style, nullptr, 0, stroke.GetAddressOf());
    return stroke;
}

inline Microsoft::WRL::ComPtr<ID2D1TransformedGeometry> makePath(
    ID2D1Factory& factory, const Glyph& glyph, float size, LetterStyle style = clockStyle) {
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(factory.CreatePathGeometry(path.GetAddressOf())) || FAILED(path->Open(sink.GetAddressOf()))) return {};
    const auto point = [size](Point p) { return D2D1::Point2F(size * p.x, size * p.y); };
    Point start{}, end{};
    for (size_t i = 0; i < glyph.count; ++i) {
        const auto& segment = glyph.segments[i];
        if (i == 0 || segment.from != end) {
            if (i) sink->EndFigure(end == start ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
            start = segment.from;
            sink->BeginFigure(point(start), D2D1_FIGURE_BEGIN_HOLLOW);
        }
        end = segment.to;
        if (segment.kind == SegmentKind::Line) {
            sink->AddLine(point(end));
        } else {
            const float radius = size * segment.radius;
            sink->AddArc(D2D1::ArcSegment(point(end), {radius, radius}, 0,
                segment.kind == SegmentKind::Clockwise ? D2D1_SWEEP_DIRECTION_CLOCKWISE :
                                                         D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                D2D1_ARC_SIZE_SMALL));
        }
    }
    sink->EndFigure(end == start ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
    if (FAILED(sink->Close())) return {};
    Microsoft::WRL::ComPtr<ID2D1TransformedGeometry> widened;
    factory.CreateTransformedGeometry(path.Get(), D2D1::Matrix3x2F::Scale(style.widthScale, 1),
                                      widened.GetAddressOf());
    return widened;
}

}

#pragma once

#include <d2d1.h>
#include <algorithm>
#include <cmath>

namespace ui_pixels {

// Coordinates must match both the target DPI and the current axis-aligned transform.
class Grid {
public:
    explicit Grid(ID2D1RenderTarget* target) {
        D2D1_MATRIX_3X2_F transform{};
        target->GetTransform(&transform);
        target->GetDpi(&scaleX, &scaleY);
        scaleX /= 96;
        scaleY /= 96;
        offsetX = transform._31 * scaleX;
        offsetY = transform._32 * scaleY;
        scaleX *= transform._11;
        scaleY *= transform._22;
    }

    float x(float value) const { return snap(value, scaleX, offsetX, 0); }
    float y(float value) const { return snap(value, scaleY, offsetY, 0); }

    D2D1_RECT_F edges(D2D1_RECT_F box) const {
        return {x(box.left), y(box.top), x(box.right), y(box.bottom)};
    }

    D2D1_RECT_F origin(D2D1_RECT_F box) const {
        const float dx = x(box.left) - box.left;
        const float dy = y(box.top) - box.top;
        return {box.left + dx, box.top + dy, box.right + dx, box.bottom + dy};
    }

    void alignLine(D2D1_POINT_2F& a, D2D1_POINT_2F& b, float& width) const {
        if (a.y == b.y && a.x != b.x) {
            const float pixels = std::max(1.0f, std::round(width * scaleY));
            a.y = b.y = snap(a.y, scaleY, offsetY, std::fmod(pixels, 2.0f) / 2.0f);
            a.x = x(a.x);
            b.x = x(b.x);
            width = pixels / scaleY;
        } else if (a.x == b.x && a.y != b.y) {
            const float pixels = std::max(1.0f, std::round(width * scaleX));
            a.x = b.x = snap(a.x, scaleX, offsetX, std::fmod(pixels, 2.0f) / 2.0f);
            a.y = y(a.y);
            b.y = y(b.y);
            width = pixels / scaleX;
        }
    }

private:
    static float snap(float value, float scale, float offset, float phase) {
        return (std::round(value * scale + offset - phase) + phase - offset) / scale;
    }

    float scaleX{}, scaleY{}, offsetX{}, offsetY{};
};

inline void line(ID2D1RenderTarget* target, D2D1_POINT_2F a, D2D1_POINT_2F b, ID2D1Brush* brush, float width) {
    if (a.x == b.x || a.y == b.y) Grid(target).alignLine(a, b, width);
    target->DrawLine(a, b, brush, width);
}

inline void fill(ID2D1RenderTarget* target, D2D1_RECT_F box, ID2D1Brush* brush) {
    target->FillRectangle(Grid(target).edges(box), brush);
}

inline void image(ID2D1RenderTarget* target, ID2D1Bitmap* bitmap, D2D1_RECT_F box) {
    target->DrawBitmap(bitmap, Grid(target).edges(box), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}
}

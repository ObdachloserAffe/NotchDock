#pragma once

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "settings.h"

namespace glass {

struct Stop { float position; unsigned color; float opacity; };

inline void surfaceStops(unsigned color, Stop (&stops)[5]) {
    stops[0] = {0.00f, mixColor(color, 0xFFFFFF, 40), 0.45f};
    stops[1] = {0.18f, mixColor(color, 0xFFFFFF, 25), 0.38f};
    stops[2] = {0.58f, mixColor(color, 0xFFFFFF, 12), 0.44f};
    stops[3] = {0.86f, mixColor(color, 0xFFFFFF, 20), 0.36f};
    stops[4] = {1.00f, mixColor(color, 0xFFFFFF, 33), 0.40f};
}

inline constexpr Stop rimStops[]{
    {0.00f, 0xFFFFFF, 0.80f}, {0.28f, 0xFFFFFF, 0.30f}, {0.58f, 0xD6EEFF, 0.18f},
    {0.83f, 0xF7D9B7, 0.56f}, {1.00f, 0xFFFFFF, 0.73f}
};

inline unsigned pixel(const Stop (&stops)[5], float x, float y, float dx, float dy) {
    const float position = std::clamp((x * dx + y * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
    int right = 1;
    while (right < 4 && position > stops[right].position) ++right;
    const auto& from = stops[right - 1];
    const auto& to = stops[right];
    const float blend = (position - from.position) / (to.position - from.position);
    const auto alpha = static_cast<unsigned>(255 * (from.opacity + (to.opacity - from.opacity) * blend));
    unsigned result = alpha << 24;
    for (unsigned shift : {0u, 8u, 16u}) {
        const float a = static_cast<float>((from.color >> shift) & 255);
        const float b = static_cast<float>((to.color >> shift) & 255);
        result |= static_cast<unsigned>((a + (b - a) * blend) * alpha / 255) << shift;
    }
    return result;
}

inline unsigned over(unsigned front, unsigned back) {
    const unsigned remaining = 255 - (front >> 24);
    unsigned result{};
    for (unsigned shift : {0u, 8u, 16u, 24u}) {
        const unsigned channel = ((front >> shift) & 255) + (((back >> shift) & 255) * remaining + 127) / 255;
        result |= channel << shift;
    }
    return result;
}

inline unsigned coverage(unsigned premultiplied, unsigned amount) {
    if (amount == 255) return premultiplied;
    if (!amount) return 0;
    unsigned result{};
    for (unsigned shift : {0u, 8u, 16u, 24u})
        result |= ((((premultiplied >> shift) & 255) * amount + 127) / 255) << shift;
    return result;
}

inline unsigned roundedCoverage(int x, int y, int width, int height, float radius, float inset = 0) {
    const float px = x + 0.5f, py = y + 0.5f;
    const float corner = radius + inset;
    const float dx = std::max({0.0f, corner - px, px - (width - corner)});
    const float dy = std::max({0.0f, corner - py, py - (height - corner)});
    const float distance = dx == 0 ? dy : dy == 0 ? dx : std::hypot(dx, dy);
    return static_cast<unsigned>(std::lround(std::clamp(radius + 0.5f - distance, 0.0f, 1.0f) * 255));
}

class Frame {
public:
    Frame(int width, int height) : size{width, height} {
        dc = CreateCompatibleDC(nullptr);
        if (!dc) return;
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB};
        void* bits{};
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bitmap) {
            old = SelectObject(dc, bitmap);
            pixels = static_cast<unsigned*>(bits);
        }
    }
    ~Frame() {
        if (old) SelectObject(dc, old);
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
    }
    Frame(const Frame&) = delete;
    Frame& operator=(const Frame&) = delete;
    bool present(HWND window) {
        POINT origin{};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        return UpdateLayeredWindow(window, nullptr, nullptr, &size, dc, &origin, 0, &blend, ULW_ALPHA) != FALSE;
    }
    HDC dc{};
    unsigned* pixels{};
private:
    SIZE size{};
    HBITMAP bitmap{};
    HGDIOBJ old{};
};

}

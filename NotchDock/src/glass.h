#pragma once

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "settings.h"

namespace glass {

struct Stop { float position; unsigned color; float opacity; };

struct LiquidGlassStyle {
    int captureDivisor;
    float saturation;
    float lensWidthX, lensWidthY, lensShiftX, lensShiftY, edgeMagnification;
    float surfaceAngle, rimAngle, rimWidth, shadowRadius, shadowOpacity;
    unsigned topLight, bottomShade;
    float topOpacity, bottomOpacity;
    Stop rim[5];
};
inline constexpr LiquidGlassStyle liquid{
    3, 1.4f, 27.0f, 23.0f, 9.0f, 7.0f, 0.10f,
    0.0f, 0.48f, 1.5f, 4.0f, 0.20f,
    6, 22, 0.58f, 0.66f,
    {{0.00f, 0xFFFFFF, 0.94f}, {0.24f, 0xFFFFFF, 0.44f}, {0.55f, 0xFFFFFF, 0.12f},
     {0.78f, 0x17171D, 0.22f}, {1.00f, 0x08080D, 0.38f}}
};
inline constexpr float fallbackSurfaceAngle = 0.25f, fallbackRimAngle = 0.48f;
struct SettingsGlassStyle {
    float rimWidth, shadowRadius, shadowOpacity, sidebarOpacity;
    int sidebarFadeDip;
    Stop rim[5];
};
inline constexpr SettingsGlassStyle settingsGlass{
    1.65f, 8.0f, 0.22f, 0.30f, 12,
    {{0.00f, 0xFFFFFF, 1.0f}, {0.24f, 0xFFFFFF, 0.52f}, {0.55f, 0xFFFFFF, 0.17f},
     {0.78f, 0x17171D, 0.22f}, {1.00f, 0x08080D, 0.38f}}
};

inline void surfaceStops(unsigned color, Stop (&stops)[5], bool live = false) {
    if (live) {
        const auto top = mixColor(color, 0xFFFFFF, liquid.topLight);
        const auto bottom = mixColor(color, 0, liquid.bottomShade);
        for (unsigned i = 0; i < 5; ++i) {
            const float t = i / 4.0f;
            stops[i] = {t, mixColor(top, bottom, i * 25),
                        std::lerp(liquid.topOpacity, liquid.bottomOpacity, t)};
        }
        return;
    }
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

inline const Stop (&edgeStops(bool live))[5] { return live ? liquid.rim : rimStops; }

inline unsigned shadow(float fraction, float opacity = liquid.shadowOpacity) {
    const auto fade = std::clamp(fraction, 0.0f, 1.0f);
    return static_cast<unsigned>(opacity * fade * fade * 255) << 24;
}

inline unsigned contrastInk(unsigned fill) {
    const auto linear = [](unsigned channel) {
        const double s = channel / 255.0;
        return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
    };
    const double luminance = 0.2126 * linear((fill >> 16) & 255) +
        0.7152 * linear((fill >> 8) & 255) + 0.0722 * linear(fill & 255);
    return (luminance + 0.05) / 0.05 >= 1.05 / (luminance + 0.05) ? 0 : 0xFFFFFF;
}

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

inline unsigned roundedShadow(int x, int y, int width, int height, float corner, float spread, float opacity) {
    const float px = x + 0.5f, py = y + 0.5f;
    const float dx = std::max({0.0f, corner - px, px - (width - corner)});
    const float dy = std::max({0.0f, corner - py, py - (height - corner)});
    return shadow(1.0f - (std::hypot(dx, dy) - corner) / spread, opacity);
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
    bool present(HWND window, BYTE opacity = 255) {
        POINT origin{};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, opacity, AC_SRC_ALPHA};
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

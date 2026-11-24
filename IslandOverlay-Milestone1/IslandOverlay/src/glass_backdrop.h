#pragma once

#include "glass.h"
#include <array>
#include <cmath>
#include <memory>
#include <vector>

namespace glass {

class Backdrop {
public:
    bool update(RECT area, unsigned dpi) {
        const int width = area.right - area.left;
        const int height = area.bottom - area.top;
        if (width <= 0 || height <= 0) return false;
        const int w = std::max(2, (width + 2) / 3);
        const int h = std::max(2, (height + 2) / 3);
        const bool moved = !EqualRect(&bounds, &area) || dpi != previousDpi;
        if (w != columns || h != rows) {
            frame = std::make_unique<Frame>(w, h);
            columns = w;
            rows = h;
            source.clear();
        }
        if (!frame->pixels) return clearImage();
        const HDC desktop = GetDC(nullptr);
        if (!desktop) return clearImage();
        SetStretchBltMode(frame->dc, HALFTONE);
        SetBrushOrgEx(frame->dc, 0, 0, nullptr);
        // The caller excludes its own window from capture to avoid feedback.
        const bool copied = StretchBlt(frame->dc, 0, 0, w, h,
            desktop, area.left, area.top, width, height, SRCCOPY) != FALSE;
        GdiFlush();
        ReleaseDC(nullptr, desktop);
        if (!copied) return clearImage();
        const auto count = static_cast<size_t>(w) * h;
        if (!moved && source.size() == count && std::equal(source.begin(), source.end(), frame->pixels,
            [](unsigned a, unsigned b) { return (a & 0xFFFFFF) == (b & 0xFFFFFF); })) return false;
        source.assign(frame->pixels, frame->pixels + count);
        image.resize(count);
        bounds = area;
        previousDpi = dpi;
        const float scale = static_cast<float>(dpi) / 96;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                // Compress the image toward each edge with a smooth, inward lens profile.
                const float sx = refract(x, w, 18.0f * scale / 3, 7.0f * scale / 3);
                const float sy = refract(y, h, 16.0f * scale / 3, 5.0f * scale / 3);
                image[static_cast<size_t>(y) * w + x] = blurred(sx, sy);
            }
        }
        return true;
    }

    bool matches(RECT area) const { return !image.empty() && EqualRect(&bounds, &area); }
    void clear() {
        frame.reset();
        source.clear();
        image.clear();
        rows = columns = 0;
    }
    int columns{}, rows{};
    std::vector<unsigned> image;

private:
    bool clearImage() {
        const bool changed = !image.empty();
        image.clear();
        source.clear();
        return changed;
    }

    static float refract(int point, int extent, float falloff, float shift) {
        const float center = (extent - 1) * 0.5f;
        const float edgeDistance = center - std::abs(point - center);
        const float edge = std::max(0.0f, 1.0f - edgeDistance / falloff);
        const float direction = center > 0 ? (center - point) / center : 0;
        return point + direction * shift * edge * edge;
    }

    unsigned blurred(float x, float y) const {
        const int centerX = std::clamp(static_cast<int>(std::lround(x)), 0, columns - 1);
        const int centerY = std::clamp(static_cast<int>(std::lround(y)), 0, rows - 1);
        std::array<unsigned, 3> colors{};
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                const int col = std::clamp(centerX + dx, 0, columns - 1);
                const int row = std::clamp(centerY + dy, 0, rows - 1);
                const auto pixel = source[static_cast<size_t>(row) * columns + col];
                const unsigned weight = (2 - std::abs(dx)) * (2 - std::abs(dy));
                for (unsigned c = 0; c < 3; ++c) colors[c] += ((pixel >> (c * 8)) & 255) * weight;
            }
        }
        return 0xFF000000 | ((colors[2] / 16) << 16) | ((colors[1] / 16) << 8) | colors[0] / 16;
    }

    std::unique_ptr<Frame> frame;
    std::vector<unsigned> source;
    RECT bounds{};
    unsigned previousDpi{};
};

class WindowBackdrop {
public:
    static constexpr UINT_PTR timer = 31;

    void sync(HWND window, bool enabled) {
        if (!enabled) {
            if (running) {
                KillTimer(window, timer);
                SetWindowDisplayAffinity(window, WDA_NONE);
            }
            running = false;
            backdrop.clear();
        } else if (!running && SetWindowDisplayAffinity(window, WDA_EXCLUDEFROMCAPTURE)) {
            running = SetTimer(window, timer, 33, nullptr) != 0;
            if (!running) SetWindowDisplayAffinity(window, WDA_NONE);
        }
    }

    void tick(HWND window) {
        RECT area{};
        if (running && IsWindowVisible(window) && !IsIconic(window) && GetWindowRect(window, &area) &&
            backdrop.update(area, GetDpiForWindow(window))) InvalidateRect(window, nullptr, FALSE);
    }

    bool ready(HWND window) const {
        RECT area{};
        return running && GetWindowRect(window, &area) && backdrop.matches(area);
    }

    unsigned sample(int x, int y, int width, int height) const {
        const int sx = std::clamp(static_cast<int>(static_cast<int64_t>(x) * backdrop.columns * 256 / width) - 128,
            0, (backdrop.columns - 1) * 256);
        const int sy = std::clamp((y * backdrop.rows * 256 / height) - 128, 0, (backdrop.rows - 1) * 256);
        const int left = sx / 256, top = sy / 256;
        const int right = std::min(left + 1, backdrop.columns - 1);
        const int bottom = std::min(top + 1, backdrop.rows - 1);
        const unsigned fx = sx % 256, fy = sy % 256;
        const auto* first = backdrop.image.data() + static_cast<size_t>(top) * backdrop.columns;
        const auto* last = backdrop.image.data() + static_cast<size_t>(bottom) * backdrop.columns;
        unsigned color = 0xFF000000;
        for (unsigned shift : {0u, 8u, 16u}) {
            const unsigned a = ((first[left] >> shift) & 255) * (256 - fx) + ((first[right] >> shift) & 255) * fx;
            const unsigned b = ((last[left] >> shift) & 255) * (256 - fx) + ((last[right] >> shift) & 255) * fx;
            color |= ((a * (256 - fy) + b * fy) >> 16) << shift;
        }
        return color;
    }

private:
    Backdrop backdrop;
    bool running{};
};
}

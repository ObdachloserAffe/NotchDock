#pragma once

#include "glass.h"
#include <array>

#include <cmath>
#include <memory>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace glass {

class Backdrop {
public:
    bool update(RECT area, unsigned dpi) {
        const int width = area.right - area.left;
        const int height = area.bottom - area.top;
        if (width <= 0 || height <= 0) return false;
        constexpr int divisor = liquid.captureDivisor;
        const int w = std::max(2, (width + divisor - 1) / divisor);
        const int h = std::max(2, (height + divisor - 1) / divisor);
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
        if (lensX.size() != static_cast<size_t>(w) || lensY.size() != static_cast<size_t>(h) ||
            dpi != previousDpi) {
            const float units = static_cast<float>(dpi) / (96 * divisor);
            buildLens(lensX, w, liquid.lensWidthX * units, liquid.lensShiftX * units);
            buildLens(lensY, h, liquid.lensWidthY * units, liquid.lensShiftY * units);
        }
        bounds = area;
        previousDpi = dpi;
        // HALFTONE already filters the downsample. Interpolate only at the refracted coordinates.
        for (int y = 0; y < h; ++y) {
            const auto v = lensY[y];
            const auto* top = source.data() + static_cast<size_t>(v.first) * w;
            const auto* bottom = source.data() + static_cast<size_t>(v.second) * w;
            for (int x = 0; x < w; ++x) {
                const auto u = lensX[x];
                image[static_cast<size_t>(y) * w + x] = saturate(lerpRgb(
                    lerpRgb(top[u.first], top[u.second], u.weight),
                    lerpRgb(bottom[u.first], bottom[u.second], u.weight), v.weight));
            }
        }
        softenRaster(w, h);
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

    struct Tap { int first, second; unsigned weight; };

    static void buildLens(std::vector<Tap>& taps, int extent, float band, float shift) {
        taps.resize(extent);
        const float center = (extent - 1) * 0.5f;
        band = std::min(band, center);
        for (int point = 0; point < extent; ++point) {
            const float offset = center - point;
            const float distance = center - std::abs(offset);
            const float edge = std::clamp(1.0f - distance / band, 0.0f, 1.0f);
            const float smooth = edge * edge * (3.0f - 2.0f * edge);
            const float pull = smooth * (std::min(shift, band * 0.4f) - distance * liquid.edgeMagnification);
            const float position = std::clamp(point + std::copysign(pull, offset), 0.0f, 2 * center);
            const int first = static_cast<int>(position);
            taps[point] = {first, std::min(first + 1, extent - 1),
                           static_cast<unsigned>((position - first) * 256)};
        }
    }

    static unsigned lerpRgb(unsigned from, unsigned to, unsigned weight) {
        constexpr unsigned rb = 0x00FF00FF, g = 0x0000FF00;
        const unsigned remaining = 256 - weight;
        return ((((from & rb) * remaining + (to & rb) * weight) >> 8) & rb) |
               ((((from & g) * remaining + (to & g) * weight) >> 8) & g);
    }

    static unsigned binomial(unsigned a, unsigned b, unsigned c) {
        constexpr unsigned rb = 0x00FF00FF, g = 0x0000FF00;
        return 0xFF000000 | ((((a & rb) + 2 * (b & rb) + (c & rb)) >> 2) & rb) |
               ((((a & g) + 2 * (b & g) + (c & g)) >> 2) & g);
    }

    void softenRaster(int width, int height) {
        filtered.resize(image.size());
        for (int y = 0; y < height; ++y) {
            const auto offset = static_cast<size_t>(y) * width;
            for (int x = 0; x < width; ++x)
                filtered[offset + x] = binomial(image[offset + std::max(x - 1, 0)],
                    image[offset + x], image[offset + std::min(x + 1, width - 1)]);
        }
        for (int y = 0; y < height; ++y) {
            const auto* above = filtered.data() + static_cast<size_t>(std::max(y - 1, 0)) * width;
            const auto* row = filtered.data() + static_cast<size_t>(y) * width;
            const auto* below = filtered.data() + static_cast<size_t>(std::min(y + 1, height - 1)) * width;
            auto* out = image.data() + static_cast<size_t>(y) * width;
            for (int x = 0; x < width; ++x) out[x] = binomial(above[x], row[x], below[x]);
        }
    }

    static unsigned saturate(unsigned rgb) {
        constexpr int unity = 256;
        constexpr int saturation = static_cast<int>(liquid.saturation * unity + 0.5f);
        const int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
        const int luma = (54 * r + 183 * g + 19 * b + unity / 2) / unity;
        const auto channel = [=](int value) {
            return static_cast<unsigned>(std::clamp((luma * unity + (value - luma) * saturation + unity / 2) / unity, 0, 255));
        };
        return 0xFF000000 | (channel(r) << 16) | (channel(g) << 8) | channel(b);
    }

    std::unique_ptr<Frame> frame;
    std::vector<unsigned> source, filtered;
    std::vector<Tap> lensX, lensY;
    RECT bounds{};
    unsigned previousDpi{};
};

class AsyncBackdrop {
public:
    bool update(RECT area, unsigned dpi) {
        if (!worker.joinable()) {
            try {
                worker = std::jthread([this](std::stop_token stop) { run(stop); });
            } catch (...) { return false; }
        }
        std::optional<Sample> completed;
        {
            const std::lock_guard lock(mutex);
            completed = std::exchange(result, std::nullopt);
            next = Request{area, dpi, epoch};
        }
        wake.notify_one();
        if (!completed || completed->request.dpi != dpi || !EqualRect(&completed->request.area, &area)) return false;
        current = std::move(*completed);
        ++revision;
        return true;
    }

    bool matches(RECT area, unsigned dpi) const {
        return !current.image.empty() && current.request.dpi == dpi && EqualRect(&current.request.area, &area);
    }
    const std::vector<unsigned>& image() const { return current.image; }
    int columns() const { return current.columns; }
    int rows() const { return current.rows; }
    uint64_t version() const { return revision; }

    void clear() {
        const std::lock_guard lock(mutex);
        ++epoch;
        next.reset();
        result.reset();
        current = {};
        ++revision;
    }

private:
    struct Request { RECT area; unsigned dpi; uint64_t epoch; };
    struct Sample {
        Request request{};
        std::vector<unsigned> image;
        int columns{}, rows{};
    };

    void run(std::stop_token stop) {
        Backdrop working;
        uint64_t generation{};
        while (!stop.stop_requested()) {
            std::unique_lock lock(mutex);
            if (!wake.wait(lock, stop, [&] { return next.has_value(); })) break;
            const auto request = *std::exchange(next, std::nullopt);
            lock.unlock();
            try {
                if (request.epoch != generation) {
                    working.clear();
                    generation = request.epoch;
                }
                if (!working.update(request.area, request.dpi)) continue;
                Sample sample{request, working.image, working.columns, working.rows};
                lock.lock();
                if (request.epoch == epoch) result = std::move(sample);
            } catch (...) {
                working.clear();
            }
        }
    }

    std::mutex mutex;
    std::condition_variable_any wake;
    std::optional<Request> next;
    std::optional<Sample> result;
    Sample current;
    uint64_t epoch{}, revision{};
    std::jthread worker;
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
            prepared.clear();
            intermediate.clear();
            tapsX.clear();
            tapsY.clear();
            sourceWidth = sourceHeight = targetWidth = targetHeight = 0;
        } else if (!running && SetWindowDisplayAffinity(window, WDA_EXCLUDEFROMCAPTURE)) {
            running = SetTimer(window, timer, 33, nullptr) != 0;
            if (!running) SetWindowDisplayAffinity(window, WDA_NONE);
        }
    }

    void tick(HWND window, int padding = 0) {
        RECT area{};
        if (!running || !IsWindowVisible(window) || IsIconic(window) || !GetWindowRect(window, &area)) return;
        InflateRect(&area, -padding, -padding);
        if (backdrop.update(area, GetDpiForWindow(window))) InvalidateRect(window, nullptr, FALSE);
    }

    bool ready(HWND window, int padding = 0) const {
        RECT area{};
        if (!running || !GetWindowRect(window, &area)) return false;
        InflateRect(&area, -padding, -padding);
        return backdrop.matches(area, GetDpiForWindow(window));
    }

    bool enabled() const { return running; }

    uint64_t version() const { return backdrop.version(); }

    void prepare(int width, int height) {
        if (width <= 0 || height <= 0 || backdrop.image().empty()) return;
        if (!prepared.empty() && revision == version() && width == targetWidth && height == targetHeight) return;
        try {
            const int columns = backdrop.columns(), rows = backdrop.rows();
            if (columns != sourceWidth || rows != sourceHeight || width != targetWidth || height != targetHeight) {
                makeTaps(tapsX, width, columns);
                makeTaps(tapsY, height, rows);
                sourceWidth = columns;
                sourceHeight = rows;
                targetWidth = width;
                targetHeight = height;
            }
            intermediate.resize(static_cast<size_t>(width) * rows);
            prepared.resize(static_cast<size_t>(width) * height);
            for (int y = 0; y < rows; ++y) {
                const auto* source = backdrop.image().data() + static_cast<size_t>(y) * columns;
                auto* out = intermediate.data() + static_cast<size_t>(y) * width;
                for (int x = 0; x < width; ++x) {
                    const auto& t = tapsX[x];
                    out[x] = blend(source[t.index[0]], source[t.index[1]], source[t.index[2]], source[t.index[3]], t.weight);
                }
            }
            for (int y = 0; y < height; ++y) {
                const auto& t = tapsY[y];
                const auto* a = intermediate.data() + static_cast<size_t>(t.index[0]) * width;
                const auto* b = intermediate.data() + static_cast<size_t>(t.index[1]) * width;
                const auto* c = intermediate.data() + static_cast<size_t>(t.index[2]) * width;
                const auto* d = intermediate.data() + static_cast<size_t>(t.index[3]) * width;
                auto* out = prepared.data() + static_cast<size_t>(y) * width;
                for (int x = 0; x < width; ++x) out[x] = blend(a[x], b[x], c[x], d[x], t.weight);
            }
            revision = version();
        } catch (...) {
            prepared.clear();
            sourceWidth = sourceHeight = targetWidth = targetHeight = 0;
        }
    }

    unsigned sample(int x, int y, int width, int height) const {
        if (!prepared.empty() && revision == version() && width == targetWidth && height == targetHeight)
            return prepared[static_cast<size_t>(y) * width + x];
        const int sx = std::clamp(static_cast<int>((2LL * x + 1) * backdrop.columns() * 128 / width) - 128,
            0, (backdrop.columns() - 1) * 256);
        const int sy = std::clamp(static_cast<int>((2LL * y + 1) * backdrop.rows() * 128 / height) - 128, 0, (backdrop.rows() - 1) * 256);
        const int left = sx / 256, top = sy / 256;
        const int right = std::min(left + 1, backdrop.columns() - 1);
        const int bottom = std::min(top + 1, backdrop.rows() - 1);
        const unsigned fx = sx % 256, fy = sy % 256;
        const auto* first = backdrop.image().data() + static_cast<size_t>(top) * backdrop.columns();
        const auto* last = backdrop.image().data() + static_cast<size_t>(bottom) * backdrop.columns();
        unsigned color = 0xFF000000;
        for (unsigned shift : {0u, 8u, 16u}) {
            const unsigned a = ((first[left] >> shift) & 255) * (256 - fx) + ((first[right] >> shift) & 255) * fx;
            const unsigned b = ((last[left] >> shift) & 255) * (256 - fx) + ((last[right] >> shift) & 255) * fx;
            color |= ((a * (256 - fy) + b * fy) >> 16) << shift;
        }
        return color;
    }

private:
    struct CubicTap { std::array<int, 4> index; std::array<unsigned, 4> weight; };

    static void makeTaps(std::vector<CubicTap>& taps, int size, int samples) {
        taps.resize(size);
        for (int i = 0; i < size; ++i) {
            const double point = (i + 0.5) * samples / size - 0.5;
            const int center = static_cast<int>(std::floor(point));
            const double t = point - center, u = 1 - t;
            // Nonnegative cubic B-spline weights suppress grid boundaries without ringing.
            const double w0 = u * u * u / 6;
            const double w1 = (4 + t * t * (3 * t - 6)) / 6;
            const double w3 = t * t * t / 6;
            const unsigned a = static_cast<unsigned>(std::lround(256 * w0));
            const unsigned ab = static_cast<unsigned>(std::lround(256 * (w0 + w1)));
            const unsigned abc = static_cast<unsigned>(std::lround(256 * (1 - w3)));
            for (int j = 0; j < 4; ++j) taps[i].index[j] = std::clamp(center + j - 1, 0, samples - 1);
            taps[i].weight = {a, ab - a, abc - ab, 256 - abc};
        }
    }

    static unsigned blend(unsigned a, unsigned b, unsigned c, unsigned d, const std::array<unsigned, 4>& w) {
        constexpr unsigned rb = 0x00FF00FF, g = 0x0000FF00;
        return 0xFF000000 |
            ((((a & rb) * w[0] + (b & rb) * w[1] + (c & rb) * w[2] + (d & rb) * w[3]) >> 8) & rb) |
            ((((a & g) * w[0] + (b & g) * w[1] + (c & g) * w[2] + (d & g) * w[3]) >> 8) & g);
    }

    AsyncBackdrop backdrop;
    std::vector<unsigned> intermediate, prepared;
    std::vector<CubicTap> tapsX, tapsY;
    int sourceWidth{}, sourceHeight{}, targetWidth{}, targetHeight{};
    uint64_t revision{};
    bool running{};
};
}

#pragma once

#include "glass.h"
#include <array>
#include <chrono>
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
        x = std::clamp(x, 0.0f, static_cast<float>(columns - 1));
        y = std::clamp(y, 0.0f, static_cast<float>(rows - 1));
        const int centerX = static_cast<int>(x), centerY = static_cast<int>(y);
        const unsigned fx = std::lround((x - centerX) * 256);
        const unsigned fy = std::lround((y - centerY) * 256);
        const unsigned weightsX[]{256 - fx, 512 - fx, 256 + fx, fx};
        const unsigned weightsY[]{256 - fy, 512 - fy, 256 + fy, fy};
        std::array<unsigned, 3> colors{};
        for (int dy = 0; dy < (fy ? 4 : 3); ++dy) {
            for (int dx = 0; dx < (fx ? 4 : 3); ++dx) {
                const int col = std::clamp(centerX + dx - 1, 0, columns - 1);
                const int row = std::clamp(centerY + dy - 1, 0, rows - 1);
                const auto pixel = source[static_cast<size_t>(row) * columns + col];
                const unsigned weight = weightsX[dx] * weightsY[dy];
                for (unsigned c = 0; c < 3; ++c) colors[c] += ((pixel >> (c * 8)) & 255) * weight;
            }
        }
        return 0xFF000000 | ((colors[2] >> 20) << 16) | ((colors[1] >> 20) << 8) | (colors[0] >> 20);
    }

    std::unique_ptr<Frame> frame;
    std::vector<unsigned> source;
    RECT bounds{};
    unsigned previousDpi{};
};

class AsyncBackdrop {
public:
    bool update(RECT area, unsigned dpi) {
        const bool changed = consume(area, dpi, false);
        request(area, dpi);
        return changed;
    }

    void request(RECT area, unsigned dpi, HWND notify = nullptr, bool final = false) {
        if (!worker.joinable()) {
            try {
                worker = std::jthread([this](std::stop_token stop) { run(stop); });
            } catch (...) { return; }
        }
        {
            const std::lock_guard lock(mutex);
            next = Request{area, dpi, epoch, notify, final};
        }
        wake.notify_one();
    }

    bool consume(RECT area, unsigned dpi, bool moving) {
        std::optional<Sample> completed;
        {
            const std::lock_guard lock(mutex);
            completed = std::exchange(result, std::nullopt);
        }
        if (!completed) return false;
        if (moving) {
            if (completed->image.empty()) return false;
        } else if (completed->request.dpi != dpi || !EqualRect(&completed->request.area, &area)) {
            return false;
        }
        current = std::move(*completed);
        ++revision;
        return true;
    }

    bool matches(RECT area) const {
        return !current.image.empty() && EqualRect(&current.request.area, &area);
    }
    const std::vector<unsigned>& image() const { return current.image; }
    int columns() const { return current.columns; }
    int rows() const { return current.rows; }
    RECT bounds() const { return current.request.area; }
    uint64_t version() const { return revision; }

    static constexpr UINT sampleMessage = WM_APP + 31;

    void clear() {
        const std::lock_guard lock(mutex);
        ++epoch;
        next.reset();
        result.reset();
        current = {};
        ++revision;
    }

private:
    struct Request { RECT area; unsigned dpi; uint64_t epoch; HWND notify; bool final; };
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
                if (!working.update(request.area, request.dpi) && !request.final) continue;
                Sample sample{request, working.image, working.columns, working.rows};
                lock.lock();
                if (request.epoch == epoch) {
                    result = std::move(sample);
                    if (request.notify) PostMessageW(request.notify, sampleMessage, 0, 0);
                }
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
    static constexpr UINT sampleMessage = AsyncBackdrop::sampleMessage;

    void sync(HWND window, bool enabled) {
        if (!enabled) {
            if (running) {
                KillTimer(window, timer);
                SetWindowDisplayAffinity(window, WDA_NONE);
            }
            running = false;
            moving = waitingForFinal = false;
            backdrop.clear();
        } else if (!running && SetWindowDisplayAffinity(window, WDA_EXCLUDEFROMCAPTURE)) {
            running = SetTimer(window, timer, 33, nullptr) != 0;
            if (!running) SetWindowDisplayAffinity(window, WDA_NONE);
        }
    }

    void tick(HWND window) {
        if (moving) {
            move(window);
            return;
        }
        if (waitingForFinal) {
            sampleReady(window);
            if (waitingForFinal) requestMoveSample(window, true);
            return;
        }
        RECT area{};
        if (running && IsWindowVisible(window) && !IsIconic(window) && GetWindowRect(window, &area) &&
            backdrop.update(area, GetDpiForWindow(window))) InvalidateRect(window, nullptr, FALSE);
    }

    void beginMove(HWND window) {
        if (!running) return;
        moving = true;
        waitingForFinal = false;
        moveMonitor = nullptr;
        updateMovePeriod(window);
        nextMoveSample = Clock::now() + movePeriod;
        nextMoveFrame = {};
        lastPaintBounds = {};
        requestMoveSample(window, false);
    }

    void move(HWND window) {
        if (!moving) return;
        updateMovePeriod(window);
        const auto now = Clock::now();
        if (now >= nextMoveSample) {
            nextMoveSample = advance(nextMoveSample, now);
            requestMoveSample(window, false);
        }
        repaintMove(window, now);
    }

    void endMove(HWND window) {
        if (!moving) return;
        moving = false;
        waitingForFinal = requestMoveSample(window, true);
        InvalidateRect(window, nullptr, FALSE);
    }

    void sampleReady(HWND window) {
        RECT area{};
        if ((!moving && !waitingForFinal) || !GetWindowRect(window, &area)) return;
        if (backdrop.consume(area, GetDpiForWindow(window), moving)) {
            if (moving) {
                repaintMove(window, Clock::now());
            } else {
                waitingForFinal = false;
                InvalidateRect(window, nullptr, FALSE);
            }
        }
    }

    bool ready(HWND window) const {
        RECT area{};
        if (moving || waitingForFinal) return !backdrop.image().empty();
        return running && GetWindowRect(window, &area) && backdrop.matches(area);
    }

    uint64_t version() const { return backdrop.version(); }

    struct SampleGrid {
        std::vector<int> x, y;
    };

    SampleGrid moveGrid(HWND window, int width, int height) const {
        RECT area{};
        if ((!moving && !waitingForFinal) || backdrop.image().empty() || !GetWindowRect(window, &area)) return {};
        const auto captured = backdrop.bounds();
        SampleGrid grid{std::vector<int>(width), std::vector<int>(height)};
        for (int x = 0; x < width; ++x)
            grid.x[x] = sampleCoordinate(x + area.left - captured.left, captured.right - captured.left, backdrop.columns());
        for (int y = 0; y < height; ++y)
            grid.y[y] = sampleCoordinate(y + area.top - captured.top, captured.bottom - captured.top, backdrop.rows());
        return grid;
    }

    unsigned sample(int x, int y, const SampleGrid& grid) const {
        const unsigned sx = grid.x[x], sy = grid.y[y];
        const unsigned left = sx >> 8, top = sy >> 8;
        const unsigned right = std::min(left + 1, static_cast<unsigned>(backdrop.columns() - 1));
        const unsigned bottom = std::min(top + 1, static_cast<unsigned>(backdrop.rows() - 1));
        const auto* first = backdrop.image().data() + static_cast<size_t>(top) * backdrop.columns();
        const auto* last = backdrop.image().data() + static_cast<size_t>(bottom) * backdrop.columns();
        return lerpRgb(lerpRgb(first[left], first[right], sx & 255),
                       lerpRgb(last[left], last[right], sx & 255), sy & 255) | 0xFF000000;
    }

    unsigned sample(int x, int y, int width, int height) const {
        return sampleFixed(sampleCoordinate(x, width, backdrop.columns()), sampleCoordinate(y, height, backdrop.rows()));
    }

private:
    using Clock = std::chrono::steady_clock;

    static int sampleCoordinate(int position, int size, int samples) {
        return static_cast<int>(std::clamp((2LL * position + 1) * samples * 128 / size - 128,
                                          0LL, (samples - 1) * 256LL));
    }

    static unsigned lerpRgb(unsigned from, unsigned to, unsigned weight) {
        constexpr unsigned redBlue = 0x00FF00FF, green = 0x0000FF00;
        const unsigned remaining = 256 - weight;
        // The gaps between channels keep the weighted sums independent.
        return ((((from & redBlue) * remaining + (to & redBlue) * weight) >> 8) & redBlue) |
               ((((from & green) * remaining + (to & green) * weight) >> 8) & green);
    }

    unsigned sampleFixed(int sx, int sy) const {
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

    void updateMovePeriod(HWND window) {
        const auto monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
        if (monitor == moveMonitor) return;
        moveMonitor = monitor;
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        DEVMODEW mode{};
        mode.dmSize = sizeof(mode);
        unsigned refresh = 60;
        if (GetMonitorInfoW(monitor, &info) &&
            EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode) &&
            (mode.dmFields & DM_DISPLAYFREQUENCY) && mode.dmDisplayFrequency > 1) {
            refresh = std::min<unsigned>(mode.dmDisplayFrequency, 120);
        }
        movePeriod = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / refresh));
        nextMoveSample = nextMoveFrame = Clock::now();
    }

    Clock::time_point advance(Clock::time_point deadline, Clock::time_point now) const {
        return std::max(deadline + movePeriod, now + movePeriod / 2);
    }

    void repaintMove(HWND window, Clock::time_point now) {
        RECT area{};
        if (now < nextMoveFrame || backdrop.image().empty() || !GetWindowRect(window, &area)) return;
        if (backdrop.version() == lastPaintVersion && EqualRect(&area, &lastPaintBounds)) return;
        lastPaintBounds = area;
        lastPaintVersion = backdrop.version();
        // Software composition is costly even when capture runs on the worker.
        const auto framePeriod = std::max(movePeriod,
            std::chrono::duration_cast<Clock::duration>(std::chrono::microseconds(22223)));
        nextMoveFrame = std::max(nextMoveFrame + framePeriod, now + framePeriod / 2);
        InvalidateRect(window, nullptr, FALSE);
        UpdateWindow(window);
    }

    bool requestMoveSample(HWND window, bool final) {
        RECT area{};
        if (!IsWindowVisible(window) || IsIconic(window) || !GetWindowRect(window, &area)) return false;
        backdrop.request(area, GetDpiForWindow(window), window, final);
        return true;
    }

    AsyncBackdrop backdrop;
    bool running{};
    bool moving{}, waitingForFinal{};
    HMONITOR moveMonitor{};
    Clock::duration movePeriod{std::chrono::microseconds(16667)};
    Clock::time_point nextMoveSample{}, nextMoveFrame{};
    RECT lastPaintBounds{};
    uint64_t lastPaintVersion{};
};
}

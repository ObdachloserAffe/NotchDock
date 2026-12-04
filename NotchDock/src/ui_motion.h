#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>

namespace ui_motion {

using Clock = std::chrono::steady_clock;

inline double openingSpring(double t) {
    const double remaining = std::clamp(t, 0.0, 1.0) - 1.0;
    constexpr double overshoot = 1.25;
    return 1.0 + (1.0 + overshoot) * remaining * remaining * remaining +
        overshoot * remaining * remaining;
}

class Tween {
public:
    explicit Tween(double initial = 0) : from(initial), to(initial) {}

    double value(Clock::time_point now) const {
        if (!active(now)) return to;
        const double t = std::clamp(std::chrono::duration<double>(now - start).count() /
            std::chrono::duration<double>(duration).count(), 0.0, 1.0);
        return std::lerp(from, to, t * t * (3 - 2 * t));
    }

    void moveTo(double destination, Clock::time_point now, std::chrono::milliseconds span) {
        if (destination == to) return;
        from = value(now);
        to = destination;
        start = now;
        duration = span;
    }

    void reset(double position) { from = to = position; }
    void finish() { from = to; }
    bool active(Clock::time_point now) const { return from != to && now - start < duration; }

private:
    double from{}, to{};
    Clock::time_point start{};
    std::chrono::milliseconds duration{};
};

}

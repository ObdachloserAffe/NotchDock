#pragma once

#include <windows.h>
#include <chrono>
#include <optional>

class Widgets {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr auto focusDuration = std::chrono::minutes(25);

    void sample(bool first);
    void toggleFocus();
    void resetFocus();
    bool finishFocus();
    Clock::duration remaining() const;
    bool running() const { return deadline.has_value(); }
    bool finished() const { return completed; }

    SYSTEMTIME local{};
    int cpu{-1};
    int memory{-1};
    int battery{-1};

private:
    Clock::duration saved{focusDuration};
    std::optional<Clock::time_point> deadline;
    bool completed{};
    ULONGLONG cpuIdle{};
    ULONGLONG cpuTotal{};
};

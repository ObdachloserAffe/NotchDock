#include "widgets.h"

#include <algorithm>

void Widgets::sample(bool first) {
    GetLocalTime(&local);
    SYSTEM_POWER_STATUS power{};
    battery = GetSystemPowerStatus(&power) && power.BatteryLifePercent <= 100
        ? power.BatteryLifePercent : -1;
    MEMORYSTATUSEX status{sizeof(status)};
    memory = GlobalMemoryStatusEx(&status) ? static_cast<int>(status.dwMemoryLoad) : -1;
    FILETIME idle{}, kernel{}, user{};
    if (!GetSystemTimes(&idle, &kernel, &user)) {
        cpu = -1;
        return;
    }
    const auto ticks = [](FILETIME time) {
        return (static_cast<ULONGLONG>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
    };
    const auto total = ticks(kernel) + ticks(user);
    const auto free = ticks(idle);
    if (first) cpu = -1;
    else if (total > cpuTotal && free >= cpuIdle) {
        const auto elapsed = total - cpuTotal;
        const auto busy = elapsed - std::min(elapsed, free - cpuIdle);
        cpu = static_cast<int>((100 * busy + elapsed / 2) / elapsed);
    }
    cpuIdle = free;
    cpuTotal = total;
}

Widgets::Clock::duration Widgets::remaining() const {
    if (!deadline) return saved;
    return std::max(Clock::duration::zero(), *deadline - Clock::now());
}

void Widgets::toggleFocus() {
    if (deadline) {
        saved = remaining();
        deadline.reset();
        completed = saved == Clock::duration::zero();
    } else {
        if (completed) resetFocus();
        deadline = Clock::now() + saved;
    }
}

void Widgets::resetFocus() {
    deadline.reset();
    completed = false;
    saved = focusDuration;
}

bool Widgets::finishFocus() {
    if (!deadline || remaining() > Clock::duration::zero()) return false;
    deadline.reset();
    saved = Clock::duration::zero();
    completed = true;
    return true;
}

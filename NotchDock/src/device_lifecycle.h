#pragma once

#include <chrono>
#include <condition_variable>
#include <stop_token>

namespace device_lifecycle {

inline constexpr auto shutdownWarning = std::chrono::seconds(5);
inline constexpr auto cameraFrameTimeout = std::chrono::seconds(3);

enum class Wait { Ready, Cancelled, TimedOut };

template<class Lock, class Ready>
Wait waitFor(std::condition_variable_any& signal, Lock& lock, std::stop_token stop,
             std::chrono::steady_clock::time_point deadline, Ready ready) {
    const bool received = signal.wait_until(lock, stop, deadline, ready);
    if (stop.stop_requested()) return Wait::Cancelled;
    return received ? Wait::Ready : Wait::TimedOut;
}

enum class Recording { Saved, Incomplete, Cancelled, Failed };

constexpr Recording recordingResult(bool wroteFrames, bool finished, bool cancelled) {
    if (wroteFrames) return finished ? Recording::Saved : Recording::Incomplete;
    return cancelled ? Recording::Cancelled : Recording::Failed;
}

}

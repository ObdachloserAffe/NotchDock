#pragma once

#include <atomic>

namespace controller_session {

class Pairing {
public:
    bool connect() { return transition(Phase::Connected); }
    bool expire() { return transition(Phase::Expired); }

private:
    enum class Phase { Pending, Connected, Expired };
    bool transition(Phase next) {
        auto expected = Phase::Pending;
        return phase.compare_exchange_strong(expected, next);
    }

    std::atomic<Phase> phase{Phase::Pending};
};

class State {
public:
    // View changes never modify this state. Only socket notifications do.
    bool observe(bool connected) {
        const bool newlyConnected = connected && !online;
        online = connected;
        return newlyConnected;
    }
    bool connected() const { return online; }

private:
    bool online{};
};

}

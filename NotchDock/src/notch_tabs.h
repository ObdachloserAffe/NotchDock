#pragma once

#include "ui_motion.h"
#include <optional>

namespace notch_tabs {

enum class Tab { Media, Shelf, Clipboard, Widgets, Controls, Launcher, Call, Controller };

class Transition {
public:
    float update(bool expanded, Tab tab, ui_motion::Clock::time_point now) {
        if (!expanded || !visibleTab) {
            fade.reset(1.0);
        } else if (*visibleTab != tab) {
            fade.reset(0.55);
            fade.moveTo(1.0, now, std::chrono::milliseconds(105));
        }
        visibleTab = expanded ? std::optional{tab} : std::nullopt;
        return static_cast<float>(fade.value(now));
    }

    bool active(ui_motion::Clock::time_point now) const { return fade.active(now); }
    void finish() { fade.finish(); }

private:
    std::optional<Tab> visibleTab;
    ui_motion::Tween fade{1.0};
};

}

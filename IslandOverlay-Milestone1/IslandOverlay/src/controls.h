#pragma once

#include <windows.h>
#include <optional>
#include <memory>
#include <string_view>
#include "display_brightness.h"

class Controls {
public:
    ~Controls();
    void open(HMONITOR monitor, HWND window, UINT message);
    void close();
    void refreshPower();
    void setBrightness(float value);
    std::optional<float> brightness() const { return level; }
    std::wstring_view radioStatus(bool bluetooth) const;
    bool radioOn(bool bluetooth) const;
    bool radioAvailable(bool bluetooth) const;
    void toggleRadio(bool bluetooth);
    void refreshPlans();
    bool planAvailable(int index) const { return plans[index]; }
    bool planActive(int index) const { return activePlan == index; }
    void selectPlan(int index);
    SYSTEM_POWER_STATUS power{};

private:
    HANDLE display{};
    DWORD minimum{};
    DWORD maximum{};
    std::optional<float> level;
    DisplayBrightness internalDisplay;
    struct Radios;
    std::shared_ptr<Radios> radios;
    bool plans[3]{};
    int activePlan{-1};
};

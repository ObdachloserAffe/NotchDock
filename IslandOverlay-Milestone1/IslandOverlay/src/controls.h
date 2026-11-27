#pragma once

#include <windows.h>
#include <optional>
#include <memory>
#include <string_view>


class Controls {
public:
    Controls();
    ~Controls();
    void open(HMONITOR monitor, HWND window, UINT message);
    void close();
    void refreshPower();
    void setBrightness(float value);
    void receiveBrightness();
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
    struct BrightnessWorker;
    std::unique_ptr<BrightnessWorker> brightnessWorker;
    std::optional<float> level;
    struct Radios;
    std::shared_ptr<Radios> radios;
    bool plans[3]{};
    int activePlan{-1};
};

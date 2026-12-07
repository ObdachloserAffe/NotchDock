#include "controls.h"
#include "diagnostics.h"
#include "device_lifecycle.h"
#include "display_brightness.h"

#include <highlevelmonitorconfigurationapi.h>
#include <physicalmonitorenumerationapi.h>
#include <powrprof.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Radios.h>
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <thread>
#include <utility>
#include <mutex>
#include <vector>

namespace {
using namespace winrt::Windows::Devices::Radios;
constexpr GUID powerPlans[]{
    {0xA1841308, 0x3541, 0x4FAB, {0xBC, 0x81, 0xF7, 0x15, 0x56, 0xF2, 0x0B, 0x4A}},
    {0x381B4222, 0xF694, 0x41F0, {0x96, 0x85, 0xFF, 0x5B, 0xB2, 0x60, 0xDF, 0x2E}},
    {0x8C5E7FDA, 0xE8BF, 0x4A96, {0x9A, 0x85, 0xA6, 0xE2, 0x3A, 0x8C, 0x63, 0x5C}}
};
}

struct Controls::Radios {
    struct Slot {
        Radio radio{nullptr};
        Radio::StateChanged_revoker changed;
        bool pending{};
        bool denied{};
    };
    std::mutex mutex;
    HWND window{};
    UINT message{};
    std::vector<Slot> slots[2];
    bool loading{true};

    void notify() {
        const std::lock_guard lock(mutex);
        if (window) PostMessageW(window, message, 0, 0);
    }

    void detach() {
        const std::lock_guard lock(mutex);
        window = nullptr;
    }

    static winrt::fire_and_forget load(std::shared_ptr<Radios> model) {
        try {
            const auto list = co_await Radio::GetRadiosAsync();
            for (const auto& radio : list) {
                const auto kind = radio.Kind();
                if (kind != RadioKind::WiFi && kind != RadioKind::Bluetooth) continue;
                auto& slot = model->slots[kind == RadioKind::Bluetooth].emplace_back();
                slot.radio = radio;
                slot.changed = radio.StateChanged(winrt::auto_revoke,
                    [weak = std::weak_ptr<Radios>(model)](auto&&, auto&&) {
                        if (auto current = weak.lock()) current->notify();
                    });
            }
        } catch (const winrt::hresult_error& error) {
            diagnostics::log(diagnostics::Event::RadioEnumeration, diagnostics::Domain::HResult, error.code());
        } catch (...) {
            diagnostics::log(diagnostics::Event::RadioEnumeration, diagnostics::Domain::Internal, 1);
        }
        model->loading = false;
        model->notify();
    }

    static RadioState state(const Slot& slot) {
        try { return slot.radio.State(); }
        catch (...) { return RadioState::Unknown; }
    }

    static winrt::fire_and_forget toggle(std::shared_ptr<Radios> model, bool bluetooth) {
        auto& devices = model->slots[bluetooth];
        const auto on = std::ranges::any_of(devices, [](const auto& slot) {
            return state(slot) == RadioState::On;
        });
        for (auto& slot : devices) { slot.pending = true; slot.denied = false; }
        try {
            const auto access = co_await Radio::RequestAccessAsync();
            for (auto& slot : devices) {
                const auto current = state(slot);
                if (current != RadioState::On && current != RadioState::Off) continue;
                slot.denied = access != RadioAccessStatus::Allowed;
                if (!slot.denied && ((current == RadioState::On) == on)) {
                    const auto result = co_await slot.radio.SetStateAsync(on ? RadioState::Off : RadioState::On);
                    slot.denied = result != RadioAccessStatus::Allowed;
                }
            }
        } catch (...) {
            for (auto& slot : devices) slot.denied = true;
        }
        for (auto& slot : devices) slot.pending = false;
        model->notify();
    }
};

struct Controls::BrightnessWorker {
    static DWORD ddc(diagnostics::Event event, auto operation) {
        const auto start = std::chrono::steady_clock::now();
        SetLastError(ERROR_SUCCESS);
        const bool ok = operation() != FALSE;
        const auto error = ok ? ERROR_SUCCESS : GetLastError();
        const auto code = !ok && error == ERROR_SUCCESS ? ERROR_GEN_FAILURE : error;
        diagnostics::elapsed(event, diagnostics::Domain::Win32, code, start, std::chrono::milliseconds(250));
        return code;
    }

    struct Device {
        DisplayBrightness internal;
        HANDLE physical{};
        DWORD minimum{}, maximum{};
        std::optional<float> level;

        ~Device() { close(); }
        void close() {
            if (const auto handle = std::exchange(physical, nullptr))
                ddc(diagnostics::Event::DdcRelease, [&] { return DestroyPhysicalMonitor(handle); });
            internal.close();
            level.reset();
        }

        void open(HMONITOR monitor) {
            close();
            level = internal.open(monitor);
            if (level) return;
            DWORD count{};
            if (ddc(diagnostics::Event::DdcEnumerate,
                [&] { return GetNumberOfPhysicalMonitorsFromHMONITOR(monitor, &count); }) || !count) return;
            std::vector<PHYSICAL_MONITOR> monitors(count);
            if (ddc(diagnostics::Event::DdcEnumerate,
                [&] { return GetPhysicalMonitorsFromHMONITOR(monitor, count, monitors.data()); })) return;
            for (const auto& entry : monitors) {
                DWORD current{};
                if (!physical && !ddc(diagnostics::Event::DdcRead,
                    [&] { return GetMonitorBrightness(entry.hPhysicalMonitor, &minimum, &current, &maximum); }) &&
                    maximum > minimum) {
                    physical = entry.hPhysicalMonitor;
                    level = static_cast<float>(std::clamp(current, minimum, maximum) - minimum) /
                        static_cast<float>(maximum - minimum);
                } else ddc(diagnostics::Event::DdcRelease, [&] { return DestroyPhysicalMonitor(entry.hPhysicalMonitor); });
            }
        }

        void set(float value) {
            if (!level) return;
            if (physical) {
                const auto hardwareValue = minimum + static_cast<DWORD>(std::lround(value * (maximum - minimum)));
                const auto error = ddc(diagnostics::Event::DdcWrite,
                    [&] { return SetMonitorBrightness(physical, hardwareValue); });
                if (!error) level = value;
                else if (error == ERROR_INVALID_HANDLE || error == ERROR_DEVICE_NOT_CONNECTED) close();
            } else if (internal.set(value)) level = value;
        }
    };

    std::mutex mutex;
    std::condition_variable_any ready;
    std::optional<HMONITOR> openTarget;
    std::optional<float> desired;
    std::optional<float> result;
    HWND owner{};
    UINT message{};
    unsigned generation{};
    bool closeRequested{}, resultReady{};
    std::jthread thread;

    BrightnessWorker() : thread([this](std::stop_token stop) { run(stop); }) {}
    ~BrightnessWorker() {
        thread.request_stop();
        const auto start = std::chrono::steady_clock::now();
        const auto waited = WaitForSingleObject(thread.native_handle(),
            static_cast<DWORD>(std::chrono::milliseconds(device_lifecycle::shutdownWarning).count()));
        diagnostics::elapsed(diagnostics::Event::DdcShutdownWait, diagnostics::Domain::Win32,
            waited == WAIT_FAILED ? GetLastError() : waited, start, device_lifecycle::shutdownWarning);
        thread.join();
    }

    void run(std::stop_token stop) {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        {
            Device device;
            while (!stop.stop_requested()) {
                std::unique_lock lock(mutex);
                if (!ready.wait(lock, stop, [&] { return openTarget || desired || closeRequested; })) break;
                const auto target = std::exchange(openTarget, std::nullopt);
                const auto value = std::exchange(desired, std::nullopt);
                const bool close = std::exchange(closeRequested, false);
                const auto request = generation;
                lock.unlock();
                try {
                    if (target && SUCCEEDED(com)) device.open(*target);
                    if (value) device.set(*value);
                    if (close) device.close();
                } catch (...) {
                    device.close();
                }
                lock.lock();
                if (owner && generation == request && !desired) {
                    result = device.level;
                    resultReady = true;
                    PostMessageW(owner, message, 0, 0);
                }
            }
        }
        if (SUCCEEDED(com)) CoUninitialize();
    }
};

Controls::Controls() = default;
Controls::~Controls() { close(); }

void Controls::open(HMONITOR monitor, HWND window, UINT message) {
    close();
    refreshPower();
    refreshPlans();
    radios = std::make_shared<Radios>();
    radios->window = window;
    radios->message = message;
    Radios::load(radios);
    try {
        if (!brightnessWorker) brightnessWorker = std::make_unique<BrightnessWorker>();
        auto& worker = *brightnessWorker;
        const std::lock_guard lock(worker.mutex);
        ++worker.generation;
        worker.owner = window;
        worker.message = message;
        worker.openTarget = monitor;
        worker.desired.reset();
        worker.closeRequested = false;
        worker.resultReady = false;
        worker.ready.notify_one();
    } catch (...) {
        diagnostics::log(diagnostics::Event::BrightnessWorker, diagnostics::Domain::Internal, 1);
    }
}

void Controls::close() {
    if (radios) radios->detach();
    radios.reset();
    if (brightnessWorker) {
        auto& worker = *brightnessWorker;
        const std::lock_guard lock(worker.mutex);
        worker.owner = nullptr;
        worker.openTarget.reset();
        worker.resultReady = false;
        worker.closeRequested = true;
        worker.ready.notify_one();
    }
    level.reset();
}

void Controls::refreshPower() {
    if (!GetSystemPowerStatus(&power)) {
        power.ACLineStatus = 255;
        power.BatteryLifePercent = 255;
    }
}

void Controls::setBrightness(float value) {
    if (!brightnessWorker || !level || !std::isfinite(value)) return;
    auto& worker = *brightnessWorker;
    const std::lock_guard lock(worker.mutex);
    level = std::clamp(value, 0.0f, 1.0f);
    worker.desired = level;
    worker.resultReady = false;
    worker.ready.notify_one();
}

void Controls::receiveBrightness() {
    if (!brightnessWorker) return;
    auto& worker = *brightnessWorker;
    const std::lock_guard lock(worker.mutex);
    if (std::exchange(worker.resultReady, false)) level = worker.result;
}

bool Controls::radioOn(bool bluetooth) const {
    return radios && std::ranges::any_of(radios->slots[bluetooth], [](const auto& slot) {
        return Radios::state(slot) == RadioState::On;
    });
}

bool Controls::radioAvailable(bool bluetooth) const {
    if (!radios || radios->loading) return false;
    const auto& devices = radios->slots[bluetooth];
    if (std::ranges::any_of(devices, [](const auto& slot) { return slot.pending; })) return false;
    return std::ranges::any_of(devices, [](const auto& slot) {
        const auto value = Radios::state(slot);
        return value == RadioState::On || value == RadioState::Off;
    });
}

std::wstring_view Controls::radioStatus(bool bluetooth) const {
    if (!radios || radios->loading) return L"Wird geladen";
    const auto& devices = radios->slots[bluetooth];
    if (std::ranges::any_of(devices, [](const auto& slot) { return slot.pending; })) return L"Bitte warten";
    if (std::ranges::any_of(devices, [](const auto& slot) { return slot.denied; })) return L"Blockiert";
    if (!radioAvailable(bluetooth)) return L"Nicht verf\u00FCgbar";
    return radioOn(bluetooth) ? L"Ein" : L"Aus";
}

void Controls::toggleRadio(bool bluetooth) {
    if (radioAvailable(bluetooth)) Radios::toggle(radios, bluetooth);
}

void Controls::refreshPlans() {
    std::ranges::fill(plans, false);
    for (ULONG i = 0;; ++i) {
        GUID scheme{};
        DWORD length = sizeof(scheme);
        if (PowerEnumerate(nullptr, nullptr, nullptr, ACCESS_SCHEME, i,
            reinterpret_cast<UCHAR*>(&scheme), &length) != ERROR_SUCCESS) break;
        for (int j = 0; j < ARRAYSIZE(powerPlans); ++j) {
            if (scheme == powerPlans[j]) plans[j] = true;
        }
    }
    activePlan = -1;
    GUID* scheme{};
    if (PowerGetActiveScheme(nullptr, &scheme) != ERROR_SUCCESS || !scheme) return;
    for (int j = 0; j < ARRAYSIZE(powerPlans); ++j) {
        if (*scheme == powerPlans[j]) activePlan = j;
    }
    LocalFree(scheme);
}

void Controls::selectPlan(int index) {
    if (planAvailable(index)) PowerSetActiveScheme(nullptr, &powerPlans[index]);
    refreshPlans();
}

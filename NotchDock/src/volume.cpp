#include "volume.h"

#include <wrl/implements.h>
#include <mutex>

namespace {
using namespace Microsoft::WRL;

class AudioEvents final : public RuntimeClass<RuntimeClassFlags<ClassicCom>,
    IAudioEndpointVolumeCallback, IMMNotificationClient> {
public:
    AudioEvents(HWND window, UINT message) : window(window), message(message) {}

    void detach() {
        const std::lock_guard lock(mutex);
        window = nullptr;
    }

    IFACEMETHODIMP OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA) override {
        post(false);
        return S_OK;
    }
    IFACEMETHODIMP OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
        if (flow == eRender && role == eMultimedia) post(true);
        return S_OK;
    }
    IFACEMETHODIMP OnDeviceStateChanged(LPCWSTR, DWORD) override { return S_OK; }
    IFACEMETHODIMP OnDeviceAdded(LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP OnDeviceRemoved(LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

private:
    void post(bool deviceChanged) {
        const std::lock_guard lock(mutex);
        if (window) PostMessageW(window, message, deviceChanged, 0);
    }
    std::mutex mutex;
    HWND window;
    UINT message;
};
}

Volume::~Volume() { close(); }

void Volume::open(HWND window, UINT message) {
    close();
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(devices.GetAddressOf())))) return;
    const auto events = Make<AudioEvents>(window, message);
    if (!events || FAILED(events.As(&deviceEvents)) || FAILED(events.As(&volumeEvents)) ||
        FAILED(devices->RegisterEndpointNotificationCallback(deviceEvents.Get()))) {
        close();
        return;
    }
    refresh(true);
}

void Volume::close() {
    if (deviceEvents) static_cast<AudioEvents*>(deviceEvents.Get())->detach();
    if (endpoint) endpoint->UnregisterControlChangeNotify(volumeEvents.Get());
    endpoint.Reset();
    if (devices && deviceEvents) devices->UnregisterEndpointNotificationCallback(deviceEvents.Get());
    volumeEvents.Reset();
    deviceEvents.Reset();
    devices.Reset();
}

void Volume::refresh(bool deviceChanged) {
    if (!devices || !volumeEvents) return;
    if (deviceChanged) {
        if (endpoint) endpoint->UnregisterControlChangeNotify(volumeEvents.Get());
        endpoint.Reset();
        ComPtr<IMMDevice> device;
        if (FAILED(devices->GetDefaultAudioEndpoint(eRender, eMultimedia, device.GetAddressOf())) ||
            FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                reinterpret_cast<void**>(endpoint.GetAddressOf())))) return;
        if (FAILED(endpoint->RegisterControlChangeNotify(volumeEvents.Get()))) {
            endpoint.Reset();
            return;
        }
    }
    if (!endpoint) return;
    BOOL muted{};
    if (SUCCEEDED(endpoint->GetMute(&muted))) silent = muted != FALSE;
    endpoint->GetMasterVolumeLevelScalar(&scalar);
}

void Volume::set(float value) {
    if (!endpoint) return;
    if (SUCCEEDED(endpoint->SetMasterVolumeLevelScalar(value, nullptr))) scalar = value;
    if (silent && value > 0 && SUCCEEDED(endpoint->SetMute(FALSE, nullptr))) silent = false;
}

void Volume::toggleMute() {
    if (endpoint && SUCCEEDED(endpoint->SetMute(!silent, nullptr))) silent = !silent;
}

#pragma once

#include <windows.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

class Volume {
public:
    ~Volume();
    void open(HWND window, UINT message);
    void close();
    void refresh(bool deviceChanged);
    void set(float value);
    void toggleMute();
    bool available() const { return endpoint != nullptr; }
    float level() const { return scalar; }
    bool muted() const { return silent; }

private:
    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> devices;
    Microsoft::WRL::ComPtr<IMMNotificationClient> deviceEvents;
    Microsoft::WRL::ComPtr<IAudioEndpointVolume> endpoint;
    Microsoft::WRL::ComPtr<IAudioEndpointVolumeCallback> volumeEvents;
    float scalar{};
    bool silent{};
};

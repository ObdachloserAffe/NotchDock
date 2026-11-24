#pragma once

#include <windows.h>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class CallDevices {
public:
    enum class Kind { Output, Input, Camera };
    struct Device { std::wstring name, id; };
    struct Frame { UINT width{}, height{}; std::vector<BYTE> pixels; };
    enum class CameraStatus { Closed, Starting, Streaming, Failed };

    CallDevices();
    ~CallDevices();
    void open();
    void close();
    void sample();
    const std::vector<Device>& list(Kind kind) const;
    const Device* selected(Kind kind) const;
    void select(Kind kind, size_t index);
    float peak(Kind kind) const;
    bool muted() const;
    bool canMute() const;
    std::optional<bool> toggleMute();
    void preview(HWND window, UINT message);
    void stopPreview();
    void receiveFrame();
    CameraStatus cameraStatus() const;
    std::shared_ptr<const Frame> frame() const;

private:
    struct State;
    std::unique_ptr<State> state;
};

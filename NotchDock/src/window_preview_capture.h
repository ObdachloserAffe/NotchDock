#pragma once

#include <windows.h>
#include <memory>

class WindowPreviewCapture {
public:
    WindowPreviewCapture();
    ~WindowPreviewCapture();
    bool start(HWND source, SIZE previewSize);
    bool update();
    bool active() const;
    void paint(HDC dc, const RECT& destination) const;
    void stop();
private:
    struct State;
    std::unique_ptr<State> state;
};

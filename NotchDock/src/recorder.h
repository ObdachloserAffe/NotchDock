#pragma once

#include <windows.h>
#include <atomic>
#include <string>
#include <thread>

class ScreenRecorder {
public:
    enum class Status { Idle, Starting, Recording, Saving, SlowSaving, Saved, Incomplete, Failed };
    ~ScreenRecorder();
    void start(HWND window, UINT message, RECT monitor);
    void stop();
    void noteSlowSave();
    void shutdown();
    Status status() const { return phase.load(); }
    const std::wstring& path() const { return output; }

private:
    std::atomic<Status> phase{Status::Idle};
    std::wstring output;
    std::jthread worker;
};

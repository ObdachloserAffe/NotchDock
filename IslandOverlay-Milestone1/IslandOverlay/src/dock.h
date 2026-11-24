#pragma once

#include <windows.h>
#include <memory>

struct Appearance;

class Dock {
public:
    Dock();
    ~Dock();
    bool open(HINSTANCE instance, HWND owner);
    void setAppearance(const Appearance& appearance);
    static bool runRecovery(const wchar_t* commandLine);

private:
    struct State;
    std::unique_ptr<State> state;
};

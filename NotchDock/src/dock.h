#pragma once

#include <windows.h>
#include <memory>

struct Appearance;
class Media;

class Dock {
public:
    Dock();
    ~Dock();
    bool open(HINSTANCE instance, HWND owner, Media& media);
    void close();
    void setAppearance(const Appearance& appearance);
    static constexpr wchar_t instanceMutex[] = L"Local\\NotchDock.Instance";
    static bool runRecovery(const wchar_t* commandLine);

private:
    struct State;
    std::unique_ptr<State> state;
};

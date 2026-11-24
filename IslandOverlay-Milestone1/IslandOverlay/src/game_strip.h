#pragma once

#include <windows.h>
#include <memory>

class GameStrip {
public:
    GameStrip();
    ~GameStrip();
    void update(HINSTANCE instance, HWND owner);
    void close();

private:
    struct State;
    std::unique_ptr<State> state;
};

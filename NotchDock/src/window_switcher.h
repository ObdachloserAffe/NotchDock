#pragma once

#include <windows.h>
#include <dwmapi.h>
#include <string>
#include <vector>

class WindowSwitcher {
public:
    enum class Style { Standard, Fan, Cube };

    ~WindowSwitcher();
    void configure(HINSTANCE instance, Style style);

private:
    struct Entry { HWND window; DWORD process; std::wstring title; };
    struct Card {
        size_t index;
        bool active;
        RECT box;
        POINT points[4];
        LONG slant;
    };
    static WindowSwitcher* current;
    static LRESULT CALLBACK keyboard(int code, WPARAM message, LPARAM data);
    static LRESULT CALLBACK dispatch(HWND window, UINT message, WPARAM wp, LPARAM lp);
    static BOOL CALLBACK collect(HWND candidate, LPARAM self);
    static bool hasAlternative();
    static bool eligible(HWND candidate);
    static bool stillAvailable(const Entry& entry);
    void step(int direction);
    void finish(bool select);
    void updateCards();
    void paint();
    void showThumbnail();
    void clearThumbnail();

    Style style{Style::Standard};
    HHOOK hook{};
    HWND overlay{}, initialForeground{};
    HTHUMBNAIL thumbnail{};
    std::vector<Entry> entries;
    std::vector<Card> cards;
    size_t selected{}, previous{};
    ULONGLONG animationStart{};
    int direction{1};
    bool altTab{}, swallowTabUp{}, swallowEscapeUp{};
};

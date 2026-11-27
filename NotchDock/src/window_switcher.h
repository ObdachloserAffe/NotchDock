#pragma once

#include <windows.h>
#include <dwmapi.h>
#include <string>
#include <vector>

class WindowSwitcher {
public:
    enum class Style { Standard, Coverflow, SnapZoom, GlideTrack, Spring, FadeScale, Fan, Cube };

    ~WindowSwitcher();
    void configure(HINSTANCE instance, Style style);

private:
    struct Entry { HWND window; DWORD process; std::wstring title; };
    struct Card {
        size_t index;
        bool active;
        RECT box;
        POINT face[4]{};
        bool projected{};
    };
    static WindowSwitcher* current;
    static LRESULT CALLBACK keyboard(int code, WPARAM message, LPARAM data);
    static LRESULT CALLBACK dispatch(HWND window, UINT message, WPARAM wp, LPARAM lp);
    static BOOL CALLBACK collect(HWND candidate, LPARAM self);
    static bool hasAlternative();
    static bool eligible(HWND candidate);
    static bool stillAvailable(const Entry& entry);
    void step(int direction);
    void finish(bool select, bool animate = false);
    void hide();
    void updateCards();
    void paint();
    void releasePaintBuffer();
    void updateThumbnail();
    void clearThumbnail();

    Style style{Style::Standard};
    HHOOK hook{};
    HWND overlay{}, initialForeground{};
    HTHUMBNAIL thumbnail{};
    HDC paintBuffer{};
    HBITMAP paintBitmap{};
    SIZE paintSize{};
    std::vector<Entry> entries;
    std::vector<Card> cards;
    size_t selected{}, previous{};
    SIZE thumbnailSize{};
    ULONGLONG animationStart{};
    bool closing{};
    double closeFrom{1.0};
    double trackShift{}, travel{};
    int direction{1};
    bool altTab{}, swallowTabUp{}, swallowEscapeUp{};
};

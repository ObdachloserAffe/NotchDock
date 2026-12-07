#pragma once

#include "window_switcher.h"
#include "ui_motion.h"
#include "phone_devices.h"
#include "phone_security.h"
#include <windows.h>
#include <string>
#include <memory>

namespace glass { class WindowBackdrop; }

struct Appearance {
    enum class Shape { Island, Notch };
    enum class Theme { Black, Graphite, Rose, Lavender, Peach, Sakura };
    enum class Visualizer { Pixels, Bars };
    enum class MusicBackground { Album, Plain };
    enum class Surface { Solid, Glass };
    Shape shape{Shape::Notch};
    Theme theme{Theme::Black};
    Visualizer visualizer{Visualizer::Pixels};
    MusicBackground musicBackground{MusicBackground::Plain};
    Surface surface{Surface::Solid};
    bool maximizeBehindDock{};
    bool gameStrip{};
    WindowSwitcher::Style switcherStyle{};
    unsigned backgroundColor() const;
    unsigned edgeColor() const;
    unsigned accentColor() const;
};

unsigned mixColor(unsigned base, unsigned accent, unsigned amount);
void setPerPixelSurface(HWND window, bool glass);

class Settings {
public:
    Settings();
    ~Settings();
    void load();
    void open(HINSTANCE instance, HWND owner, UINT changed);
    void close();
    void refreshClockFont();
    void refreshPhoneDevices();
    void registerShortcuts(HWND window);
    void unregisterShortcuts();
    bool matchesShortcut(int action, WPARAM id) const {
        return editing < 0 && shortcuts[action].registered && shortcuts[action].id == id;
    }
    bool showClock() const { return clockEnabled; }
    const std::wstring& receiveFolder() const { return uploadFolder; }
    const Appearance& appearance() const { return values; }

private:
    static LRESULT CALLBACK dispatch(HWND window, UINT message, WPARAM wp, LPARAM lp);
    LRESULT handle(UINT message, WPARAM wp, LPARAM lp);
    void paint();
    void pick(int x, int y);
    void changeReceiveFolder(bool reset);
    void activateClockControl(int index);
    void activatePhoneControl(int index);
    void activateSecurityControl(int index);
    void shapeWindow();
    void centerWindow(UINT dpi);
    RECT fittedBounds(UINT dpi);
    int shadowPadding() const;
    void save() const;
    int selected(int row) const;
    int px(int value) const;
    void assignShortcut(int action, UINT modifiers, UINT key);
    std::wstring shortcutLabel(int action) const;
    struct Shortcut { UINT modifiers, key; int id; bool registered{}; };
    Shortcut shortcuts[2]{{MOD_CONTROL | MOD_ALT, 'N', 1}, {MOD_CONTROL | MOD_ALT, 'M', 2}};
    HWND hotkeyWindow{};
    int section{};
    int editing{-1};
    bool clockEnabled{};
    bool clockUsesAnurati{};
    int clockFocus{-1};
    int phoneFocus{-1};
    int securityFocus{-1};
    phone_devices::Preferences phonePreferences;
    phone_security::Settings phoneSecurity;
    std::vector<phone_devices::Device> phoneDevices;
    std::wstring feedback;
    std::wstring uploadFolder;
    HWND window{};
    HWND owner{};
    HWND previousForeground{};
    bool centering{};
    double layoutScale{1.0};
    bool opening{};
    ui_motion::Clock::time_point openedAt{};
    UINT changed{};
    Appearance values;
    std::unique_ptr<glass::WindowBackdrop> liveGlass;
};

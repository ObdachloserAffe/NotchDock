#pragma once

#include "launcher.h"
#include <memory>
#include <unordered_map>

struct Appearance;
namespace glass { class WindowBackdrop; }

class StartMenu {
public:
    StartMenu();
    ~StartMenu();
    void configure(HWND dock, bool enabled);
    void setAppearance(const Appearance& appearance);
    bool toggle(const Appearance& appearance, std::vector<Launcher::Shortcut> pins);
    static constexpr UINT openMessage = WM_APP + 4;

private:
    static StartMenu* active;
    static LRESULT CALLBACK keyboard(int code, WPARAM message, LPARAM data);
    static LRESULT CALLBACK dispatch(HWND window, UINT message, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK child(HWND window, UINT message, WPARAM wp, LPARAM lp,
                                  UINT_PTR id, DWORD_PTR context);
    void close();
    void layout();
    void filter();
    void launch();
    void powerMenu();
    void activatePower(UINT action);
    void draw(const DRAWITEMSTRUCT& item);
    void paint();
    void resize();
    void updateOpening();
    void drawSurface(HDC dc, RECT area, POINT offset = {});
    int px(int value) const;

    HWND dock{}, window{}, search{}, results{}, power{};
    bool powerInteraction{};
    bool powerExpanded{};
    std::array<HWND, 3> powerActions{};
    HHOOK hook{};
    HFONT font{}, titleFont{};
    unsigned base{};
    COLORREF foreground{}, muted{}, selection{}, hoverColor{}, field{}, edge{}, accent{};
    RECT searchBox{};
    RECT outline{};
    ULONGLONG openingStarted{};
    bool glassMode{}, searching{};
    int hover{-1};
    uint64_t backdropRevision{};
    bool backdropSampled{};
    SIZE backdropSize{};
    std::vector<unsigned> backdropPixels;
    std::unique_ptr<glass::WindowBackdrop> backdrop;
    std::unordered_map<std::wstring, HICON> icons;
    UINT candidate{};
    bool loaded{};
    std::vector<Launcher::Shortcut> apps, pins;
    std::vector<const Launcher::Shortcut*> matches;
};

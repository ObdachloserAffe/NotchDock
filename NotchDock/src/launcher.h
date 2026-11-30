#pragma once

#include <windows.h>
#include <array>
#include <string>
#include <vector>

struct IWICImagingFactory;
struct IWICBitmap;

class Launcher {
public:
    enum class Capture { Screenshot, Snip };
    struct Shortcut { std::wstring name, target; };
    static constexpr size_t count = 6;

    void load();
    void edit(HWND owner, size_t index);
    bool launch(HWND owner, size_t index) const;
    static bool launchTarget(HWND owner, const std::wstring& target);
    static std::vector<Shortcut> installedApps();
    static HICON shellIcon(const std::wstring& target);
    static bool capture(Capture action);
    static bool icon(const std::wstring& target, int size, IWICImagingFactory* factory,
                     IWICBitmap** bitmap);
    const Shortcut& at(size_t index) const { return slots[index]; }

private:
    std::array<Shortcut, count> slots;
    void save(size_t index);
};

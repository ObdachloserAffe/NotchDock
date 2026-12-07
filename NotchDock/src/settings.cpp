#include "settings.h"
#include "desktop_clock.h"
#include "glass.h"
#include "glass_backdrop.h"
#include "work_area_layout.h"

#include <windowsx.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <utility>

namespace {
constexpr wchar_t registry[] = L"Software\\IslandOverlay\\Appearance";
constexpr wchar_t windowClass[] = L"IslandOverlay.Appearance";
constexpr int width = 662;
constexpr int height = 439;
constexpr int contentLeft = 158;
constexpr int closeLeft = width - 36;
constexpr int sidebarTop = 53;
constexpr int sidebarStep = 36;
constexpr int rowHeight = 70;
constexpr int firstRow = 49;
constexpr wchar_t anuratiWebsite[] = L"https://www.emmeranrichard.fr";
constexpr wchar_t windowsFonts[] = L"ms-settings:fonts";
constexpr RECT clockControls[]{
    {contentLeft, 84, contentLeft + 197, 110},
    {contentLeft, 150, contentLeft + 160, 179},
    {contentLeft + 170, 150, contentLeft + 342, 179}
};
constexpr wchar_t fontHint[] =
    L"Anurati ist nur f\u00FCr den pers\u00F6nlichen Gebrauch kostenlos. Download und Installation erfolgen durch dich.";
constexpr UINT_PTR openingTimer = 32;
constexpr UINT openingFrameMs = 16;
constexpr auto openingDuration = std::chrono::milliseconds(190);
constexpr double openingScale = 0.96;
struct Choice { PCWSTR label; int width; };
struct Group { PCWSTR title, help; const Choice* choices; size_t count; };
constexpr Choice shape[]{{L"Insel", 57}, {L"Notch", 64}};
constexpr Choice themes[]{{L"Schwarz", 72}, {L"Graphit", 70}, {L"Ros\u00E9", 57},
                          {L"Lavendel", 76}, {L"Pfirsich", 72}, {L"Sakura", 65}};
constexpr Choice visualizers[]{{L"Pixel", 60}, {L"Balken", 66}};
constexpr Choice backgrounds[]{{L"Albumfarben", 103}, {L"Schlicht", 74}};
constexpr Choice surfaces[]{{L"Vollfarbe", 86}, {L"Glas", 60}};
constexpr PCWSTR sections[]{L"Darstellung", L"Tastenk\u00FCrzel", L"Desktop-Uhr", L"System", L"Handy-Transfer", L"Transfer-Schutz"};
constexpr int systemSection = 3;
constexpr int phoneSection = 4;
constexpr int securitySection = 5;
constexpr RECT securityControl(int index) {
    const int top = 84 + index * 75;
    return {contentLeft, top, contentLeft + 275, top + 28};
}
constexpr int phoneActionLeft = width - 146;
constexpr RECT phoneControl(int index) {
    if (index == 0) return {phoneActionLeft, 53, width - 18, 77};
    if (index == 1) return {phoneActionLeft, 83, width - 18, 107};
    if (index == 2) return {phoneActionLeft, 113, width - 18, 137};
    const int top = 149 + (index - 3) * 26;
    return {phoneActionLeft, top, width - 18, top + 23};
}
constexpr int startupSwitchLeft = width - 68;
constexpr int startupSwitchTop = 57;
constexpr int startupSwitchWidth = 48;
constexpr int startupSwitchHeight = 24;
constexpr int maximizeSwitchTop = 130;
constexpr int gameSwitchTop = 203;
constexpr int switcherTop = 306;
constexpr int switcherColumns = 4;
constexpr int switcherChoiceWidth = 112;
constexpr int switcherChoiceStep = 120;
constexpr int switcherRowStep = 32;
constexpr int switcherChoiceHeight = 26;
constexpr wchar_t uploadFolderKey[] = L"PhoneReceiveFolder";
constexpr int folderButtonTop = 387;
constexpr int folderButtonBottom = 413;
constexpr int folderResetLeft = contentLeft + 138;
constexpr PCWSTR switcherLabels[]{L"Standard", L"Coverflow", L"Snap-Zoom", L"Gleitschiene",
                                 L"Spring", L"Fade-Scale", L"F\u00E4cher", L"W\u00FCrfel"};
constexpr RECT switcherChoice(int index) {
    const int left = contentLeft + index % switcherColumns * switcherChoiceStep;
    const int top = switcherTop + index / switcherColumns * switcherRowStep;
    return {left, top, left + switcherChoiceWidth, top + switcherChoiceHeight};
}
constexpr wchar_t startupKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
// Preserve the existing Windows startup registration identity.
constexpr wchar_t startupName[] = L"Komma";

bool startsWithWindows() {
    DWORD bytes{};
    return RegGetValueW(HKEY_CURRENT_USER, startupKey, startupName, RRF_RT_REG_SZ,
        nullptr, nullptr, &bytes) == ERROR_SUCCESS && bytes > sizeof(wchar_t);
}

LSTATUS setStartup(bool enabled) {
    if (!enabled) {
        const auto result = RegDeleteKeyValueW(HKEY_CURRENT_USER, startupKey, startupName);
        return result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND ? ERROR_SUCCESS : result;
    }
    wchar_t path[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    if (!length) return GetLastError();
    if (length + 2 > 260) return ERROR_FILENAME_EXCED_RANGE;
    const std::wstring command = L"\"" + std::wstring(path, length) + L"\"";
    HKEY key{};
    const auto opened = RegCreateKeyExW(HKEY_CURRENT_USER, startupKey, 0, nullptr, 0,
        KEY_SET_VALUE, nullptr, &key, nullptr);
    if (opened != ERROR_SUCCESS) return opened;
    const auto result = RegSetValueExW(key, startupName, 0, REG_SZ, reinterpret_cast<const BYTE*>(command.c_str()),
        static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return result;
}
constexpr PCWSTR shortcutsKeys[]{L"NotchShortcut", L"MuteShortcut"};
constexpr PCWSTR shortcutNames[]{L"Notch \u00F6ffnen und schlie\u00DFen", L"Mikrofon stumm- und einschalten"};
constexpr UINT shortcutModifiers = MOD_CONTROL | MOD_ALT | MOD_SHIFT;
bool supportedKey(UINT key) {
    return (key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9') ||
           (key >= VK_F1 && key <= VK_F11);
}
constexpr Group groups[]{
    {L"Form", L"Schwebende Insel oder b\u00FCndige Notch am oberen Bildschirmrand.", shape, ARRAYSIZE(shape)},
    {L"Farbfl\u00E4che", L"Grundfarbe und Akzent f\u00FCr Notch, Einstellungen und Taskleiste.", themes, ARRAYSIZE(themes)},
    {L"Visualizer", L"Anzeige neben dem Cover in der kompakten Ansicht.", visualizers, ARRAYSIZE(visualizers)},
    {L"Musikhintergrund", L"Schlichte Fl\u00E4che oder weichgezeichnete Farben aus dem Albumcover.", backgrounds, ARRAYSIZE(backgrounds)},
    {L"Oberfl\u00E4che", L"Deckende Farbfl\u00E4che oder durchscheinendes, get\u00F6ntes Glas.", surfaces, ARRAYSIZE(surfaces)}
};

struct Colors { unsigned background, edge, accent; };
constexpr Colors palettes[]{{0x111111, 0x424242, 0xF5F5F5}, {0x27292C, 0x565B61, 0xE7EBEF},
    {0x37272D, 0x8C596D, 0xF1AEC5}, {0x2D283C, 0x756490, 0xD5BEFF},
    {0x3A2D25, 0x966C54, 0xFFC5A2}, {0x3A242D, 0x9A5268, 0xF6A1BC}};

DWORD readValue(PCWSTR key, DWORD fallback, DWORD max) {
    DWORD value{}, size = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, registry, key, RRF_RT_REG_DWORD, nullptr,
        &value, &size) == ERROR_SUCCESS && value < max ? value : fallback;
}
}

unsigned Appearance::backgroundColor() const { return palettes[static_cast<size_t>(theme)].background; }
unsigned Appearance::edgeColor() const { return palettes[static_cast<size_t>(theme)].edge; }
unsigned Appearance::accentColor() const { return palettes[static_cast<size_t>(theme)].accent; }

unsigned mixColor(unsigned base, unsigned accent, unsigned amount) {
    unsigned color{};
    for (unsigned shift : {0u, 8u, 16u}) {
        const unsigned from = (base >> shift) & 255;
        const unsigned to = (accent >> shift) & 255;
        color |= ((from * (100 - amount) + to * amount) / 100) << shift;
    }
    return color;
}

Settings::Settings() : liveGlass(std::make_unique<glass::WindowBackdrop>()) {}
Settings::~Settings() { close(); }

void setPerPixelSurface(HWND window, bool glass) {
    const auto style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    const auto next = glass ? style | WS_EX_LAYERED : style & ~WS_EX_LAYERED;
    if (style != next) SetWindowLongPtrW(window, GWL_EXSTYLE, next);
}

void Settings::load() {
    std::wstring folder(32768, L'\0');
    DWORD bytes = static_cast<DWORD>(folder.size() * sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, registry, uploadFolderKey, RRF_RT_REG_SZ,
            nullptr, folder.data(), &bytes) == ERROR_SUCCESS) {
        folder.resize(wcslen(folder.c_str()));
        uploadFolder = std::move(folder);
    }
    values.shape = static_cast<Appearance::Shape>(readValue(L"Shape", 1, ARRAYSIZE(shape)));
    values.theme = static_cast<Appearance::Theme>(readValue(L"Theme", 0, ARRAYSIZE(themes)));
    values.visualizer = static_cast<Appearance::Visualizer>(readValue(L"Visualizer", 0, ARRAYSIZE(visualizers)));
    values.musicBackground = static_cast<Appearance::MusicBackground>(
        readValue(L"MusicBackground", 1, ARRAYSIZE(backgrounds)));
    values.surface = static_cast<Appearance::Surface>(readValue(L"Surface", 0, ARRAYSIZE(surfaces)));
    clockEnabled = readValue(L"DesktopClock", 0, 2) != 0;
    values.maximizeBehindDock = readValue(L"MaximizeBehindDock", 0, 2) != 0;
    values.gameStrip = readValue(L"GameStrip", 0, 2) != 0;
    values.switcherStyle = static_cast<WindowSwitcher::Style>(readValue(L"WindowSwitcherStyle", 0, ARRAYSIZE(switcherLabels)));
    for (int i = 0; i < 2; ++i) {
        const auto stored = readValue(shortcutsKeys[i], 0, 0x1000000);
        const UINT modifiers = stored >> 16;
        const UINT key = stored & 0xFFFF;
        if (modifiers && !(modifiers & ~shortcutModifiers) && supportedKey(key)) {
            shortcuts[i].modifiers = modifiers;
            shortcuts[i].key = key;
        }
    }
}

void Settings::save() const {
    HKEY key{};
    if (RegCreateKeyExW(HKEY_CURRENT_USER, registry, 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                        &key, nullptr) != ERROR_SUCCESS) return;
    const auto put = [key](PCWSTR name, DWORD value) {
        RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
    };
    put(L"Shape", static_cast<DWORD>(values.shape));
    put(L"Theme", static_cast<DWORD>(values.theme));
    put(L"Visualizer", static_cast<DWORD>(values.visualizer));
    put(L"MusicBackground", static_cast<DWORD>(values.musicBackground));
    put(L"Surface", static_cast<DWORD>(values.surface));
    put(L"DesktopClock", clockEnabled ? 1 : 0);
    put(L"MaximizeBehindDock", values.maximizeBehindDock ? 1 : 0);
    put(L"GameStrip", values.gameStrip ? 1 : 0);
    put(L"WindowSwitcherStyle", static_cast<DWORD>(values.switcherStyle));
    for (int i = 0; i < 2; ++i)
        put(shortcutsKeys[i], (shortcuts[i].modifiers << 16) | shortcuts[i].key);
    RegCloseKey(key);
}

void Settings::registerShortcuts(HWND target) {
    hotkeyWindow = target;
    for (auto& shortcut : shortcuts)
        shortcut.registered = RegisterHotKey(target, shortcut.id, shortcut.modifiers | MOD_NOREPEAT,
                                             shortcut.key) != FALSE;
}

void Settings::unregisterShortcuts() {
    for (auto& shortcut : shortcuts) {
        if (shortcut.registered) UnregisterHotKey(hotkeyWindow, shortcut.id);
        shortcut.registered = false;
    }
    hotkeyWindow = nullptr;
}

void Settings::assignShortcut(int action, UINT modifiers, UINT key) {
    if (!modifiers || !supportedKey(key)) {
        feedback = L"Nimm Strg, Alt oder Umschalt mit A\u2013Z, 0\u20139 oder F1\u2013F11.";
        return;
    }
    auto& shortcut = shortcuts[action];
    if (shortcut.registered && shortcut.modifiers == modifiers && shortcut.key == key) {
        editing = -1;
        feedback.clear();
        return;
    }
    const int id = shortcut.id < 20 ? shortcut.id + 20 : shortcut.id - 20;
    if (!RegisterHotKey(hotkeyWindow, id, modifiers | MOD_NOREPEAT, key)) {
        feedback = L"Dieses K\u00FCrzel ist belegt oder von Windows reserviert.";
        return;
    }
    if (shortcut.registered) UnregisterHotKey(hotkeyWindow, shortcut.id);
    shortcut = {modifiers, key, id, true};
    editing = -1;
    feedback.clear();
    save();
}

std::wstring Settings::shortcutLabel(int action) const {
    const auto& shortcut = shortcuts[action];
    std::wstring label;
    if (shortcut.modifiers & MOD_CONTROL) label += L"Strg + ";
    if (shortcut.modifiers & MOD_ALT) label += L"Alt + ";
    if (shortcut.modifiers & MOD_SHIFT) label += L"Umschalt + ";
    if (shortcut.key >= VK_F1 && shortcut.key <= VK_F11)
        label += L"F" + std::to_wstring(shortcut.key - VK_F1 + 1);
    else label += static_cast<wchar_t>(shortcut.key);
    if (!shortcut.registered) label += L" (belegt)";
    return label;
}

int Settings::px(int value) const {
    return work_area_layout::pixels(value, layoutScale);
}

RECT Settings::fittedBounds(UINT dpi) {
    MONITORINFO monitor{sizeof(monitor)};
    if (!GetMonitorInfoW(MonitorFromPoint(POINT{}, MONITOR_DEFAULTTOPRIMARY), &monitor)) return {};
    const double preferred = (dpi ? dpi : 96) / 96.0;
    // Reserve a pixel for rounding the content and the two shadow margins separately.
    const LONG margin = work_area_layout::pixels(8, preferred) + 1;
    const RECT available = work_area_layout::inset(monitor.rcWork, margin, margin);
    const int shadow = liveGlass->enabled() ? static_cast<int>(glass::settingsGlass.shadowRadius) : 0;
    layoutScale = work_area_layout::fitScale(available, width + 2 * shadow, height + 2 * shadow, preferred);
    const int padding = shadowPadding();
    return work_area_layout::place(available, {px(width) + 2 * padding, px(height) + 2 * padding});
}

void Settings::centerWindow(UINT dpi) {
    const auto bounds = fittedBounds(dpi);
    if (IsRectEmpty(&bounds)) return;
    RECT current{};
    if (GetWindowRect(window, &current) && EqualRect(&bounds, &current)) return;
    const bool alreadyCentering = std::exchange(centering, true);
    if (SetWindowPos(window, nullptr, bounds.left, bounds.top, bounds.right - bounds.left,
                     bounds.bottom - bounds.top, SWP_NOZORDER | SWP_NOACTIVATE)) {
        shapeWindow();
        InvalidateRect(window, nullptr, FALSE);
    }
    centering = alreadyCentering;
}

int Settings::shadowPadding() const {
    return liveGlass->enabled() ? px(static_cast<int>(glass::settingsGlass.shadowRadius)) : 0;
}

void Settings::open(HINSTANCE instance, HWND parent, UINT message) {
    const HWND foreground = GetForegroundWindow();
    refreshClockFont();
    phoneSecurity = phone_security::load();
    const bool created = !window;
    if (!window) {
        WNDCLASSW definition{};
        definition.hInstance = instance;
        definition.lpszClassName = windowClass;
        definition.lpfnWndProc = dispatch;
        definition.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        if (!RegisterClassW(&definition) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return;
        owner = parent;
        changed = message;
        const auto bounds = fittedBounds(GetDpiForWindow(owner));
        if (IsRectEmpty(&bounds)) return;
        const DWORD style = WS_EX_TOOLWINDOW | (values.surface == Appearance::Surface::Glass ? WS_EX_LAYERED : 0);
        window = CreateWindowExW(style, windowClass, L"NotchDock Einstellungen", WS_POPUP,
            bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top,
            owner, nullptr, instance, this);
        if (!window) return;
        shapeWindow();
    }
    if (foreground != window) previousForeground = foreground;
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    liveGlass->sync(window, (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_LAYERED) != 0);
    centerWindow(GetDpiForWindow(window));
    BOOL animations{};
    if (created && liveGlass->enabled() &&
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0) && animations) {
        openedAt = ui_motion::Clock::now();
        opening = SetTimer(window, openingTimer, openingFrameMs, nullptr) != 0;
    }
    InvalidateRect(window, nullptr, FALSE);
    UpdateWindow(window);
    SetForegroundWindow(window);
}

void Settings::close() {
    editing = -1;
    clockFocus = -1;
    feedback.clear();
    if (!window) return;
    const HWND restore = std::exchange(previousForeground, nullptr);
    // Give focus back while the settings window still owns the foreground.
    if (GetForegroundWindow() == window && IsWindowVisible(restore) && !IsIconic(restore))
        SetForegroundWindow(restore);
    DestroyWindow(window);
}

void Settings::refreshClockFont() {
    const bool installed = desktop_clock::hasAnurati();
    if (clockUsesAnurati == installed) return;
    clockUsesAnurati = installed;
    if (installed && clockFocus > 0) clockFocus = 0;
    if (section == 2) {
        feedback.clear();
        if (window) InvalidateRect(window, nullptr, FALSE);
    }
}

void Settings::activateClockControl(int index) {
    if (index < 0 || index >= (clockUsesAnurati ? 1 : static_cast<int>(ARRAYSIZE(clockControls)))) return;
    clockFocus = index;
    feedback.clear();
    if (index == 0) {
        clockEnabled = !clockEnabled;
        save();
        if (owner) PostMessageW(owner, changed, 0, 0);
    } else {
        const auto result = ShellExecuteW(window, L"open", index == 1 ? anuratiWebsite : windowsFonts,
                                          nullptr, nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(result) <= 32)
            feedback = index == 1 ? L"Die Website konnte nicht ge\u00F6ffnet werden." :
                                   L"Die Windows-Schriftarten konnten nicht ge\u00F6ffnet werden.";
    }
    InvalidateRect(window, nullptr, FALSE);
}

void Settings::shapeWindow() {
    if (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_LAYERED) {
        SetWindowRgn(window, nullptr, TRUE);
        return;
    }
    RECT bounds{};
    GetClientRect(window, &bounds);
    const auto region = CreateRoundRectRgn(0, 0, bounds.right, bounds.bottom, px(20), px(20));
    if (region && !SetWindowRgn(window, region, TRUE)) DeleteObject(region);
}

int Settings::selected(int row) const {
    switch (row) {
    case 0: return static_cast<int>(values.shape);
    case 1: return static_cast<int>(values.theme);
    case 2: return static_cast<int>(values.visualizer);
    case 3: return static_cast<int>(values.musicBackground);
    default: return static_cast<int>(values.surface);
    }
}

void Settings::changeReceiveFolder(bool reset) {
    std::wstring folder;
    if (!reset) {
        Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;
        Microsoft::WRL::ComPtr<IShellItem> item;
        FILEOPENDIALOGOPTIONS options{};
        auto result = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(dialog.GetAddressOf()));
        if (SUCCEEDED(result)) result = dialog->GetOptions(&options);
        if (SUCCEEDED(result)) result = dialog->SetOptions(options | FOS_PICKFOLDERS |
            FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        if (SUCCEEDED(result)) result = dialog->SetTitle(L"Empfangsordner f\u00FCr Handy-Dateien");
        if (SUCCEEDED(result)) result = dialog->Show(window);
        if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return;
        if (SUCCEEDED(result)) result = dialog->GetResult(item.GetAddressOf());
        PWSTR path{};
        if (SUCCEEDED(result)) result = item->GetDisplayName(SIGDN_FILESYSPATH, &path);
        if (path) folder.assign(path);
        CoTaskMemFree(path);
        if (FAILED(result) || folder.empty()) {
            feedback = L"Ordner konnte nicht ausgew\u00E4hlt werden.";
            InvalidateRect(window, nullptr, FALSE);
            return;
        }
    }
    const auto result = RegSetKeyValueW(HKEY_CURRENT_USER, registry, uploadFolderKey, REG_SZ,
        folder.c_str(), static_cast<DWORD>((folder.size() + 1) * sizeof(wchar_t)));
    if (result == ERROR_SUCCESS) {
        uploadFolder = std::move(folder);
        feedback = L"Empfangsordner gilt ab der n\u00E4chsten Freigabe.";
    } else {
        feedback = L"Empfangsordner konnte nicht gespeichert werden.";
    }
    InvalidateRect(window, nullptr, FALSE);
}

void Settings::refreshPhoneDevices() {
    if (!window || section != phoneSection) return;
    phonePreferences = phone_devices::preferences();
    phoneDevices = phone_devices::devices();
    if (phoneFocus >= static_cast<int>(phoneDevices.size()) + 3) phoneFocus = 2;
    InvalidateRect(window, nullptr, FALSE);
}

void Settings::activatePhoneControl(int index) {
    const auto prefs = phone_devices::preferences();
    bool ok = false;
    if (index == 0) ok = phone_devices::setPreference(false, !prefs.remember);
    else if (index == 1) ok = phone_devices::setPreference(true, !prefs.automatic);
    else if (index == 2) ok = phone_devices::forget(std::nullopt);
    else if (index >= 3 && static_cast<size_t>(index - 3) < phoneDevices.size())
        ok = phone_devices::forget(phoneDevices[index - 3].id);
    feedback = ok ? L"" : L"\u00C4nderung konnte nicht gespeichert werden.";
    refreshPhoneDevices();
}

void Settings::activateSecurityControl(int index) {
    auto next = phoneSecurity;
    switch (index) {
    case 0: next.publicMode = static_cast<phone_security::PublicMode>((static_cast<int>(next.publicMode) + 1) % 3); break;
    case 1: next.strictMode = static_cast<phone_security::StrictMode>((static_cast<int>(next.strictMode) + 1) % 3); break;
    case 2: next.allTypes = !next.allTypes; break;
    default: return;
    }
    if (phone_security::save(next)) { phoneSecurity = next; feedback.clear(); }
    else feedback = L"\u00C4nderung konnte nicht gespeichert werden.";
    securityFocus = index;
    InvalidateRect(window, nullptr, FALSE);
}

void Settings::pick(int x, int y) {
    const int padding = shadowPadding();
    x -= padding;
    y -= padding;
    if (x < 0 || y < 0 || x >= px(width) || y >= px(height)) return;
    if (x >= px(closeLeft) && y < px(36)) { close(); return; }
    if (x >= px(12) && x < px(contentLeft - 18)) {
        for (int i = 0; i < ARRAYSIZE(sections); ++i) {
            const int top = sidebarTop + i * sidebarStep;
            if (y >= px(top) && y < px(top + 30)) {
                section = i;
                editing = -1;
                clockFocus = -1;
                phoneFocus = -1;
                securityFocus = -1;
                feedback.clear();
                refreshPhoneDevices();
                InvalidateRect(window, nullptr, FALSE);
                return;
            }
        }
    }
    if (section == securitySection) {
        for (int i = 0; i < 3; ++i) {
            const auto box = securityControl(i);
            if (x >= px(box.left) && x < px(box.right) && y >= px(box.top) && y < px(box.bottom))
                activateSecurityControl(i);
        }
        return;
    }
    if (section == phoneSection) {
        const int count = 3 + static_cast<int>(phoneDevices.size());
        for (int i = 0; i < count; ++i) {
            const auto box = phoneControl(i);
            if (x >= px(box.left) && x < px(box.right) && y >= px(box.top) && y < px(box.bottom)) {
                phoneFocus = i;
                activatePhoneControl(i);
                break;
            }
        }
        return;
    }
    if (section == 1) {
        for (int i = 0; i < 2; ++i) {
            const int top = 84 + i * 70;
            if (x >= px(contentLeft) && x < px(contentLeft + 228) && y >= px(top) && y < px(top + 26)) {
                editing = i;
                feedback.clear();
                InvalidateRect(window, nullptr, FALSE);
            }
        }
        return;
    }
    if (section == 2) {
        const int count = clockUsesAnurati ? 1 : static_cast<int>(ARRAYSIZE(clockControls));
        for (int i = 0; i < count; ++i) {
            const auto& box = clockControls[i];
            if (x >= px(box.left) && x < px(box.right) && y >= px(box.top) && y < px(box.bottom)) {
                activateClockControl(i);
                break;
            }
        }
        return;
    }
    if (section == systemSection) {
        if (y >= px(folderButtonTop) && y < px(folderButtonBottom)) {
            if (x >= px(contentLeft) && x < px(contentLeft + 130)) changeReceiveFolder(false);
            if (!uploadFolder.empty() && x >= px(folderResetLeft) && x < px(folderResetLeft + 98))
                changeReceiveFolder(true);
            return;
        }
        if (x >= px(startupSwitchLeft) && x < px(startupSwitchLeft + startupSwitchWidth) &&
            y >= px(startupSwitchTop) && y < px(startupSwitchTop + startupSwitchHeight)) {
            const auto result = setStartup(!startsWithWindows());
            feedback = result == ERROR_SUCCESS ? L"" :
                L"Autostart konnte nicht gespeichert werden (Fehler " + std::to_wstring(result) + L").";
            InvalidateRect(window, nullptr, FALSE);
        }
        if (x >= px(startupSwitchLeft) && x < px(startupSwitchLeft + startupSwitchWidth) &&
            y >= px(maximizeSwitchTop) && y < px(maximizeSwitchTop + startupSwitchHeight)) {
            values.maximizeBehindDock = !values.maximizeBehindDock;
            save();
            InvalidateRect(window, nullptr, FALSE);
            if (owner) PostMessageW(owner, changed, 0, 0);
        }
        if (x >= px(startupSwitchLeft) && x < px(startupSwitchLeft + startupSwitchWidth) &&
            y >= px(gameSwitchTop) && y < px(gameSwitchTop + startupSwitchHeight)) {
            values.gameStrip = !values.gameStrip;
            save();
            InvalidateRect(window, nullptr, FALSE);
            if (owner) PostMessageW(owner, changed, 0, 0);
        }
        if (y >= px(switcherTop) && y < px(switcherTop + switcherRowStep + switcherChoiceHeight)) {
            for (int i = 0; i < ARRAYSIZE(switcherLabels); ++i) {
                const auto box = switcherChoice(i);
                if (x < px(box.left) || x >= px(box.right) ||
                    y < px(box.top) || y >= px(box.bottom)) continue;
                values.switcherStyle = static_cast<WindowSwitcher::Style>(i);
                save();
                InvalidateRect(window, nullptr, FALSE);
                if (owner) PostMessageW(owner, changed, 0, 0);
                break;
            }
        }
        return;
    }
    for (int row = 0; row < ARRAYSIZE(groups); ++row) {
        const int top = firstRow + row * rowHeight + 35;
        if (y < px(top) || y >= px(top + 24)) continue;
        int left = contentLeft;
        for (int i = 0; i < groups[row].count; ++i) {
            const int right = left + groups[row].choices[i].width;
            if (x >= px(left) && x < px(right)) {
                if (selected(row) == i) return;
                switch (row) {
                case 0: values.shape = static_cast<Appearance::Shape>(i); break;
                case 1: values.theme = static_cast<Appearance::Theme>(i); break;
                case 2: values.visualizer = static_cast<Appearance::Visualizer>(i); break;
                case 3: values.musicBackground = static_cast<Appearance::MusicBackground>(i); break;
                case 4:
                    values.surface = static_cast<Appearance::Surface>(i);
                    setPerPixelSurface(window, values.surface == Appearance::Surface::Glass);
                    liveGlass->sync(window, values.surface == Appearance::Surface::Glass);
                    centerWindow(GetDpiForWindow(window));
                    shapeWindow();
                    break;
                }
                save();
                InvalidateRect(window, nullptr, FALSE);
                if (owner) PostMessageW(owner, changed, 0, 0);
                return;
            }
            left = right + 5;
        }
    }
}

void Settings::paint() {
    PAINTSTRUCT paint{};
    const HDC screen = BeginPaint(window, &paint);
    RECT client{};
    GetClientRect(window, &client);
    glass::Frame frame(client.right, client.bottom);
    const bool glassMode = (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_LAYERED) != 0;
    const int padding = shadowPadding();
    const int paneWidth = client.right - 2 * padding;
    const int paneHeight = client.bottom - 2 * padding;
    bool presented = !glassMode;
    const HDC dc = frame.pixels ? frame.dc : screen;
    if (padding) SetViewportOrgEx(dc, padding, padding, nullptr);
    const auto rounded = [&](int left, int top, int right, int bottom, int radius, COLORREF color) {
        if (frame.pixels && radius > 0) {
            GdiFlush();
            const int x = px(left), y = px(top), w = px(right) - x, h = px(bottom) - y;
            const float corner = std::min(px(radius), std::min(w, h)) / 2.0f;
            const unsigned rgb = (GetRValue(color) << 16) | (GetGValue(color) << 8) | GetBValue(color);
            for (int row = std::max(y, 0); row < std::min(y + h, paneHeight); ++row) {
                for (int col = std::max(x, 0); col < std::min(x + w, paneWidth); ++col) {
                    const auto mask = glass::roundedCoverage(col - x, row - y, w, h, corner);
                    if (!mask) continue;
                    auto& pixel = frame.pixels[static_cast<size_t>(row + padding) * client.right + col + padding];
                    pixel = glass::over(glass::coverage(rgb | 0xFF000000, mask), pixel | 0xFF000000);
                }
            }
            return;
        }
        const auto brush = CreateSolidBrush(color);
        const auto previous = SelectObject(dc, brush);
        const auto previousPen = SelectObject(dc, GetStockObject(NULL_PEN));
        RoundRect(dc, px(left), px(top), px(right), px(bottom), px(radius), px(radius));
        SelectObject(dc, previous);
        SelectObject(dc, previousPen);
        DeleteObject(brush);
    };
    const auto rgb = [](unsigned color) {
        return RGB((color >> 16) & 255, (color >> 8) & 255, color & 255);
    };
    const auto background = values.backgroundColor();
    const auto accent = values.accentColor();
    const bool hasBackdrop = glassMode && liveGlass->ready(window, padding);
    if (hasBackdrop) liveGlass->prepare(paneWidth, paneHeight);
    const auto controlInk = [&](unsigned fill, COLORREF fallback) {
        return hasBackdrop ? rgb(glass::contrastInk(fill)) : fallback;
    };
    const auto fill = CreateSolidBrush(rgb(background));
    const RECT pane{0, 0, paneWidth, paneHeight};
    FillRect(dc, &pane, fill);
    DeleteObject(fill);
    SetBkMode(dc, TRANSPARENT);
    const auto font = [&](int size, int weight) {
        return CreateFontW(-px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, glassMode ? ANTIALIASED_QUALITY : CLEARTYPE_QUALITY,
            0, L"Segoe UI");
    };
    const auto body = font(12, FW_NORMAL);
    const auto heading = font(13, FW_SEMIBOLD);
    const auto previousFont = SelectObject(dc, body);
    constexpr COLORREF white = RGB(245, 245, 245);
    const COLORREF muted = glassMode ? RGB(225, 225, 225) : RGB(172, 172, 172);
    glass::Stop stops[5];
    glass::surfaceStops(background, stops, hasBackdrop);
    const float sidebarEdge = static_cast<float>(px(contentLeft - 18));
    const float sidebarFade = static_cast<float>(std::max(1, px(glass::settingsGlass.sidebarFadeDip)));
    const auto tintAt = [&](int x, int y) {
        return glass::pixel(stops, static_cast<float>(x), static_cast<float>(y),
                            paneWidth * (hasBackdrop ? glass::liquid.surfaceAngle : glass::fallbackSurfaceAngle),
                            static_cast<float>(paneHeight));
    };
    const auto sidebarTint = [&](unsigned tint, int x) {
        if (!hasBackdrop || x >= sidebarEdge) return tint;
        const auto weight = std::clamp((sidebarEdge - x) / sidebarFade, 0.0f, 1.0f);
        const unsigned alpha = static_cast<unsigned>(glass::settingsGlass.sidebarOpacity * weight * 255);
        return glass::over(glass::coverage(background | 0xFF000000, alpha), tint);
    };
    const auto text = [&](PCWSTR value, int left, int top, int right, int bottom, COLORREF color,
                          bool bold = false, bool center = false, HFONT overrideFont = nullptr) {
        RECT target{px(left), px(top), px(right), px(bottom)};
        SelectObject(dc, overrideFont ? overrideFont : bold ? heading : body);
        if (hasBackdrop && (color == white || color == muted) && *value) {
            SIZE textSize{};
            GetTextExtentPoint32W(dc, value, lstrlenW(value), &textSize);
            const int last = std::max<int>(target.left, std::min(target.right, target.left + textSize.cx) - 1);
            const int y = std::clamp<int>((target.top + target.bottom) / 2, 0, paneHeight - 1);
            const auto inkAt = [&](int x) {
                x = std::clamp(x, 0, paneWidth - 1);
                const auto tint = sidebarTint(tintAt(x, y), x);
                return glass::contrastInk(glass::over(tint, liveGlass->sample(
                    x, y, paneWidth, paneHeight)));
            };
            const auto first = inkAt(target.left);
            if (first == inkAt((target.left + last) / 2) && first == inkAt(last)) {
                color = rgb(first);
            } else {
                // High-contrast content behind a single line can require a local text surface.
                const RECT label{target.left, target.top, last + 1, target.bottom};
                const auto fill = CreateSolidBrush(rgb(mixColor(background, 0, 25)));
                if (fill) { FillRect(dc, &label, fill); DeleteObject(fill); }
                color = RGB(255, 255, 255);
            }
        }
        SetTextColor(dc, color);
        DrawTextW(dc, value, -1, &target, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX |
                  DT_END_ELLIPSIS | (center ? DT_CENTER : DT_LEFT));
    };
    text(L"NotchDock", 18, 7, 132, 35, white, true);
    text(L"Einstellungen", contentLeft, 7, closeLeft, 35, muted);
    rounded(closeLeft, 8, width - 9, 32, 8, rgb(mixColor(background, accent, 8)));
    text(L"\u00D7", closeLeft, 8, width - 9, 32, controlInk(mixColor(background, accent, 8), white), false, true);
    rounded(contentLeft - 18, 42, contentLeft - 17, height - 14, 0,
            rgb(mixColor(background, accent, glassMode ? 37 : 15)));
    for (int i = 0; i < ARRAYSIZE(sections); ++i) {
        const int top = sidebarTop + i * sidebarStep;
        if (section == i) rounded(12, top, contentLeft - 26, top + 30, 12, rgb(accent));
        text(sections[i], 22, top, contentLeft - 26, top + 30,
             section == i ? controlInk(accent, rgb(background)) : muted, section == i);
    }
    if (section == 0) for (int row = 0; row < ARRAYSIZE(groups); ++row) {
        const auto& group = groups[row];
        const int top = firstRow + row * rowHeight;
        rounded(contentLeft, top - 5, width - 18, top - 4, 0, rgb(mixColor(background, accent, 15)));
        text(group.title, contentLeft, top, width - 18, top + 18, white, true);
        text(group.help, contentLeft, top + 17, width - 18, top + 34, muted);
        int left = contentLeft;
        for (int i = 0; i < group.count; ++i) {
            const int right = left + group.choices[i].width;
            const bool active = selected(row) == i;
            rounded(left, top + 35, right, top + 59, 17,
                    rgb(active ? accent : mixColor(background, accent, 10)));
            text(group.choices[i].label, left, top + 35, right, top + 59,
                 controlInk(active ? accent : mixColor(background, accent, 10),
                            active ? rgb(background) : white), false, true);
            left = right + 5;
        }
    }
    if (section == 1) {
        for (int i = 0; i < 2; ++i) {
            const int top = 84 + i * 70;
            text(shortcutNames[i], contentLeft, top - 27, width - 18, top - 5, white, true);
            rounded(contentLeft, top, contentLeft + 228, top + 26, 13,
                    rgb(editing == i ? accent : mixColor(background, accent, 12)));
            const auto label = editing == i ? std::wstring(L"K\u00FCrzel dr\u00FCcken \u00B7 Esc bricht ab") : shortcutLabel(i);
            text(label.c_str(), contentLeft, top, contentLeft + 228, top + 26,
                 controlInk(editing == i ? accent : mixColor(background, accent, 12),
                            editing == i ? rgb(background) : white), false, true);
        }
        text(feedback.c_str(), contentLeft, 194, width - 18, 220, white);
    }
    if (section == 2) {
        text(L"Desktop-Uhr", contentLeft, 53, width - 18, 77, white, true);
        const auto button = [&](int index, PCWSTR label, unsigned fill, COLORREF fallback) {
            const auto& box = clockControls[index];
            if (clockFocus == index && GetFocus() == window) {
                // Two tones keep the focus outline visible against both the button and the backdrop.
                rounded(box.left - 3, box.top - 3, box.right + 3, box.bottom + 3, 15, RGB(0, 0, 0));
                rounded(box.left - 2, box.top - 2, box.right + 2, box.bottom + 2, 14, RGB(255, 255, 255));
            }
            rounded(box.left, box.top, box.right, box.bottom, 13, rgb(fill));
            text(label, box.left, box.top, box.right, box.bottom, controlInk(fill, fallback), false, true);
        };
        const auto idleFill = mixColor(background, accent, 12);
        button(0, clockEnabled ? L"Desktop-Uhr ausblenden" : L"Desktop-Uhr einblenden",
               clockEnabled ? accent : idleFill, clockEnabled ? rgb(background) : white);
        text(clockUsesAnurati ? L"Schrift: Anurati (installiert)" : L"Schrift: Standard",
             contentLeft, 117, width - 18, 141, muted);
        if (!clockUsesAnurati) {
            button(1, L"Schrift beziehen", idleFill, white);
            button(2, L"Schriftarten \u00F6ffnen", idleFill, white);
            const auto hintFont = font(10, FW_NORMAL);
            text(fontHint, contentLeft, 188, width - 18, 209, muted, false, false, hintFont);
            SelectObject(dc, body);
            if (hintFont) DeleteObject(hintFont);
            text(feedback.c_str(), contentLeft, 211, width - 18, 233, white);
        }
    }
    if (section == systemSection) {
        const auto drawSwitch = [&](int top, bool enabled) {
            rounded(startupSwitchLeft, top, startupSwitchLeft + startupSwitchWidth,
                    top + startupSwitchHeight, startupSwitchHeight,
                    rgb(enabled ? accent : mixColor(background, accent, 28)));
            constexpr int knobSize = 16;
            constexpr int inset = (startupSwitchHeight - knobSize) / 2;
            const int knobLeft = startupSwitchLeft + (enabled ? startupSwitchWidth - inset - knobSize : inset);
            rounded(knobLeft, top + inset, knobLeft + knobSize, top + inset + knobSize,
                    knobSize, controlInk(enabled ? accent : mixColor(background, accent, 28),
                                         enabled ? rgb(background) : white));
        };
        text(L"Autostart", contentLeft, 50, startupSwitchLeft - 12, 74, white, true);
        text(L"NotchDock automatisch bei der Windows-Anmeldung starten.",
             contentLeft, 74, startupSwitchLeft - 12, 94, muted);
        drawSwitch(startupSwitchTop, startsWithWindows());
        text(feedback.c_str(), contentLeft, 102, width - 18, 127, white);
        text(L"Fenster hinter der Taskleiste", contentLeft, 123, startupSwitchLeft - 12, 147, white, true);
        text(L"Maximierte Fenster reichen bis zum unteren Bildschirmrand.",
             contentLeft, 147, startupSwitchLeft - 12, 167, muted);
        drawSwitch(maximizeSwitchTop, values.maximizeBehindDock);
        text(L"Spielleiste", contentLeft, 196, startupSwitchLeft - 12, 220, white, true);
        text(L"Leistungswerte bei randlosem Vollbild oben einblenden.",
             contentLeft, 220, startupSwitchLeft - 12, 240, muted);
        drawSwitch(gameSwitchTop, values.gameStrip);
        text(L"Alt+Tab-Animation", contentLeft, 252, width - 18, 276, white, true);
        text(L"Windows-Ansicht oder animierter Fensterwechsel.", contentLeft, 276, width - 18, 299, muted);
        for (int i = 0; i < ARRAYSIZE(switcherLabels); ++i) {
            const auto box = switcherChoice(i);
            const bool active = static_cast<int>(values.switcherStyle) == i;
            rounded(box.left, box.top, box.right, box.bottom, 17,
                rgb(active ? accent : mixColor(background, accent, 10)));
            text(switcherLabels[i], box.left, box.top, box.right, box.bottom,
                 controlInk(active ? accent : mixColor(background, accent, 10),
                            active ? rgb(background) : white), false, true);
        }
        text(L"Empfangsordner f\u00FCr Handy-Dateien", contentLeft, 364, width - 18, 386, white, true);
        const auto buttonFill = rgb(mixColor(background, accent, 12));
        rounded(contentLeft, folderButtonTop, contentLeft + 130, folderButtonBottom, 13, buttonFill);
        const auto buttonInk = controlInk(mixColor(background, accent, 12), white);
        text(L"Ordner ausw\u00E4hlen", contentLeft, folderButtonTop, contentLeft + 130,
             folderButtonBottom, buttonInk, false, true);
        if (!uploadFolder.empty()) {
            rounded(folderResetLeft, folderButtonTop, folderResetLeft + 98, folderButtonBottom, 13, buttonFill);
            text(L"Standard", folderResetLeft, folderButtonTop, folderResetLeft + 98,
                 folderButtonBottom, buttonInk, false, true);
        }
        const auto destination = uploadFolder.empty() ? std::wstring(L"Downloads\\NotchDock\\Eingang") :
                                                        uploadFolder + L"\\Eingang";
        text(destination.c_str(),
             contentLeft, 414, width - 18, 433, muted);
    }
    if (section == phoneSection) {
        const auto prefs = phonePreferences;
        const auto button = [&](int index, PCWSTR label, bool active = false) {
            const auto box = phoneControl(index);
            if (phoneFocus == index && GetFocus() == window) {
                rounded(box.left - 3, box.top - 3, box.right + 3, box.bottom + 3, 13, RGB(0, 0, 0));
                rounded(box.left - 2, box.top - 2, box.right + 2, box.bottom + 2, 12, RGB(255, 255, 255));
            }
            const auto fill = active ? accent : mixColor(background, accent, 12);
            rounded(box.left, box.top, box.right, box.bottom, 11, rgb(fill));
            text(label, box.left, box.top, box.right, box.bottom, controlInk(fill, white), false, true);
        };
        text(L"Ger\u00E4te merken erlauben", contentLeft, 53, phoneActionLeft - 10, 77, white, true);
        text(L"Bekannte Ger\u00E4te automatisch zulassen", contentLeft, 83, phoneActionLeft - 10, 107, white, true);
        text(L"Gemerkte Ger\u00E4te  \u00B7  Zuletzt genutzt", contentLeft, 113, phoneActionLeft - 10, 137, muted);
        button(0, prefs.remember ? L"An" : L"Aus", prefs.remember);
        button(1, prefs.automatic ? L"An" : L"Aus", prefs.automatic);
        button(2, L"Alle vergessen");
        if (phoneDevices.empty()) text(L"Keine gemerkten Ger\u00E4te.", contentLeft, 149, phoneActionLeft - 10, 172, muted);
        for (size_t i = 0; i < phoneDevices.size(); ++i) {
            const auto index = static_cast<int>(i) + 3;
            const auto box = phoneControl(index);
            const auto& device = phoneDevices[i];
            const auto row = std::wstring(phone_devices::name(device.kind)) + L"   \u00B7   " + phone_devices::lastUsed(device.used);
            text(row.c_str(), contentLeft, box.top, phoneActionLeft - 10, box.bottom, white);
            button(index, L"Vergessen");
        }
        text(feedback.c_str(), contentLeft, 413, width - 18, 435, white);
    }
    if (section == securitySection) {
        constexpr PCWSTR publicLabels[]{L"Fragen", L"Immer sperren", L"Immer erlauben (strenger Modus)"};
        constexpr PCWSTR strictLabels[]{L"Auto", L"Immer an", L"Aus"};
        const PCWSTR labels[]{publicLabels[static_cast<int>(phoneSecurity.publicMode)],
                             strictLabels[static_cast<int>(phoneSecurity.strictMode)],
                             phoneSecurity.allTypes ? L"An (nur im normalen Modus)" : L"Aus"};
        constexpr PCWSTR titles[]{L"Handy-Transfer in \u00F6ffentlichen Netzen", L"Strenger Modus",
                                  L"Alle Dateitypen erlauben"};
        for (int i = 0; i < 3; ++i) {
            const auto box = securityControl(i);
            text(titles[i], contentLeft, box.top - 28, width - 18, box.top - 2, white, true);
            if (securityFocus == i && GetFocus() == window) {
                rounded(box.left - 3, box.top - 3, box.right + 3, box.bottom + 3, 13, RGB(0, 0, 0));
                rounded(box.left - 2, box.top - 2, box.right + 2, box.bottom + 2, 12, RGB(255, 255, 255));
            }
            const auto buttonFill = mixColor(background, accent, 12);
            rounded(box.left, box.top, box.right, box.bottom, 11, rgb(buttonFill));
            text(labels[i], box.left, box.top, box.right, box.bottom, controlInk(buttonFill, white), false, true);
        }
        text(L"In \u00F6ffentlichen Netzen gilt bei Freigabe immer der strenge Modus.",
            contentLeft, 320, width - 18, 351, muted);
        text(feedback.c_str(), contentLeft, 365, width - 18, 393, white);
    }
    SelectObject(dc, previousFont);
    if (heading) DeleteObject(heading);
    if (body) DeleteObject(body);
    if (frame.pixels && glassMode) {
        const float corner = px(20) / 2.0f;
        const float border = static_cast<float>(std::max(1, px(1))) *
            (hasBackdrop ? glass::settingsGlass.rimWidth : 1.0f);
        const int interiorInset = static_cast<int>(std::ceil(corner + border));
        SetViewportOrgEx(frame.dc, 0, 0, nullptr);
        GdiFlush();
        for (int y = 0; y < client.bottom; ++y) {
            const auto rowTint = hasBackdrop ? tintAt(0, y - padding) : 0;
            for (int x = 0; x < client.right; ++x) {
                auto& pixel = frame.pixels[y * client.right + x];
                const int u = x - padding, v = y - padding;
                const bool interior = hasBackdrop && u >= interiorInset && u < paneWidth - interiorInset &&
                    v >= interiorInset && v < paneHeight - interiorInset;
                const unsigned outer = interior ? 255 :
                    glass::roundedCoverage(u, v, paneWidth, paneHeight, corner);
                if (!outer) {
                    pixel = hasBackdrop && padding ? glass::roundedShadow(u, v, paneWidth, paneHeight,
                        corner, static_cast<float>(padding), glass::settingsGlass.shadowOpacity) : 0;
                    continue;
                }
                const unsigned color = pixel & 0xFFFFFF;
                if (color == background) {
                    pixel = hasBackdrop ? sidebarTint(rowTint, u) : tintAt(u, v);
                    if (hasBackdrop)
                        pixel = glass::over(pixel, liveGlass->sample(u, v, paneWidth, paneHeight));
                    const unsigned inner = interior ? 255 : glass::roundedCoverage(u, v, paneWidth, paneHeight,
                                                                 std::max(0.0f, corner - border), border);
                    if (inner < outer) {
                        const auto rim = glass::pixel(hasBackdrop ? glass::settingsGlass.rim : glass::rimStops,
                            static_cast<float>(u), static_cast<float>(v), paneWidth *
                            (hasBackdrop ? glass::liquid.rimAngle : glass::fallbackRimAngle),
                            static_cast<float>(paneHeight));
                        pixel = glass::over(glass::coverage(rim, (outer - inner) * 255 / outer), pixel);
                    }
                } else {
                    pixel = color | 0xFF000000;
                }
                pixel = glass::coverage(pixel, outer);
            }
        }
        if (opening) {
            const double t = std::clamp(std::chrono::duration<double>(ui_motion::Clock::now() - openedAt).count() /
                std::chrono::duration<double>(openingDuration).count(), 0.0, 1.0);
            const double scale = std::lerp(openingScale, 1.0, ui_motion::openingSpring(t));
            glass::Frame scaled(client.right, client.bottom);
            if (scaled.pixels) {
                std::fill_n(scaled.pixels, static_cast<size_t>(client.right) * client.bottom, 0u);
                const int w = std::max(1, static_cast<int>(std::lround(client.right * scale)));
                const int h = std::max(1, static_cast<int>(std::lround(client.bottom * scale)));
                const int left = (client.right - w) / 2, top = (client.bottom - h) / 2;
                SetStretchBltMode(scaled.dc, COLORONCOLOR);
                if (StretchBlt(scaled.dc, left, top, w, h, frame.dc, 0, 0, client.right, client.bottom, SRCCOPY))
                    presented = scaled.present(window, static_cast<BYTE>(std::lround(255 * t)));
            }
        }
        if (!presented) presented = frame.present(window);
    } else if (frame.pixels) {
        BitBlt(screen, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
    }
    EndPaint(window, &paint);
    if (!presented) {
        opening = false;
        KillTimer(window, openingTimer);
        liveGlass->sync(window, false);
        setPerPixelSurface(window, false);
        centerWindow(GetDpiForWindow(window));
        shapeWindow();
        InvalidateRect(window, nullptr, FALSE);
        UpdateWindow(window);
    }
}

LRESULT CALLBACK Settings::dispatch(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<CREATESTRUCTW*>(lp);
        auto* self = static_cast<Settings*>(create->lpCreateParams);
        self->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<Settings*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    return self ? self->handle(message, wp, lp) : DefWindowProcW(window, message, wp, lp);
}

LRESULT Settings::handle(UINT message, WPARAM wp, LPARAM lp) {
    switch (message) {
    case WM_TIMER:
        if (wp == glass::WindowBackdrop::timer) {
            liveGlass->tick(window, shadowPadding());
            return 0;
        }
        if (wp == openingTimer) {
            if (ui_motion::Clock::now() - openedAt >= openingDuration) {
                opening = false;
                KillTimer(window, openingTimer);
            }
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        break;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: paint(); return 0;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        if (section == 2 || section == phoneSection || section == securitySection) InvalidateRect(window, nullptr, FALSE);
        break;
    case WM_NCHITTEST: {
        const int padding = shadowPadding();
        if (!padding) return HTCLIENT;
        POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        RECT area{};
        if (GetWindowRect(window, &area) && InflateRect(&area, -padding, -padding) && !PtInRect(&area, point))
            return HTTRANSPARENT;
        return HTCLIENT;
    }
    case WM_SYSCOMMAND:
        switch (wp & 0xFFF0) {
        case SC_MOVE:
        case SC_SIZE:
        case SC_MAXIMIZE:
        case SC_KEYMENU:
        case SC_MOUSEMENU: return 0;
        default: break;
        }
        break;
    case WM_WINDOWPOSCHANGING:
        if (!centering) reinterpret_cast<WINDOWPOS*>(lp)->flags |= SWP_NOMOVE | SWP_NOSIZE;
        break;
    case WM_CLOSE: close(); return 0;
    case WM_LBUTTONUP: pick(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); return 0;
    case WM_SYSKEYDOWN:
    case WM_KEYDOWN:
        if (editing >= 0) {
            if (wp == VK_ESCAPE) { editing = -1; feedback.clear(); }
            else if (wp != VK_CONTROL && wp != VK_MENU && wp != VK_SHIFT && !(lp & (1L << 30))) {
                UINT modifiers{};
                if (GetKeyState(VK_CONTROL) < 0) modifiers |= MOD_CONTROL;
                if (GetKeyState(VK_MENU) < 0) modifiers |= MOD_ALT;
                if (GetKeyState(VK_SHIFT) < 0) modifiers |= MOD_SHIFT;
                assignShortcut(editing, modifiers, static_cast<UINT>(wp));
            }
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        if (wp == VK_ESCAPE) { close(); return 0; }
        if (message == WM_KEYDOWN && wp == VK_TAB && GetKeyState(VK_CONTROL) < 0) {
            const int count = static_cast<int>(ARRAYSIZE(sections));
            section = (section + (GetKeyState(VK_SHIFT) < 0 ? count - 1 : 1)) % count;
            clockFocus = phoneFocus = securityFocus = -1;
            feedback.clear();
            refreshPhoneDevices();
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        if (message == WM_KEYDOWN && section == securitySection) {
            if (wp == VK_TAB) {
                const bool back = GetKeyState(VK_SHIFT) < 0;
                securityFocus = securityFocus < 0 ? (back ? 2 : 0) : (securityFocus + (back ? 2 : 1)) % 3;
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            }
            if ((wp == VK_RETURN || wp == VK_SPACE) && securityFocus >= 0) {
                if (!(lp & (1L << 30))) activateSecurityControl(securityFocus);
                return 0;
            }
        }
        if (message == WM_KEYDOWN && section == phoneSection) {
            if (wp == VK_TAB) {
                const int count = static_cast<int>(phoneDevices.size()) + 3;
                const bool back = GetKeyState(VK_SHIFT) < 0;
                phoneFocus = phoneFocus < 0 ? (back ? count - 1 : 0) :
                    (phoneFocus + (back ? count - 1 : 1)) % count;
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            }
            if ((wp == VK_RETURN || wp == VK_SPACE) && phoneFocus >= 0) {
                if (!(lp & (1L << 30))) activatePhoneControl(phoneFocus);
                return 0;
            }
        }
        if (message == WM_KEYDOWN && section == 2) {
            if (wp == VK_TAB) {
                const int count = clockUsesAnurati ? 1 : static_cast<int>(ARRAYSIZE(clockControls));
                const bool back = GetKeyState(VK_SHIFT) < 0;
                clockFocus = clockFocus < 0 ? (back ? count - 1 : 0) :
                    (clockFocus + (back ? count - 1 : 1)) % count;
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            }
            if ((wp == VK_RETURN || wp == VK_SPACE) && clockFocus >= 0) {
                if (!(lp & (1L << 30))) activateClockControl(clockFocus);
                return 0;
            }
        }
        break;
    case WM_DPICHANGED: {
        centerWindow(HIWORD(wp));
        shapeWindow();
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE:
        if (message == WM_DISPLAYCHANGE || wp == SPI_SETWORKAREA)
            centerWindow(GetDpiForWindow(window));
        break;
    case WM_NCDESTROY:
        opening = false;
        KillTimer(window, openingTimer);
        liveGlass->sync(window, false);
        return DefWindowProcW(std::exchange(window, nullptr), message, wp, lp);
    default: break;
    }
    return DefWindowProcW(window, message, wp, lp);
}

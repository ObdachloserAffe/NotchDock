#include "start_menu.h"
#include "settings.h"
#include "glass_backdrop.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <powrprof.h>
#include <windowsx.h>
#include <algorithm>
#include <string_view>
#include <utility>

namespace {
constexpr wchar_t menuClass[] = L"NotchDock.StartMenu";
constexpr int searchId = 1;
constexpr int resultsId = 2;
constexpr int powerId = 3;
constexpr int firstPowerActionId = 4;
constexpr const wchar_t* powerLabels[]{L"Energie sparen", L"Herunterfahren", L"Neu starten"};
constexpr int menuWidth = 430;
constexpr int maxRows = 6;
constexpr int rowHeight = 50;
constexpr int listTop = 85;
constexpr int inset = 14;
constexpr int footerHeight = 44;
constexpr UINT_PTR openingTimer = 32;
constexpr double openingDurationMs = 175.0;

bool requestPower(UINT action) {
    HANDLE token{};
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return false;
    TOKEN_PRIVILEGES privileges{1}, previous{};
    DWORD size{};
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    bool success = false;
    if (LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &privileges.Privileges[0].Luid)) {
        SetLastError(ERROR_SUCCESS);
        if (AdjustTokenPrivileges(token, FALSE, &privileges, sizeof(previous), &previous, &size) &&
            GetLastError() == ERROR_SUCCESS) {
            success = action == 1 ? SetSuspendState(FALSE, FALSE, FALSE) != FALSE :
                ExitWindowsEx(action == 2 ? EWX_POWEROFF : EWX_REBOOT,
                    SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED) != FALSE;
            AdjustTokenPrivileges(token, FALSE, &previous, 0, nullptr, nullptr);
        }
    }
    CloseHandle(token);
    return success;
}
constexpr WORD unusedVirtualKey = 0xE8;

COLORREF rgb(unsigned color) {
    return RGB((color >> 16) & 255, (color >> 8) & 255, color & 255);
}

void rounded(HDC dc, RECT area, int radius, COLORREF fill, COLORREF edge) {
    const auto brush = GetStockObject(DC_BRUSH);
    const auto pen = GetStockObject(DC_PEN);
    const auto oldBrush = SelectObject(dc, brush);
    const auto oldPen = SelectObject(dc, pen);
    SetDCBrushColor(dc, fill);
    SetDCPenColor(dc, edge);
    RoundRect(dc, area.left, area.top, area.right, area.bottom, radius, radius);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
}

void label(HDC dc, const wchar_t* text, RECT area, HFONT font, COLORREF color) {
    const auto prior = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &area, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(dc, prior);
}

bool contains(std::wstring_view name, std::wstring_view query) {
    if (query.empty()) return true;
    return FindNLSStringEx(LOCALE_NAME_USER_DEFAULT, FIND_FROMSTART | NORM_IGNORECASE,
        name.data(), static_cast<int>(name.size()), query.data(), static_cast<int>(query.size()),
        nullptr, nullptr, nullptr, 0) >= 0;
}
}

StartMenu* StartMenu::active{};

StartMenu::StartMenu() : backdrop(std::make_unique<glass::WindowBackdrop>()) {}
StartMenu::~StartMenu() {
    configure(nullptr, false);
    for (const auto& [target, icon] : icons) if (icon) DestroyIcon(icon);
}

void StartMenu::configure(HWND owner, bool enabled) {
    if (!enabled || !owner) {
        if (hook) UnhookWindowsHookEx(hook);
        hook = nullptr;
        if (active == this) active = nullptr;
        candidate = 0;
        dock = nullptr;
        if (window) DestroyWindow(window);
        return;
    }
    dock = owner;
    if (!hook) {
        hook = SetWindowsHookExW(WH_KEYBOARD_LL, keyboard, GetModuleHandleW(nullptr), 0);
        if (hook) active = this;
    }
}

LRESULT CALLBACK StartMenu::keyboard(int code, WPARAM message, LPARAM data) {
    if (code != HC_ACTION || !active) return CallNextHookEx(nullptr, code, message, data);
    auto& self = *active;
    const auto& key = *reinterpret_cast<const KBDLLHOOKSTRUCT*>(data);
    if (key.flags & LLKHF_INJECTED) return CallNextHookEx(nullptr, code, message, data);
    const bool released = (key.flags & LLKHF_UP) != 0;
    const bool windows = key.vkCode == VK_LWIN || key.vkCode == VK_RWIN;
    if (!released) {
        if (!windows || (self.candidate && self.candidate != key.vkCode)) {
            self.candidate = 0;
        } else if (!(GetAsyncKeyState(key.vkCode) & 0x8000) &&
                   !(GetAsyncKeyState(key.vkCode == VK_LWIN ? VK_RWIN : VK_LWIN) & 0x8000) &&
                   !(GetAsyncKeyState(VK_SHIFT) & 0x8000) &&
                   !(GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
                   !(GetAsyncKeyState(VK_MENU) & 0x8000)) {
            self.candidate = key.vkCode;
        }
    } else if (windows && std::exchange(self.candidate, 0u) == key.vkCode) {
        // Keep the original Win-down available for system shortcuts. Complete only a
        // solo tap with an unused virtual key so the shell does not open native Start.
        INPUT input[3]{};
        for (auto& entry : input) entry.type = INPUT_KEYBOARD;
        input[0].ki.wVk = input[1].ki.wVk = unusedVirtualKey;
        input[1].ki.dwFlags = KEYEVENTF_KEYUP;
        input[2].ki.wVk = static_cast<WORD>(key.vkCode);
        input[2].ki.dwFlags = KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP;
        if (SendInput(ARRAYSIZE(input), input, sizeof(INPUT)) == ARRAYSIZE(input)) {
            PostMessageW(self.dock, openMessage, 0, 0);
            return 1;
        }
    }
    return CallNextHookEx(nullptr, code, message, data);
}

bool StartMenu::toggle(const Appearance& appearance, std::vector<Launcher::Shortcut> shortcuts) {
    if (window) {
        close();
        return true;
    }
    if (!dock) return false;
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW type{};
    type.hInstance = instance;
    type.lpfnWndProc = dispatch;
    type.lpszClassName = menuClass;
    type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&type) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

    if (!loaded) {
        apps = Launcher::installedApps();
        loaded = !apps.empty();
    }
    pins = std::move(shortcuts);
    for (auto* group : {&pins, &apps}) {
        for (auto& entry : *group) {
            while (entry.name.starts_with(L"- ")) entry.name.erase(0, 2);
        }
    }
    RECT anchor{};
    GetWindowRect(dock, &anchor);
    MONITORINFO monitor{sizeof(monitor)};
    if (!GetMonitorInfoW(MonitorFromWindow(dock, MONITOR_DEFAULTTONEAREST), &monitor)) return false;
    const auto dpi = GetDpiForWindow(dock);
    const auto px = [dpi](int value) { return MulDiv(value, dpi ? dpi : 96, 96); };
    const RECT work = monitor.rcWork;
    const LONG w = std::min<LONG>(px(menuWidth), work.right - work.left);
    const LONG h = std::min<LONG>(px(listTop + rowHeight + inset + footerHeight), work.bottom - work.top);
    const LONG x = std::clamp(anchor.left + (anchor.right - anchor.left - w) / 2, work.left, work.right - w);
    const LONG y = std::clamp(anchor.top - h - px(8), work.top, work.bottom - h);
    setAppearance(appearance);
    const auto popup = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, menuClass,
        L"NotchDock Start", WS_POPUP | WS_CLIPCHILDREN, x, y, w, h, dock, nullptr, instance, this);
    if (!popup) return false;
    setAppearance(appearance);
    filter();
    BOOL animate = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0) && animate &&
        SetTimer(popup, openingTimer, 15, nullptr)) {
        openingStarted = GetTickCount64();
        updateOpening();
    }
    ShowWindow(popup, SW_SHOW);
    SetForegroundWindow(popup);
    if (window == popup) SetFocus(search);
    return true;
}

void StartMenu::setAppearance(const Appearance& appearance) {
    base = appearance.backgroundColor();
    glassMode = appearance.surface == Appearance::Surface::Glass;
    foreground = RGB(247, 247, 249);
    muted = rgb(mixColor(base, 0xF5F5F5, 72));
    selection = rgb(mixColor(base, appearance.accentColor(), 26));
    hoverColor = rgb(mixColor(base, appearance.accentColor(), 15));
    field = rgb(mixColor(base, appearance.accentColor(), 8));
    edge = rgb(glassMode ? mixColor(base, appearance.accentColor(), 45) : appearance.edgeColor());
    accent = rgb(appearance.accentColor());
    backdropSize = {};
    if (!window) return;
    backdrop->sync(window, glassMode);
    InvalidateRect(window, nullptr, FALSE);
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

int StartMenu::px(int value) const {
    const auto dpi = GetDpiForWindow(window);
    return MulDiv(value, dpi ? dpi : 96, 96);
}

void StartMenu::updateOpening() {
    RECT area{};
    GetClientRect(window, &area);
    if (area.right <= 0 || area.bottom <= 0) return;
    if (openingStarted) {
        const double elapsed = static_cast<double>(GetTickCount64() - openingStarted);
        const double remaining = 1.0 - std::min(1.0, elapsed / openingDurationMs);
        if (remaining > 0) {
            const double eased = remaining * remaining * remaining;
            const LONG sideInset = std::lround(area.right * 0.16 * eased);
            area.left += sideInset;
            area.right -= sideInset;
            area.top = std::lround(area.bottom * 0.54 * eased);
        } else {
            openingStarted = 0;
            KillTimer(window, openingTimer);
        }
    }
    if (EqualRect(&outline, &area)) return;
    const int diameter = px(48);
    const auto region = CreateRoundRectRgn(area.left, area.top, area.right, area.bottom, diameter, diameter);
    if (!region) return;
    outline = area;
    if (!SetWindowRgn(window, region, TRUE)) DeleteObject(region);
    InvalidateRect(window, nullptr, FALSE);
}

void StartMenu::resize() {
    RECT anchor{}, popup{};
    MONITORINFO monitor{sizeof(monitor)};
    if (!GetWindowRect(dock, &anchor) || !GetWindowRect(window, &popup) ||
        !GetMonitorInfoW(MonitorFromWindow(dock, MONITOR_DEFAULTTONEAREST), &monitor)) return;
    const auto rows = std::clamp<size_t>(matches.size(), 1, maxRows);
    const auto& work = monitor.rcWork;
    const LONG height = std::min<LONG>(px(listTop + rowHeight * static_cast<int>(rows) + inset + footerHeight),
                                      work.bottom - work.top);
    const LONG y = std::clamp(anchor.top - height - px(8), work.top, work.bottom - height);
    const LONG width = std::min<LONG>(px(menuWidth), work.right - work.left);
    const LONG x = std::clamp(anchor.left + (anchor.right - anchor.left - width) / 2, work.left, work.right - width);
    if (popup.left != x || popup.right - popup.left != width || popup.top != y || popup.bottom - popup.top != height)
        SetWindowPos(window, nullptr, x, y, width, height,
            SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOOWNERZORDER);
    layout();
}

void StartMenu::layout() {
    RECT area{};
    GetClientRect(window, &area);
    const int margin = px(inset);
    searchBox = {margin, px(13), area.right - margin, px(55)};
    const int left = margin + px(40);
    MoveWindow(search, left, px(24), std::max(1L, area.right - margin - left - px(14)), px(23), TRUE);
    MoveWindow(results, margin, px(listTop), std::max(1L, area.right - 2 * margin),
        std::max(1L, area.bottom - px(listTop + inset + footerHeight)), TRUE);
    const int powerTop = std::max(0L, area.bottom - px(42));
    const int powerWidth = px(powerExpanded ? 35 : 94);
    const int powerLeft = powerExpanded ? margin : std::max<LONG>(margin, area.right - margin - powerWidth);
    MoveWindow(power, powerLeft, powerTop, powerWidth, px(30), TRUE);
    const int actionLeft = margin + powerWidth + px(7);
    const int actionSpan = std::max(0L, area.right - margin - actionLeft);
    for (int i = 0; i < ARRAYSIZE(powerLabels); ++i) {
        const int buttonLeft = actionLeft + actionSpan * i / ARRAYSIZE(powerLabels);
        const int buttonRight = actionLeft + actionSpan * (i + 1) / ARRAYSIZE(powerLabels);
        MoveWindow(powerActions[i], buttonLeft, powerTop,
            std::max(1, buttonRight - buttonLeft - px(4)), px(30), TRUE);
        ShowWindow(powerActions[i], powerExpanded ? SW_SHOWNA : SW_HIDE);
    }
    SendMessageW(results, LB_SETITEMHEIGHT, 0, px(rowHeight));
    ShowWindow(results, matches.empty() ? SW_HIDE : SW_SHOWNA);
    InvalidateRect(window, nullptr, FALSE);
}

void StartMenu::filter() {
    wchar_t query[256]{};
    GetWindowTextW(search, query, ARRAYSIZE(query));
    searching = *query != 0;
    hover = -1;
    SendMessageW(results, WM_SETREDRAW, FALSE, 0);
    SendMessageW(results, LB_RESETCONTENT, 0, 0);
    matches.clear();
    const auto append = [&](const auto& entries) {
        for (const auto& entry : entries) {
            if (!contains(entry.name, query) || std::ranges::any_of(matches, [&](const auto* match) {
                return _wcsicmp(match->target.c_str(), entry.target.c_str()) == 0;
            })) continue;
            if (SendMessageW(results, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(entry.name.c_str())) >= 0)
                matches.push_back(&entry);
        }
    };
    append(pins);
    if (*query || pins.empty()) append(apps);
    if (!matches.empty()) SendMessageW(results, LB_SETCURSEL, 0, 0);
    SendMessageW(results, WM_SETREDRAW, TRUE, 0);
    resize();
    InvalidateRect(results, nullptr, FALSE);
}

void StartMenu::launch() {
    const auto index = static_cast<size_t>(SendMessageW(results, LB_GETCURSEL, 0, 0));
    if (index >= matches.size()) return;
    const auto target = matches[index]->target;
    const auto owner = dock;
    close();
    if (!Launcher::launchTarget(owner, target)) MessageBeep(MB_ICONWARNING);
}

void StartMenu::drawSurface(HDC dc, RECT area, POINT offset) {
    if (!glassMode) {
        SetDCBrushColor(dc, rgb(base));
        FillRect(dc, &area, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        return;
    }
    RECT client{};
    GetClientRect(window, &client);
    const SIZE size{std::max(1L, client.right / 3), std::max(1L, client.bottom / 3)};
    const bool sampled = backdrop->ready(window);
    if (sampled != backdropSampled || backdropRevision != backdrop->version() ||
        size.cx != backdropSize.cx || size.cy != backdropSize.cy) {
        backdropSampled = sampled;
        backdropRevision = backdrop->version();
        backdropSize = size;
        backdropPixels.resize(static_cast<size_t>(size.cx) * size.cy);
        glass::Stop stops[5];
        glass::surfaceStops(base, stops);
        for (int y = 0; y < size.cy; ++y) {
            for (int x = 0; x < size.cx; ++x) {
                const auto sample = sampled ? backdrop->sample(x, y, size.cx, size.cy) : (0xFF000000u | base);
                const auto pane = glass::pixel(stops, static_cast<float>(x), static_cast<float>(y),
                    static_cast<float>(size.cx), static_cast<float>(size.cy));
                backdropPixels[static_cast<size_t>(y) * size.cx + x] = glass::over(pane, sample);
            }
        }
    }
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size.cx;
    info.bmiHeader.biHeight = -size.cy;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    const int saved = SaveDC(dc);
    if (!saved) return;
    IntersectClipRect(dc, area.left, area.top, area.right, area.bottom);
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, nullptr);
    StretchDIBits(dc, -offset.x, -offset.y, client.right, client.bottom,
        0, 0, size.cx, size.cy, backdropPixels.data(), &info, DIB_RGB_COLORS, SRCCOPY);
    RestoreDC(dc, saved);
}

void StartMenu::paint() {
    PAINTSTRUCT state{};
    const auto dc = BeginPaint(window, &state);
    drawSurface(dc, state.rcPaint);
    RECT area{};
    GetClientRect(window, &area);
    const auto oldFrameBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    const auto oldFramePen = SelectObject(dc, GetStockObject(DC_PEN));
    SetDCPenColor(dc, edge);
    RoundRect(dc, outline.left, outline.top, outline.right, outline.bottom, px(48), px(48));
    SelectObject(dc, oldFramePen);
    SelectObject(dc, oldFrameBrush);
    SetDCBrushColor(dc, edge);
    const LONG dividerY = area.bottom - px(footerHeight + 6);
    const RECT divider{px(inset + 4), dividerY, area.right - px(inset + 4), dividerY + 1};
    FillRect(dc, &divider, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    rounded(dc, searchBox, px(26), field, GetFocus() == search ? accent : edge);
    const int x = searchBox.left + px(17), y = searchBox.top + px(17);
    const auto pen = CreatePen(PS_SOLID, std::max(1, px(1)), muted);
    const auto oldPen = SelectObject(dc, pen);
    const auto oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Ellipse(dc, x - px(4), y - px(4), x + px(8), y + px(8));
    MoveToEx(dc, x + px(6), y + px(6), nullptr);
    LineTo(dc, x + px(11), y + px(11));
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);

    const wchar_t* heading = searching ? L"Suchergebnisse" : pins.empty() ? L"Alle Apps" : L"Angeheftete Apps";
    label(dc, heading, {px(inset + 3), px(61), searchBox.right, px(83)}, titleFont, muted);
    if (matches.empty()) {
        label(dc, L"Keine passenden Apps", {px(inset + 3), px(88), searchBox.right, px(112)}, titleFont, foreground);
        label(dc, L"Versuche einen anderen Suchbegriff.", {px(inset + 3), px(112), searchBox.right, px(132)}, font, muted);
    }
    EndPaint(window, &state);
}

void StartMenu::draw(const DRAWITEMSTRUCT& item) {
    POINT offset{};
    MapWindowPoints(results, window, &offset, 1);
    drawSurface(item.hDC, item.rcItem, offset);
    if (item.itemID >= matches.size()) return;
    const auto& entry = *matches[item.itemID];
    const bool chosen = (item.itemState & ODS_SELECTED) != 0;
    auto tile = item.rcItem;
    InflateRect(&tile, -px(1), -px(3));
    if (chosen || hover == static_cast<int>(item.itemID))
        rounded(item.hDC, tile, px(22), chosen ? selection : hoverColor, chosen ? edge : hoverColor);

    const int iconSize = px(26);
    const int x = tile.left + px(12), y = (tile.top + tile.bottom - iconSize) / 2;
    auto [icon, added] = icons.try_emplace(entry.target, nullptr);
    if (added) icon->second = Launcher::shellIcon(entry.target);
    if (icon->second) {
        DrawIconEx(item.hDC, x, y, icon->second, iconSize, iconSize, 0, nullptr, DI_NORMAL);
    } else {
        rounded(item.hDC, {x, y, x + iconSize, y + iconSize}, px(9), field, edge);
        rounded(item.hDC, {x + px(6), y + px(7), x + px(20), y + px(19)}, px(4), field, muted);
    }

    const int left = x + iconSize + px(12);
    const int middle = (tile.top + tile.bottom) / 2;
    const bool pinned = std::ranges::any_of(pins, [&](const auto& pin) { return &pin == &entry; });
    label(item.hDC, entry.name.c_str(), {left, tile.top + px(1), tile.right - px(8), middle + px(3)},
        titleFont, foreground);
    label(item.hDC, pinned ? L"Angeheftet" : L"App", {left, middle + px(2), tile.right - px(8), tile.bottom},
        font, muted);
}

void StartMenu::close() {
    if (window) DestroyWindow(window);
}

void StartMenu::powerMenu() {
    powerExpanded = !powerExpanded;
    layout();
    SetFocus(powerExpanded ? powerActions.front() : power);
}

void StartMenu::activatePower(UINT action) {
    powerInteraction = true;
    bool confirmed = action == 1;
    if (action == 2 || action == 3) {
        confirmed = MessageBoxW(window, action == 2 ? L"Den PC jetzt herunterfahren?" :
            L"Den PC jetzt neu starten?", L"NotchDock",
            MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
    }
    powerInteraction = false;
    if (!confirmed || !window) return;
    const auto owner = dock;
    close();
    if (!requestPower(action)) MessageBoxW(owner, L"Windows konnte die Aktion nicht ausf\u00FChren.",
        L"NotchDock", MB_OK | MB_ICONWARNING);
}

LRESULT CALLBACK StartMenu::child(HWND control, UINT message, WPARAM wp, LPARAM lp,
                                 UINT_PTR, DWORD_PTR context) {
    auto& self = *reinterpret_cast<StartMenu*>(context);
    if (control == self.search) {
        if (message == WM_SETFOCUS || message == WM_KILLFOCUS)
            InvalidateRect(self.window, &self.searchBox, FALSE);
        if (message == WM_PAINT && !GetWindowTextLengthW(control)) {
            const auto outcome = DefSubclassProc(control, message, wp, lp);
            const auto dc = GetDC(control);
            if (dc) {
                RECT box{};
                GetClientRect(control, &box);
                box.left += self.px(4);
                label(dc, L"Suchen\u2026", box, self.titleFont, self.muted);
                ReleaseDC(control, dc);
            }
            return outcome;
        }
    }
    if (control == self.results && (message == WM_MOUSEMOVE || message == WM_MOUSELEAVE)) {
        int row = -1;
        if (message == WM_MOUSEMOVE) {
            const auto hit = SendMessageW(control, LB_ITEMFROMPOINT, 0, lp);
            if (!HIWORD(hit) && LOWORD(hit) < self.matches.size()) row = LOWORD(hit);
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, control, 0};
            TrackMouseEvent(&track);
        }
        const int old = std::exchange(self.hover, row);
        if (old != row) {
            for (const int index : {old, row}) {
                RECT item{};
                if (index >= 0 && SendMessageW(control, LB_GETITEMRECT, index,
                        reinterpret_cast<LPARAM>(&item)) != LB_ERR) InvalidateRect(control, &item, FALSE);
            }
        }
    }
    if (message == WM_KEYDOWN) {
        if (wp == VK_ESCAPE) {
            if (self.powerExpanded) self.powerMenu();
            else self.close();
            return 0;
        }
        if (wp == VK_RETURN) {
            if (control == self.power) self.powerMenu();
            else if (const int id = GetDlgCtrlID(control); id >= firstPowerActionId &&
                id < firstPowerActionId + ARRAYSIZE(powerLabels))
                self.activatePower(id - firstPowerActionId + 1);
            else self.launch();
            return 0;
        }
        if ((wp == VK_UP || wp == VK_DOWN) && control == self.search && !self.matches.empty()) {
            const auto row = static_cast<int>(SendMessageW(self.results, LB_GETCURSEL, 0, 0));
            const int next = std::clamp(row + (wp == VK_UP ? -1 : 1), 0, static_cast<int>(self.matches.size()) - 1);
            SendMessageW(self.results, LB_SETCURSEL, next, 0);
            return 0;
        }
        if (wp == VK_TAB) {
            const bool backwards = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            HWND order[6]{self.search};
            int count = 1;
            if (!self.matches.empty()) order[count++] = self.results;
            order[count++] = self.power;
            if (self.powerExpanded) for (const auto button : self.powerActions) order[count++] = button;
            const auto position = std::find(order, order + count, control) - order;
            SetFocus(order[(position + (backwards ? count - 1 : 1)) % count]);
            return 0;
        }
    }
    if (message == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB)) return 0;
    return DefSubclassProc(control, message, wp, lp);
}

LRESULT CALLBACK StartMenu::dispatch(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_NCCREATE) {
        auto* self = static_cast<StartMenu*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        self->window = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<StartMenu*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wp, lp);
    switch (message) {
    case WM_CREATE: {
        const auto instance = GetModuleHandleW(nullptr);
        const int dpi = GetDpiForWindow(hwnd);
        self->font = CreateFontW(-MulDiv(12, dpi ? dpi : 96, 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        self->titleFont = CreateFontW(-MulDiv(15, dpi ? dpi : 96, 96), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        self->search = CreateWindowExW(0, L"EDIT", nullptr, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(searchId)), instance, nullptr);
        self->results = CreateWindowExW(0, L"LISTBOX", nullptr,
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
            0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(resultsId)), instance, nullptr);
        self->power = CreateWindowExW(0, L"BUTTON", L"Ein/Aus", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
            0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(powerId)), instance, nullptr);
        const auto context = reinterpret_cast<DWORD_PTR>(self);
        if (!self->search || !self->results || !self->power || !self->font || !self->titleFont ||
            !SetWindowSubclass(self->search, child, 1, context) ||
            !SetWindowSubclass(self->results, child, 1, context) ||
            !SetWindowSubclass(self->power, child, 1, context)) return -1;
        for (int i = 0; i < ARRAYSIZE(powerLabels); ++i) {
            auto& button = self->powerActions[i];
            button = CreateWindowExW(0, L"BUTTON", powerLabels[i], WS_CHILD | BS_OWNERDRAW,
                0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(firstPowerActionId + i)),
                instance, nullptr);
            if (!button || !SetWindowSubclass(button, child, 1, context)) return -1;
        }
        SendMessageW(self->search, WM_SETFONT, reinterpret_cast<WPARAM>(self->titleFont), FALSE);
        SendMessageW(self->search, EM_SETLIMITTEXT, 255, 0);
        self->layout();
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == searchId && HIWORD(wp) == EN_CHANGE) {
            InvalidateRect(self->search, nullptr, FALSE);
            self->filter();
        }
        if (LOWORD(wp) == resultsId && HIWORD(wp) == LBN_DBLCLK) self->launch();
        if (LOWORD(wp) == powerId && HIWORD(wp) == BN_CLICKED) self->powerMenu();
        if (LOWORD(wp) >= firstPowerActionId && LOWORD(wp) < firstPowerActionId + ARRAYSIZE(powerLabels) &&
            HIWORD(wp) == BN_CLICKED && self->powerExpanded)
            self->activatePower(LOWORD(wp) - firstPowerActionId + 1);
        return 0;
    case WM_DRAWITEM: {
        const auto& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(lp);
        if (item.CtlID >= powerId && item.CtlID < firstPowerActionId + ARRAYSIZE(powerLabels)) {
            POINT offset{};
            MapWindowPoints(item.hwndItem, hwnd, &offset, 1);
            self->drawSurface(item.hDC, item.rcItem, offset);
            const bool focused = (item.itemState & ODS_FOCUS) != 0;
            rounded(item.hDC, item.rcItem, self->px(22),
                item.itemState & ODS_SELECTED ? self->selection : self->field,
                focused ? self->accent : self->edge);
            auto caption = item.rcItem;
            if (item.CtlID != powerId) {
                auto area = caption;
                SetBkMode(item.hDC, TRANSPARENT);
                SetTextColor(item.hDC, self->foreground);
                const auto prior = SelectObject(item.hDC, self->font);
                DrawTextW(item.hDC, powerLabels[item.CtlID - firstPowerActionId], -1,
                    &area, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS);
                SelectObject(item.hDC, prior);
                return TRUE;
            }
            const int x = caption.left + self->px(17);
            const int y = (caption.top + caption.bottom) / 2;
            const int radius = self->px(6);
            const auto pen = CreatePen(PS_SOLID, std::max(1, self->px(1)), self->foreground);
            const auto oldPen = SelectObject(item.hDC, pen);
            Arc(item.hDC, x - radius, y - radius, x + radius + 1, y + radius + 1,
                x - radius, y - radius, x + radius, y - radius);
            MoveToEx(item.hDC, x, y - self->px(8), nullptr);
            LineTo(item.hDC, x, y + self->px(1));
            SelectObject(item.hDC, oldPen);
            DeleteObject(pen);
            caption.left += self->px(31);
            if (!self->powerExpanded) label(item.hDC, L"Ein/Aus", caption, self->titleFont, self->foreground);
        } else {
            self->draw(item);
        }
        return TRUE;
    }
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLOREDIT: {
        auto dc = reinterpret_cast<HDC>(wp);
        SetTextColor(dc, self->foreground);
        const auto fill = message == WM_CTLCOLOREDIT ? self->field : rgb(self->base);
        SetBkColor(dc, fill);
        SetDCBrushColor(dc, fill);
        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
    }
    case WM_ERASEBKGND: return TRUE;
    case WM_SIZE: {
        self->updateOpening();
        return 0;
    }
    case WM_PAINT: self->paint(); return 0;
    case WM_LBUTTONDOWN: {
        const POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        if (PtInRect(&self->searchBox, point)) SetFocus(self->search);
        return 0;
    }
    case WM_TIMER:
        if (wp == openingTimer) {
            self->updateOpening();
            return 0;
        }
        if (wp == glass::WindowBackdrop::timer) {
            const auto revision = self->backdrop->version();
            self->backdrop->tick(hwnd);
            if (revision != self->backdrop->version()) InvalidateRect(self->results, nullptr, FALSE);
            return 0;
        }
        break;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE && !self->powerInteraction) PostMessageW(hwnd, WM_CLOSE, 0, 0);
        break;
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
        return 0;
    case WM_NCDESTROY:
        KillTimer(hwnd, openingTimer);
        self->openingStarted = 0;
        self->outline = {};
        self->backdrop->sync(hwnd, false);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        DeleteObject(self->font);
        DeleteObject(self->titleFont);
        self->font = self->titleFont = nullptr;
        self->window = self->search = self->results = self->power = nullptr;
        self->powerActions = {};
        self->powerExpanded = false;
        self->matches.clear();
        break;
    }
    return DefWindowProcW(hwnd, message, wp, lp);
}

#pragma once

#include <windows.h>
#include <shellapi.h>
#include <cwchar>

class TrayIcon {
public:
    using Notify = decltype(&Shell_NotifyIconW);
    static constexpr UINT id = 1;

    explicit TrayIcon(Notify notify = Shell_NotifyIconW) : notify(notify) {}
    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;
    ~TrayIcon() { remove(); }

    bool add(HWND window, HICON icon, UINT callback) {
        if (registered) return true;
        if (!window || !icon || !callback) return false;
        data = {};
        data.cbSize = sizeof(data);
        data.hWnd = window;
        data.uID = id;
        data.hIcon = icon;
        data.uCallbackMessage = callback;
        data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
        wcscpy_s(data.szTip, L"NotchDock");
        // Explorer can also broadcast TaskbarCreated when its DPI changes.
        // Refresh the same window/id if the shell already retained the icon.
        registered = notify(NIM_ADD, &data) || notify(NIM_MODIFY, &data);
        if (registered) {
            data.uVersion = NOTIFYICON_VERSION_4;
            modern = notify(NIM_SETVERSION, &data) != FALSE;
        }
        return registered;
    }

    void shellRecreated() { registered = modern = false; }

    void remove() {
        if (registered) notify(NIM_DELETE, &data);
        registered = modern = false;
    }

    bool usesModernEvents() const { return modern; }
    bool accepts(WPARAM wp, LPARAM lp) const {
        return registered && (modern ? HIWORD(lp) : wp) == id;
    }

private:
    Notify notify;
    NOTIFYICONDATAW data{};
    bool registered{}, modern{};
};

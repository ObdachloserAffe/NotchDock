#pragma once

#include <windows.h>
#include <shellapi.h>
#include <string_view>

namespace dock_recovery {

struct WorkArea {
    RECT monitor{};
    RECT original{};
    RECT extended{};
    wchar_t device[CCHDEVICENAME]{};
};

inline bool sameMonitor(const WorkArea& saved, const MONITORINFOEXW& current) {
    return saved.device[0] && (current.dwFlags & MONITORINFOF_PRIMARY) &&
        std::wstring_view(saved.device) == current.szDevice &&
        EqualRect(&saved.monitor, &current.rcMonitor);
}

inline bool restoreWorkArea(const WorkArea& saved, const MONITORINFOEXW& current) {
    return sameMonitor(saved, current) && !EqualRect(&saved.original, &saved.extended) &&
        EqualRect(&current.rcWork, &saved.extended);
}

inline HWND taskbarToShow(bool tookOver, HWND current) {
    return tookOver ? current : nullptr;
}

inline bool restoreAutoHide(bool armed, LPARAM original, LPARAM current) {
    return armed && !(original & ABS_AUTOHIDE) && (current & ABS_AUTOHIDE);
}

}

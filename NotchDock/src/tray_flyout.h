#pragma once

#include <windows.h>
#include <algorithm>

namespace tray_flyout {

inline POINT above(RECT work, RECT anchor, SIZE size, LONG gap) {
    const LONG x = anchor.left + (anchor.right - anchor.left - size.cx) / 2;
    return {std::clamp(x, work.left, std::max(work.left, work.right - size.cx)),
            std::clamp(anchor.top - size.cy - gap, work.top, std::max(work.top, work.bottom - size.cy))};
}

}

#pragma once

#include <windows.h>
#include <algorithm>
#include <cmath>

namespace work_area_layout {

inline LONG pixels(double dips, double scale) {
    return std::lround(dips * scale);
}

inline RECT inset(RECT work, LONG margin, LONG topMargin) {
    const LONG x = std::clamp(margin, 0L, std::max(0L, (work.right - work.left - 1) / 2));
    const LONG y = std::clamp(margin, 0L, std::max(0L, (work.bottom - work.top - 1) / 2));
    return {work.left + x, work.top + std::clamp(topMargin, 0L, y), work.right - x, work.bottom - y};
}

inline double fitScale(const RECT& available, double width, double height, double preferred) {
    return std::min({preferred, std::max(1L, available.right - available.left) / width,
                    std::max(1L, available.bottom - available.top) / height});
}

inline RECT place(const RECT& available, SIZE size, LONG trailingWidth = 0, bool centerVertically = true) {
    const LONG spareWidth = std::max(0L, available.right - available.left - size.cx);
    const LONG x = available.left + std::max(0L, (spareWidth - trailingWidth) / 2);
    const LONG y = available.top + (centerVertically ? (available.bottom - available.top - size.cy) / 2 : 0);
    return {x, y, x + size.cx, y + size.cy};
}

}

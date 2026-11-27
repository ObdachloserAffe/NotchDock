#include "window_switcher.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
constexpr wchar_t windowClass[] = L"NotchDock.WindowSwitcher";
constexpr UINT stepMessage = WM_APP + 1;
constexpr UINT finishMessage = WM_APP + 2;
constexpr UINT_PTR frameTimer = 1;
constexpr UINT frameInterval = 15;

double animationDuration(WindowSwitcher::Style style, bool closing) {
    using Style = WindowSwitcher::Style;
    switch (style) {
    case Style::Coverflow: return 230;
    case Style::SnapZoom: return 135;
    case Style::GlideTrack: return 265;
    case Style::Spring: return 360;
    case Style::FadeScale: return closing ? 115 : 185;
    case Style::Fan: return 245;
    case Style::Cube: return 260;
    default: return 1;
    }
}

double progress(ULONGLONG start, WindowSwitcher::Style style, bool closing) {
    if (!start) return 1;
    const auto elapsed = static_cast<double>(GetTickCount64() - start);
    return std::clamp(elapsed / animationDuration(style, closing), 0.0, 1.0);
}

bool down(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

void fill(HDC dc, RECT rect, COLORREF color) {
    const auto brush = CreateSolidBrush(color);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
}
}

WindowSwitcher* WindowSwitcher::current{};

WindowSwitcher::~WindowSwitcher() { configure(nullptr, Style::Standard); }

void WindowSwitcher::configure(HINSTANCE instance, Style next) {
    if (next == style && (next == Style::Standard || hook)) return;
    if (next == Style::Standard) {
        if (hook) UnhookWindowsHookEx(hook);
        hook = nullptr;
        if (current == this) current = nullptr;
        altTab = swallowTabUp = swallowEscapeUp = false;
        finish(false);
        releasePaintBuffer();
        if (overlay) DestroyWindow(overlay);
        overlay = nullptr;
        style = next;
        return;
    }
    finish(false);
    style = next;
    if (hook) {
        const auto flags = GetWindowLongPtrW(overlay, GWL_EXSTYLE);
        SetWindowLongPtrW(overlay, GWL_EXSTYLE, style == Style::FadeScale
            ? flags | WS_EX_LAYERED : flags & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
        return;
    }

    WNDCLASSW definition{};
    definition.hInstance = instance;
    definition.lpfnWndProc = dispatch;
    definition.lpszClassName = windowClass;
    if (!RegisterClassW(&definition) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return;
    const DWORD flags = WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT |
        (style == Style::FadeScale ? WS_EX_LAYERED : 0);
    overlay = CreateWindowExW(flags,
        windowClass, L"NotchDock Alt+Tab", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, this);
    if (!overlay) return;
    current = this;
    hook = SetWindowsHookExW(WH_KEYBOARD_LL, keyboard, instance, 0);
    if (!hook) configure(nullptr, Style::Standard);
}

LRESULT CALLBACK WindowSwitcher::keyboard(int code, WPARAM message, LPARAM data) {
    const auto self = current;
    if (code == HC_ACTION && self) {
        const auto& key = *reinterpret_cast<const KBDLLHOOKSTRUCT*>(data);
        const bool released = message == WM_KEYUP || message == WM_SYSKEYUP;
        if (key.vkCode == VK_TAB && released && self->swallowTabUp) {
            self->swallowTabUp = false;
            return 1;
        }
        if (key.vkCode == VK_ESCAPE && released && self->swallowEscapeUp) {
            self->swallowEscapeUp = false;
            return 1;
        }
        if (key.vkCode == VK_TAB && !released && (key.flags & LLKHF_ALTDOWN) &&
            !down(VK_CONTROL) && !down(VK_LWIN) && !down(VK_RWIN) &&
            (self->altTab || hasAlternative()) &&
            PostMessageW(self->overlay, stepMessage, down(VK_SHIFT), 0)) {
            self->altTab = self->swallowTabUp = true;
            return 1;
        }
        if (self->altTab && key.vkCode == VK_ESCAPE && !released) {
            self->altTab = false;
            self->swallowEscapeUp = true;
            PostMessageW(self->overlay, finishMessage, FALSE, 0);
            return 1;
        }
        if (self->altTab && released &&
            (key.vkCode == VK_LMENU || key.vkCode == VK_RMENU || key.vkCode == VK_MENU)) {
            self->altTab = false;
            PostMessageW(self->overlay, finishMessage, TRUE, 0);
        }
    }
    return CallNextHookEx(nullptr, code, message, data);
}

bool WindowSwitcher::eligible(HWND candidate) {
    if (!IsWindowVisible(candidate) || candidate == GetShellWindow()) return false;
    const auto flags = GetWindowLongPtrW(candidate, GWL_EXSTYLE);
    if ((flags & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) ||
        (GetWindow(candidate, GW_OWNER) && !(flags & WS_EX_APPWINDOW))) return false;
    DWORD cloaked{};
    return FAILED(DwmGetWindowAttribute(candidate, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) || !cloaked;
}

bool WindowSwitcher::stillAvailable(const Entry& entry) {
    DWORD process{};
    return GetWindowThreadProcessId(entry.window, &process) && process == entry.process && eligible(entry.window);
}

bool WindowSwitcher::hasAlternative() {
    struct Search { HWND foreground; bool found; } search{GetForegroundWindow(), false};
    EnumWindows([](HWND candidate, LPARAM context) -> BOOL {
        auto& match = *reinterpret_cast<Search*>(context);
        if (candidate != match.foreground && eligible(candidate) && GetWindowTextLengthW(candidate)) {
            match.found = true;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.found;
}

BOOL CALLBACK WindowSwitcher::collect(HWND candidate, LPARAM context) {
    auto& self = *reinterpret_cast<WindowSwitcher*>(context);
    if (!eligible(candidate)) return TRUE;
    wchar_t title[260]{};
    DWORD process{};
    if (GetWindowThreadProcessId(candidate, &process) && GetWindowTextW(candidate, title, ARRAYSIZE(title)))
        self.entries.push_back({candidate, process, title});
    return TRUE;
}

void WindowSwitcher::step(int nextDirection) {
    if (closing) hide();
    const bool opening = entries.empty();
    if (entries.empty()) {
        const HWND foreground = GetForegroundWindow();
        initialForeground = foreground;
        EnumWindows(collect, reinterpret_cast<LPARAM>(this));
        if (std::ranges::none_of(entries, [&](const auto& entry) { return entry.window != foreground; })) {
            finish(false);
            return;
        }
        const auto active = std::ranges::find(entries, foreground, &Entry::window);
        if (active != entries.end()) std::rotate(entries.begin(), active, active + 1);
        selected = active != entries.end() || nextDirection < 0 ? 0 : entries.size() - 1;
        const HWND anchor = foreground ? foreground : GetDesktopWindow();
        MONITORINFO monitor{sizeof(monitor)};
        if (!GetMonitorInfoW(MonitorFromWindow(anchor, MONITOR_DEFAULTTOPRIMARY), &monitor)) {
            finish(false);
            return;
        }
        const RECT work = monitor.rcWork;
        const int dpi = GetDpiForWindow(anchor);
        const int w = std::min(MulDiv(700, dpi ? dpi : 96, 96), static_cast<int>(work.right - work.left));
        const int h = std::min(MulDiv(346, dpi ? dpi : 96, 96), static_cast<int>(work.bottom - work.top));
        SetWindowPos(overlay, HWND_TOPMOST, work.left + (work.right - work.left - w) / 2,
            work.top + (work.bottom - work.top - h) / 2, w, h, SWP_NOACTIVATE);
    }
    clearThumbnail();
    previous = selected;
    direction = nextDirection;
    travel = std::clamp(trackShift + direction, -1.2, 1.2);
    const size_t increment = direction > 0 ? 1 : entries.size() - 1;
    for (size_t i = 0; i < entries.size(); ++i) {
        selected = (selected + increment) % entries.size();
        if (stillAvailable(entries[selected])) break;
    }
    if (!stillAvailable(entries[selected])) {
        finish(false);
        return;
    }
    if (SUCCEEDED(DwmRegisterThumbnail(overlay, entries[selected].window, &thumbnail)) &&
        (FAILED(DwmQueryThumbnailSourceSize(thumbnail, &thumbnailSize)) ||
         thumbnailSize.cx <= 0 || thumbnailSize.cy <= 0)) {
        clearThumbnail();
    }
    if (opening || style != Style::FadeScale) {
        animationStart = GetTickCount64();
        if (!SetTimer(overlay, frameTimer, frameInterval, nullptr)) animationStart = 0;
    }
    updateCards();
    ShowWindow(overlay, SW_SHOWNOACTIVATE);
}

void WindowSwitcher::finish(bool select, bool animate) {
    HWND target{};
    if (select && !entries.empty()) {
        const size_t increment = direction > 0 ? 1 : entries.size() - 1;
        for (size_t i = 0, index = selected; i < entries.size(); ++i, index = (index + increment) % entries.size()) {
            const auto& entry = entries[index];
            if (!stillAvailable(entry)) continue;
            if (entry.window == initialForeground && index != selected) continue;
            target = entry.window;
            break;
        }
    }
    altTab = false;
    initialForeground = nullptr;
    if (animate && style == Style::FadeScale && overlay && !entries.empty() && !closing) {
        closeFrom = 1 - std::pow(1 - progress(animationStart, style, false), 3);
        closing = true;
        animationStart = GetTickCount64();
        if (!SetTimer(overlay, frameTimer, frameInterval, nullptr)) hide();
    } else {
        hide();
    }
    if (!IsWindow(target)) return;
    if (IsIconic(target)) ShowWindowAsync(target, SW_RESTORE);
    if (SetForegroundWindow(target)) return;
    // Windows may reserve foreground activation for the shell during Alt+Tab.
    using ShellSwitch = void (WINAPI*)(HWND, BOOL);
    const auto shellSwitch = reinterpret_cast<ShellSwitch>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SwitchToThisWindow"));
    if (shellSwitch) shellSwitch(target, TRUE);
    else {
        FLASHWINFO flash{sizeof(flash), target, FLASHW_TRAY, 2, 0};
        FlashWindowEx(&flash);
    }
}

void WindowSwitcher::hide() {
    clearThumbnail();
    if (overlay) {
        KillTimer(overlay, frameTimer);
        ShowWindow(overlay, SW_HIDE);
    }
    entries.clear();
    cards.clear();
    animationStart = 0;
    closing = false;
    trackShift = 0;
}

void WindowSwitcher::clearThumbnail() {
    if (thumbnail) DwmUnregisterThumbnail(thumbnail);
    thumbnail = nullptr;
    thumbnailSize = {};
}

void WindowSwitcher::updateThumbnail() {
    if (!thumbnail || cards.empty()) return;
    const auto& box = cards.back().box;
    const double scale = std::min(0.92 * (box.right - box.left) / thumbnailSize.cx,
                                  0.75 * (box.bottom - box.top) / thumbnailSize.cy);
    const LONG w = std::max(1L, std::lround(thumbnailSize.cx * scale));
    const LONG h = std::max(1L, std::lround(thumbnailSize.cy * scale));
    const LONG x = (box.left + box.right - w) / 2;
    const LONG y = box.top + std::lround((box.bottom - box.top) * 0.40) - h / 2;
    DWM_THUMBNAIL_PROPERTIES properties{};
    properties.dwFlags = DWM_TNP_VISIBLE | DWM_TNP_RECTDESTINATION;
    properties.fVisible = !cards.back().projected;
    properties.rcDestination = {x, y, x + w, y + h};
    if (FAILED(DwmUpdateThumbnailProperties(thumbnail, &properties))) clearThumbnail();
}

void WindowSwitcher::updateCards() {
    if (entries.empty()) return;
    cards.clear();
    RECT area{};
    GetClientRect(overlay, &area);
    const double width = area.right, height = area.bottom;
    const double t = progress(animationStart, style, closing);
    const double ease = 1 - std::pow(1 - t, 3);
    double shift = 0, zoom = 1;
    switch (style) {
    case Style::Coverflow: shift = travel * (1 - ease); break;
    case Style::SnapZoom: zoom = 0.90 + 0.10 * ease; break;
    case Style::GlideTrack: shift = travel * (1 - t * t * (3 - 2 * t)); break;
    case Style::Spring:
        shift = travel * (1 - t) * (1 - t) * std::cos(t * 5.5);
        zoom = 1 - 0.07 * std::abs(shift);
        break;
    case Style::Fan: zoom = 0.94 + 0.06 * ease; break;
    case Style::FadeScale: {
        const double visibility = closing ? closeFrom * (1 - t * t) : ease;
        zoom = 0.93 + 0.07 * visibility;
        SetLayeredWindowAttributes(overlay, 0, static_cast<BYTE>(std::lround(255 * visibility)), LWA_ALPHA);
        break;
    }
    default: break;
    }
    trackShift = shift;

    const bool track = style == Style::GlideTrack;
    const double spacing = track ? 0.30 : 0.34;
    const auto add = [&](int slot, bool active) {
        const size_t index = active ? selected : (selected + (slot < 0 ? entries.size() - 1 : 1)) % entries.size();
        const double position = slot + shift;
        const double emphasis = std::clamp(1 - std::abs(position), 0.0, 1.0);
        const bool fan = style == Style::Fan;
        const double center = width * (0.5 + (fan ? 0.28 * (0.76 + 0.24 * ease) : spacing) * position);
        const double halfW = width * (track ? 0.135 + 0.026 * emphasis : 0.126 + 0.087 * emphasis) * (active ? zoom : 1);
        const double halfH = height * (0.205 + 0.09 * emphasis) * (active ? zoom : 1);
        const double mid = height * (0.52 - 0.02 * emphasis + (fan && !active ? 0.065 * ease : 0));
        Card card{index, active, {std::lround(center - halfW), std::lround(mid - halfH),
            std::lround(center + halfW), std::lround(mid + halfH)}};
        if (fan && !active) {
            const double angle = slot * (0.10 + 0.15 * ease);
            const double sine = std::sin(angle), cosine = std::cos(angle);
            const POINT corners[]{{card.box.left, card.box.top}, {card.box.right, card.box.top},
                                  {card.box.right, card.box.bottom}, {card.box.left, card.box.bottom}};
            for (size_t i = 0; i < ARRAYSIZE(corners); ++i) {
                const double x = corners[i].x - center, y = corners[i].y - mid;
                card.face[i] = {std::lround(center + x * cosine - y * sine),
                                std::lround(mid + x * sine + y * cosine)};
            }
            card.projected = true;
        }
        cards.push_back(card);
    };
    if (style == Style::Cube && t < 1 && previous != selected) {
        // The two faces share a vertical edge throughout the quarter turn.
        const double angle = (t * t * (3 - 2 * t)) * (std::numbers::pi / 2);
        const double front = std::cos(angle), side = std::sin(angle);
        const double faceWidth = width * 0.426, halfHeight = height * 0.295;
        const double middle = height * 0.5;
        const double edge = width * 0.5 + direction * faceWidth * (front - side) / 2;
        const double edgeHeight = halfHeight * (1 + 0.11 * std::sin(2 * angle));
        const auto face = [&](size_t index, bool active, double extent, double farHeight) {
            const double outer = edge + extent;
            const LONG left = std::lround(std::min(edge, outer));
            const LONG right = std::lround(std::max(edge, outer));
            if (right <= left) return;
            const double leftHeight = outer < edge ? farHeight : edgeHeight;
            const double rightHeight = outer < edge ? edgeHeight : farHeight;
            const auto top = [&](double h) { return std::lround(middle - h); };
            const auto bottom = [&](double h) { return std::lround(middle + h); };
            const double inner = std::min(leftHeight, rightHeight);
            cards.push_back({index, active, {left, top(inner), right, bottom(inner)},
                {{left, top(leftHeight)}, {right, top(rightHeight)},
                 {right, bottom(rightHeight)}, {left, bottom(leftHeight)}}, true});
        };
        face(previous, false, -direction * faceWidth * front, halfHeight * (0.70 + 0.30 * front));
        face(selected, true, direction * faceWidth * side, halfHeight * (0.70 + 0.30 * side));
    } else {
        if (style != Style::Cube) {
            if (entries.size() > 2 || (entries.size() == 2 && direction > 0)) add(-1, false);
            if (entries.size() > 2 || (entries.size() == 2 && direction < 0)) add(1, false);
        }
        add(0, true);
    }

    const auto mask = CreateRectRgn(0, 0, 0, 0);
    if (mask) {
        const int radius = std::max(2L, area.bottom / 19);
        for (const auto& card : cards) {
            const auto& box = card.box;
            const auto shape = card.projected ? CreatePolygonRgn(card.face, ARRAYSIZE(card.face), WINDING) :
                CreateRoundRectRgn(box.left, box.top, box.right + 1, box.bottom + 1, radius, radius);
            if (!shape) continue;
            CombineRgn(mask, mask, shape, RGN_OR);
            DeleteObject(shape);
        }
        const auto oldMask = CreateRectRgn(0, 0, 0, 0);
        const bool unchanged = oldMask && GetWindowRgn(overlay, oldMask) != ERROR && EqualRgn(mask, oldMask);
        if (oldMask) DeleteObject(oldMask);
        if (unchanged || !SetWindowRgn(overlay, mask, FALSE)) DeleteObject(mask);
    }
    updateThumbnail();
    InvalidateRect(overlay, nullptr, FALSE);
}

void WindowSwitcher::paint() {
    PAINTSTRUCT paint{};
    const HDC dc = BeginPaint(overlay, &paint);
    RECT area{};
    GetClientRect(overlay, &area);
    if (!paintBuffer || area.right != paintSize.cx || area.bottom != paintSize.cy) {
        releasePaintBuffer();
        paintBuffer = CreateCompatibleDC(dc);
        paintBitmap = CreateCompatibleBitmap(dc, area.right, area.bottom);
        if (paintBuffer && paintBitmap && SelectObject(paintBuffer, paintBitmap))
            paintSize = {area.right, area.bottom};
        else
            releasePaintBuffer();
    }
    if (!paintBuffer) {
        EndPaint(overlay, &paint);
        return;
    }
    const HDC buffer = paintBuffer;
    fill(buffer, area, RGB(23, 23, 25));
    SetBkMode(buffer, TRANSPARENT);
    const double height = area.bottom;
    const auto font = CreateFontW(-std::lround(height * 0.039), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE,
        FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    const auto oldFont = SelectObject(buffer, font);
    const auto label = [&](PCWSTR text, RECT box, COLORREF color) {
        SetTextColor(buffer, color);
        DrawTextW(buffer, text, -1, &box, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    };
    for (const auto& card : cards) {
        const auto& box = card.box;
        const double center = (box.left + box.right) / 2.0;
        const double cardWidth = box.right - box.left;
        const auto brush = CreateSolidBrush(card.active ? RGB(32, 32, 35) : RGB(27, 27, 30));
        const auto pen = CreatePen(PS_SOLID, 1, card.active ? RGB(143, 143, 148) : RGB(52, 52, 56));
        const auto oldBrush = SelectObject(buffer, brush);
        const auto oldPen = SelectObject(buffer, pen);
        const int radius = std::max(2L, area.bottom / 19);
        if (card.projected) Polygon(buffer, card.face, ARRAYSIZE(card.face));
        else RoundRect(buffer, box.left, box.top, box.right + 1, box.bottom + 1, radius, radius);
        SelectObject(buffer, oldPen);
        SelectObject(buffer, oldBrush);
        DeleteObject(pen);
        DeleteObject(brush);
        const int saved = card.projected ? SaveDC(buffer) : 0;
        if (saved) {
            const auto clip = CreatePolygonRgn(card.face, ARRAYSIZE(card.face), WINDING);
            if (clip) {
                ExtSelectClipRgn(buffer, clip, RGN_AND);
                DeleteObject(clip);
            }
        }
        const auto& entry = entries[card.index];
        const LONG labelBottom = box.bottom - std::lround(height * 0.025);
        const LONG labelTop = labelBottom - std::lround(height * 0.08);
        if (!card.active || !thumbnail || card.projected) {
            const auto largeIcon = GetClassLongPtrW(entry.window, GCLP_HICON);
            const auto icon = reinterpret_cast<HICON>(largeIcon ? largeIcon :
                GetClassLongPtrW(entry.window, GCLP_HICONSM));
            const int iconSize = std::lround(height * 0.12);
            if (icon && cardWidth > iconSize + 12)
                DrawIconEx(buffer, std::lround(center - iconSize / 2.0),
                    (box.top + labelTop - iconSize) / 2, icon, iconSize, iconSize, 0, nullptr, DI_NORMAL);
        }
        if (cardWidth > 30) label(entry.title.c_str(),
            {box.left + 12, labelTop, box.right - 12, labelBottom},
            card.active ? RGB(246, 246, 248) : RGB(209, 209, 214));
        if (card.active && style == Style::GlideTrack) {
            const LONG middle = std::lround(center);
            fill(buffer, {middle - 14, labelBottom, middle + 14, labelBottom + 2}, RGB(223, 223, 228));
        }
        if (saved) RestoreDC(buffer, saved);
    }
    BitBlt(dc, 0, 0, area.right, area.bottom, buffer, 0, 0, SRCCOPY);
    SelectObject(buffer, oldFont);
    DeleteObject(font);
    EndPaint(overlay, &paint);
}

void WindowSwitcher::releasePaintBuffer() {
    if (paintBuffer) DeleteDC(paintBuffer);
    if (paintBitmap) DeleteObject(paintBitmap);
    paintBuffer = nullptr;
    paintBitmap = nullptr;
    paintSize = {};
}

LRESULT CALLBACK WindowSwitcher::dispatch(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_NCCREATE) {
        const auto data = reinterpret_cast<const CREATESTRUCTW*>(lp)->lpCreateParams;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(data));
    }
    const auto self = reinterpret_cast<WindowSwitcher*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!self) return DefWindowProcW(window, message, wp, lp);
    switch (message) {
    case stepMessage: self->step(wp ? -1 : 1); return 0;
    case finishMessage: self->finish(wp != 0, true); return 0;
    case WM_PAINT: self->paint(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_NCHITTEST: return HTTRANSPARENT;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_DISPLAYCHANGE: self->finish(false); return 0;
    case WM_TIMER:
        if (wp != frameTimer || !self->animationStart) break;
        if (progress(self->animationStart, self->style, self->closing) >= 1) {
            if (self->closing) {
                self->hide();
                return 0;
            }
            KillTimer(window, frameTimer);
            self->animationStart = 0;
        }
        self->updateCards();
        return 0;
    }
    return DefWindowProcW(window, message, wp, lp);
}

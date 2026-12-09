#include "ui_motion.h"
#include "ui_pixels.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>

#include "dock.h"
#include "dock_recovery.h"
#include "tray_flyout.h"
#include "diagnostics.h"
#include "palette.h"
#include "settings.h"
#include "glass.h"
#include "glass_backdrop.h"
#include "launcher.h"
#include "media.h"
#include "window_preview_capture.h"

#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <commctrl.h>
#include <UIAutomationClient.h>
#include <appmodel.h>
#include <shlobj.h>
#include <shellapi.h>
#include <propkey.h>
#include <propsys.h>
#include <wincodec.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cwchar>
#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using Microsoft::WRL::ComPtr;
constexpr UINT refreshMessage = WM_APP + 1;
constexpr UINT networkMessage = WM_APP + 2;
constexpr UINT dismissMenuMessage = WM_APP + 3;
constexpr UINT_PTR clockTimer = 1;
constexpr UINT_PTR menuTimer = 2;
constexpr UINT_PTR previewTimer = 3;
constexpr UINT_PTR previewLeaveTimer = 4;
constexpr UINT_PTR previewCaptureTimer = 5;
constexpr UINT_PTR hoverMotionTimer = 6;
constexpr UINT_PTR trayTimer = 7;
constexpr UINT peekPositionFlags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER;
constexpr wchar_t previewClass[] = L"NotchDock.DockPreview";
constexpr float dockHeight = 48;
constexpr float iconSize = 22;
constexpr float appWidth = 33;
constexpr float arrowWidth = 21;
constexpr float padding = 6;
constexpr float shoulderWidth = 17;
constexpr wchar_t pinStorage[] = L"Software\\IslandOverlay\\Taskbar";
constexpr wchar_t pinValue[] = L"PinnedApps";
constexpr wchar_t nativeTaskbarClass[] = L"Shell_TrayWnd";
constexpr wchar_t storeFamily[] = L"Microsoft.WindowsStore_8wekyb3d8bbwe";

enum class Network { Offline, Ethernet, Wifi };

bool invokeXamlChevron(HWND taskbar) {
    ComPtr<IUIAutomation2> automation;
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER,
                               IID_PPV_ARGS(automation.GetAddressOf())))) return false;
    automation->put_ConnectionTimeout(150);
    automation->put_TransactionTimeout(150);
    VARIANT value{};
    value.vt = VT_BSTR;
    value.bstrVal = SysAllocString(L"SystemTray.NormalButton");
    if (!value.bstrVal) return false;
    ComPtr<IUIAutomationCondition> normalButton;
    const auto result = automation->CreatePropertyCondition(UIA_ClassNamePropertyId, value, normalButton.GetAddressOf());
    VariantClear(&value);
    if (FAILED(result)) return false;

    struct Search {
        IUIAutomation2* automation;
        IUIAutomationCondition* condition;
        bool invoked{};
    } search{automation.Get(), normalButton.Get()};
    EnumChildWindows(taskbar, [](HWND child, LPARAM context) -> BOOL {
        wchar_t name[80]{};
        if (!GetClassNameW(child, name, ARRAYSIZE(name)) ||
            std::wstring_view(name) != L"Windows.UI.Composition.DesktopWindowContentBridge") return TRUE;
        auto& search = *reinterpret_cast<Search*>(context);
        ComPtr<IUIAutomationElement> root;
        ComPtr<IUIAutomationElementArray> buttons;
        if (FAILED(search.automation->ElementFromHandle(child, root.GetAddressOf())) || !root ||
            FAILED(root->FindAll(TreeScope_Descendants, search.condition, buttons.GetAddressOf())) || !buttons) return TRUE;
        int count{};
        if (FAILED(buttons->get_Length(&count))) return TRUE;
        for (int i = 0; i < count; ++i) {
            ComPtr<IUIAutomationElement> candidate;
            BSTR label{};
            if (FAILED(buttons->GetElement(i, candidate.GetAddressOf())) || !candidate ||
                FAILED(candidate->get_CurrentName(&label))) continue;
            const std::unique_ptr<OLECHAR, decltype(&SysFreeString)> owned(label, SysFreeString);
            if (!label || (_wcsicmp(label, L"Show hidden icons") &&
                           _wcsicmp(label, L"Ausgeblendete Symbole einblenden") &&
                           _wcsicmp(label, L"Ausgeblendete Symbole anzeigen"))) continue;
            ComPtr<IUIAutomationInvokePattern> invoke;
            search.invoked = SUCCEEDED(candidate->GetCurrentPatternAs(UIA_InvokePatternId,
                IID_PPV_ARGS(invoke.GetAddressOf()))) && invoke && SUCCEEDED(invoke->Invoke());
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.invoked;
}

Network networkStatus() {
    MIB_IF_TABLE2* interfaces{};
    if (GetIfTable2(&interfaces) != NO_ERROR) return Network::Offline;
    MIB_IPFORWARD_TABLE2* routes{};
    GetIpForwardTable2(AF_UNSPEC, &routes);
    auto best = std::numeric_limits<uint64_t>::max();
    Network result = Network::Offline;
    for (ULONG i = 0; i < interfaces->NumEntries; ++i) {
        const auto& adapter = interfaces->Table[i];
        if (adapter.OperStatus != IfOperStatusUp ||
            !adapter.InterfaceAndOperStatusFlags.HardwareInterface ||
            adapter.InterfaceAndOperStatusFlags.NotMediaConnected) continue;
        const bool wifi = adapter.Type == IF_TYPE_IEEE80211;
        if (!wifi && adapter.Type != IF_TYPE_ETHERNET_CSMACD) continue;

        // Prefer the lowest-metric physical default route; a LAN without a gateway
        // is still a local connection. Break ties in favor of Ethernet.
        uint64_t priority = (uint64_t{1} << 40) + wifi;
        for (ULONG j = 0; routes && j < routes->NumEntries; ++j) {
            const auto& route = routes->Table[j];
            if (route.InterfaceLuid.Value != adapter.InterfaceLuid.Value ||
                route.DestinationPrefix.PrefixLength != 0) continue;
            MIB_IPINTERFACE_ROW ip{};
            InitializeIpInterfaceEntry(&ip);
            ip.InterfaceLuid = adapter.InterfaceLuid;
            ip.Family = route.DestinationPrefix.Prefix.si_family;
            const auto metric = GetIpInterfaceEntry(&ip) == NO_ERROR ? ip.Metric : 0;
            priority = std::min(priority, 2 * (static_cast<uint64_t>(route.Metric) + metric) + wifi);
        }
        if (priority < best) {
            best = priority;
            result = wifi ? Network::Wifi : Network::Ethernet;
        }
    }
    if (routes) FreeMibTable(routes);
    FreeMibTable(interfaces);
    return result;
}

bool isStoreWindow(HWND window, std::wstring_view title) {
    if (title == L"Microsoft Store") return true;
    DWORD pid{};
    GetWindowThreadProcessId(window, &pid);
    const HANDLE process = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
    if (!process) return false;
    wchar_t family[PACKAGE_FAMILY_NAME_MAX_LENGTH + 1]{};
    UINT32 length = ARRAYSIZE(family);
    const LONG result = GetPackageFamilyName(process, &length, family);
    CloseHandle(process);
    return result == ERROR_SUCCESS && std::wstring_view(family) == storeFamily;
}

void showNativeTaskbar(bool tookOver) {
    if (const auto current = dock_recovery::taskbarToShow(tookOver, FindWindowW(nativeTaskbarClass, nullptr)))
        ShowWindowAsync(current, SW_SHOWNOACTIVATE);
}

MONITORINFOEXW recoveryMonitor(const dock_recovery::WorkArea& saved) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    const POINT point{saved.monitor.left, saved.monitor.top};
    GetMonitorInfoW(MonitorFromPoint(point, MONITOR_DEFAULTTONULL), reinterpret_cast<MONITORINFO*>(&info));
    return info;
}

void restoreWorkArea(dock_recovery::WorkArea saved) {
    if (dock_recovery::restoreWorkArea(saved, recoveryMonitor(saved)))
        SystemParametersInfoW(SPI_SETWORKAREA, 0, &saved.original, SPIF_SENDCHANGE);
}

void setTrayState(HWND taskbar, LPARAM state) {
    if (!taskbar || taskbar != FindWindowW(nativeTaskbarClass, nullptr)) return;
    APPBARDATA data{sizeof(data)};
    data.hWnd = taskbar;
    data.lParam = state;
    SHAppBarMessage(ABM_SETSTATE, &data);
}

LPARAM trayState() {
    APPBARDATA data{sizeof(data)};
    return static_cast<LPARAM>(SHAppBarMessage(ABM_GETSTATE, &data));
}

void restoreAutoHide(bool armed, LPARAM original) {
    const auto current = trayState();
    if (dock_recovery::restoreAutoHide(armed, original, current))
        setTrayState(FindWindowW(nativeTaskbarClass, nullptr), current & ~static_cast<LPARAM>(ABS_AUTOHIDE));
}

int iconWidth(HICON icon) {
    ICONINFO info{};
    if (!icon || !GetIconInfo(icon, &info)) return 0;
    BITMAP bitmap{};
    const int bytes = GetObjectW(info.hbmColor ? info.hbmColor : info.hbmMask,
                                 sizeof(bitmap), &bitmap);
    if (info.hbmColor) DeleteObject(info.hbmColor);
    if (info.hbmMask) DeleteObject(info.hbmMask);
    return bytes ? bitmap.bmWidth : 0;
}

bool isForeground(HWND window) {
    const HWND foreground = GetForegroundWindow();
    return foreground && (foreground == window || GetAncestor(foreground, GA_ROOTOWNER) == window);
}

void shortcut(WORD key = 0, bool withAlt = false) {
    INPUT inputs[6]{};
    UINT count{};
    const auto add = [&](WORD code, DWORD flags) {
        auto& input = inputs[count++];
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = code;
        input.ki.dwFlags = flags;
    };
    add(VK_LWIN, 0);
    if (withAlt) add(VK_LMENU, 0);
    if (key) {
        add(key, 0);
        add(key, KEYEVENTF_KEYUP);
    }
    if (withAlt) add(VK_LMENU, KEYEVENTF_KEYUP);
    add(VK_LWIN, KEYEVENTF_KEYUP);
    if (SendInput(count, inputs, sizeof(INPUT)) != count) {
        diagnostics::log(diagnostics::Event::DockShortcut, diagnostics::Domain::Win32, GetLastError());
    }
}

void toggleCalendar() {
    using GetVersion = LONG (WINAPI*)(OSVERSIONINFOW*);
    const auto query = reinterpret_cast<GetVersion>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    OSVERSIONINFOW version{sizeof(version)};
    if (query && query(&version) == 0 && version.dwBuildNumber >= 22000) {
        shortcut('N');
    } else {
        shortcut('D', true);
    }
}
}

struct Dock::State {
    struct App {
        HWND window{};
        std::wstring title;
        std::wstring launcher;
        ComPtr<ID2D1Bitmap> icon;
        bool triedIcon{};
        bool store{};
        bool packaged{};
    };
    enum class Action { Start, App, Pin, Back, Forward, Expand, Settings, Network, Tray, Clock };
    struct Button {
        D2D1_RECT_F box;
        Action action;
        HWND target{};
        size_t appIndex{};
        std::wstring launcher;
    };

    HWND window{};
    HWND contextWindow{};
    HWND contextTarget{};
    DWORD contextProcess{};
    std::wstring contextTitle;
    App contextApp;
    bool contextPinned{};
    int contextHover{};
    HWND previewTarget{};
    HWND previewWindow{};
    HWND peekSource{};
    HWND peekPreviousWindow{};
    DWORD peekSourceProcess{};
    bool peekWasMinimized{};
    bool peekWasTopmost{};
    HWND previewPreviousForeground{};
    HTHUMBNAIL previewThumbnail{};
    WindowPreviewCapture previewCapture;
    RECT previewImageBox{};
    bool previewCaptured{};
    RECT previewAnchor{};
    std::wstring previewName;
    RECT previewLabelBox{};
    RECT previewPlaybackBox{};
    std::wstring previewAppId;
    std::wstring previewExecutable;
    Media* media{};
    HWND nativeTaskbar{};
    HANDLE restored{};
    static inline State* listening{};
    std::array<HWINEVENTHOOK, 3> hooks{};
    HANDLE interfaceEvents{};
    HANDLE routeEvents{};
    Network network{Network::Offline};
    Appearance appearance;
    std::vector<App> apps;
    std::vector<App> pinned;
    std::vector<size_t> hiddenPins;
    std::vector<Button> buttons;
    size_t first{};
    size_t visible{};
    size_t itemCount{};
    UINT dpi = 96;
    bool pending{};
    bool expanded{};
    int hovered = -1;
    int fadingHover = -1;
    bool trackingHover{};
    ui_motion::Tween hoverIn, hoverOut;

    void setHovered(int next) {
        if (next == hovered) return;
        const auto now = ui_motion::Clock::now();
        fadingHover = hovered;
        hoverOut.reset(hoverIn.value(now));
        hoverOut.moveTo(0.0, now, std::chrono::milliseconds(80));
        hovered = next;
        hoverIn.reset(0.0);
        hoverIn.moveTo(next >= 0 ? 1.0 : 0.0, now, std::chrono::milliseconds(80));
        if (!SetTimer(window, hoverMotionTimer, 15, nullptr)) {
            hoverIn.finish();
            hoverOut.finish();
        }
        InvalidateRect(window, nullptr, FALSE);
    }
    std::optional<Button> pressed;
    RECT bounds{};
    dock_recovery::WorkArea workArea;
    UINT taskbarCreated{};
    bool managingNative{};
    HWND trayPopup{}, trayPreviousForeground{};
    DWORD trayProcess{};
    RECT trayOriginal{}, trayAnchor{};
    bool trayWasTopmost{}, trayHadFocus{};
    ULONGLONG trayDeadline{}, trayFeedbackUntil{};
    LPARAM originalTrayState{};
    HANDLE workAreaRecovery{};
    wchar_t time[64]{};
    wchar_t date[64]{};
    ComPtr<ID2D1Factory> factory;
    ComPtr<IDWriteFactory> textFactory;
    ComPtr<IDWriteTextFormat> format;
    ComPtr<IDWriteTextFormat> dateFormat;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<ID2D1RenderTarget> target;
    ComPtr<ID2D1HwndRenderTarget> solidTarget;
    ComPtr<IWICBitmap> glassBitmap;
    glass::WindowBackdrop liveGlass;
    ComPtr<ID2D1SolidColorBrush> brush;

    static bool switchable(HWND candidate) {
        if (!IsWindowVisible(candidate) || candidate == GetShellWindow()) return false;
        const auto style = GetWindowLongPtrW(candidate, GWL_EXSTYLE);
        if (style & WS_EX_TOOLWINDOW) return false;
        if (!(style & WS_EX_APPWINDOW) && GetWindow(candidate, GW_OWNER)) return false;
        DWORD cloaked{};
        return FAILED(DwmGetWindowAttribute(candidate, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) ||
            !cloaked;
    }

    static BOOL CALLBACK collect(HWND candidate, LPARAM value) {
        if (!switchable(candidate)) return TRUE;
        wchar_t title[256]{};
        if (!GetWindowTextW(candidate, title, ARRAYSIZE(title))) return TRUE;
        App app;
        app.window = candidate;
        app.title = title;
        reinterpret_cast<State*>(value)->apps.push_back(std::move(app));
        return TRUE;
    }

    static void resolveLauncher(App& app) {
        if (isStoreWindow(app.window, app.title)) {
            app.store = true;
            app.packaged = true;
            app.launcher = L"Microsoft.WindowsStore_8wekyb3d8bbwe!App";
            return;
        }
        DWORD pid{};
        GetWindowThreadProcessId(app.window, &pid);
        const HANDLE process = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
        if (!process) return;
        wchar_t name[1024]{};
        UINT32 size = ARRAYSIZE(name);
        if (GetApplicationUserModelId(process, &size, name) == ERROR_SUCCESS) {
            app.packaged = true;
            app.launcher = name;
        } else {
            wchar_t path[32768]{};
            DWORD length = ARRAYSIZE(path);
            if (QueryFullProcessImageNameW(process, 0, path, &length)) {
                const std::wstring_view full(path, length);
                const auto filename = full.substr(full.find_last_of(L"\\/") + 1);
                if (_wcsicmp(filename.data(), L"ApplicationFrameHost.exe") != 0) {
                    app.launcher.assign(full);
                }
            }
        }
        CloseHandle(process);
    }

    static bool sameProgram(const App& left, const App& right) {
        return !left.launcher.empty() && !right.launcher.empty() && left.packaged == right.packaged &&
            _wcsicmp(left.launcher.c_str(), right.launcher.c_str()) == 0;
    }

    void loadPins() {
        DWORD bytes{};
        if (RegGetValueW(HKEY_CURRENT_USER, pinStorage, pinValue, RRF_RT_REG_MULTI_SZ,
            nullptr, nullptr, &bytes) != ERROR_SUCCESS || bytes < 2 * sizeof(wchar_t)) return;
        std::vector<wchar_t> raw(bytes / sizeof(wchar_t) + 2);
        if (RegGetValueW(HKEY_CURRENT_USER, pinStorage, pinValue, RRF_RT_REG_MULTI_SZ,
            nullptr, raw.data(), &bytes) != ERROR_SUCCESS) return;
        auto field = raw.data();
        while (*field) {
            App entry;
            const std::wstring_view kind(field);
            if (kind != L"desktop" && kind != L"package" && kind != L"store") break;
            field += kind.size() + 1;
            if (!*field) break;
            entry.launcher = field;
            field += entry.launcher.size() + 1;
            if (!*field) break;
            entry.title = field;
            field += entry.title.size() + 1;
            entry.packaged = kind != L"desktop";
            entry.store = kind == L"store";
            if (std::ranges::none_of(pinned, [&](const auto& pin) { return sameProgram(pin, entry); }))
                pinned.push_back(std::move(entry));
        }
    }

    void togglePin(const App& app) {
        auto next = pinned;
        if (!std::erase_if(next, [&](const auto& pin) { return sameProgram(pin, app); })) {
            App pin = app;
            pin.window = nullptr;
            next.push_back(std::move(pin));
        }
        std::wstring data;
        const auto append = [&](std::wstring_view value) {
            data.append(value);
            data.push_back(L'\0');
        };
        for (const auto& pin : next) {
            append(pin.store ? L"store" : pin.packaged ? L"package" : L"desktop");
            append(pin.launcher);
            append(pin.title);
        }
        if (data.empty()) data.push_back(L'\0');
        HKEY key{};
        if (RegCreateKeyExW(HKEY_CURRENT_USER, pinStorage, 0, nullptr, 0,
            KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) return;
        const auto result = RegSetValueExW(key, pinValue, 0, REG_MULTI_SZ,
            reinterpret_cast<const BYTE*>(data.c_str()), static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(key);
        if (result != ERROR_SUCCESS) return;
        pinned = std::move(next);
        layout();
        InvalidateRect(window, nullptr, FALSE);
    }

    void queueRefresh() {
        if (!pending) pending = PostMessageW(window, refreshMessage, 0, 0) != FALSE;
    }

    static void CALLBACK event(HWINEVENTHOOK, DWORD code, HWND source, LONG object, LONG child,
                               DWORD, DWORD) {
        if (!listening || !source) return;
        if (code == EVENT_SYSTEM_FOREGROUND) {
            PostMessageW(listening->window, dismissMenuMessage, 0, 0);
        }
        if (code == EVENT_SYSTEM_FOREGROUND ||
            (object == OBJID_WINDOW && child == CHILDID_SELF &&
             !(GetWindowLongPtrW(source, GWL_STYLE) & WS_CHILD))) {
            listening->queueRefresh();
        }
    }

    bool initialize() {
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())) ||
            FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(wic.GetAddressOf()))) ||
            FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                reinterpret_cast<IUnknown**>(textFactory.GetAddressOf()))) ||
            FAILED(textFactory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_MEDIUM,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12, L"",
                format.GetAddressOf())) ||
            FAILED(textFactory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 9, L"",
                dateFormat.GetAddressOf()))) return false;
        dateFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        dateFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        ComPtr<IDWriteInlineObject> ellipsis;
        const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        return SUCCEEDED(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP)) &&
            SUCCEEDED(format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER)) &&
            SUCCEEDED(textFactory->CreateEllipsisTrimmingSign(format.Get(), ellipsis.GetAddressOf())) &&
            SUCCEEDED(format->SetTrimming(&trimming, ellipsis.Get()));
    }

    bool listen() {
        listening = this;
        constexpr DWORD flags = WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS;
        hooks = {
            SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, event, 0, 0, flags),
            SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_HIDE, nullptr, event, 0, 0, flags),
            SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, nullptr, event, 0, 0, flags)
        };
        return std::ranges::all_of(hooks, [](auto hook) { return hook != nullptr; });
    }

    static void WINAPI interfaceChanged(PVOID context, PMIB_IPINTERFACE_ROW, MIB_NOTIFICATION_TYPE) {
        PostMessageW(static_cast<HWND>(context), networkMessage, 0, 0);
    }

    static void WINAPI routeChanged(PVOID context, PMIB_IPFORWARD_ROW2, MIB_NOTIFICATION_TYPE) {
        PostMessageW(static_cast<HWND>(context), networkMessage, 0, 0);
    }

    void watchNetwork() {
        NotifyIpInterfaceChange(AF_UNSPEC, interfaceChanged, window, FALSE, &interfaceEvents);
        NotifyRouteChange2(AF_UNSPEC, routeChanged, window, FALSE, &routeEvents);
        network = networkStatus();
    }

    int pixels(float dips) const { return static_cast<int>(std::lround(dips * dpi / 96.0f)); }

    std::vector<unsigned char> glassShape;
    std::vector<unsigned> glassPane;
    std::unique_ptr<glass::Frame> glassFrame;
    SIZE glassFrameSize{};
    uint64_t glassPaneVersion{};
    unsigned glassPaneBase{};
    bool glassPaneHasBackdrop{};

    HRGN dockRegion(int width, int height, int samples) const {
        width *= samples;
        height *= samples;
        const int shoulder = samples * pixels(shoulderWidth);
        const int radius = samples * pixels(12);
        const HDC dc = CreateCompatibleDC(nullptr);
        if (!dc) return nullptr;
        BeginPath(dc);
        MoveToEx(dc, shoulder + radius, 0, nullptr);
        LineTo(dc, width - shoulder - radius, 0);
        const POINT right[]{
            {width - shoulder - radius / 2, 0}, {width - shoulder, radius / 2},
            {width - shoulder, radius}
        };
        PolyBezierTo(dc, right, ARRAYSIZE(right));
        LineTo(dc, width - shoulder, height - shoulder);
        const POINT rightShoulder[]{
            {width - shoulder, height - shoulder / 3}, {width - shoulder / 3, height},
            {width, height}
        };
        PolyBezierTo(dc, rightShoulder, ARRAYSIZE(rightShoulder));
        LineTo(dc, 0, height);
        const POINT leftShoulder[]{
            {shoulder / 3, height}, {shoulder, height - shoulder / 3},
            {shoulder, height - shoulder}
        };
        PolyBezierTo(dc, leftShoulder, ARRAYSIZE(leftShoulder));
        LineTo(dc, shoulder, radius);
        const POINT left[]{
            {shoulder, radius / 2}, {shoulder + radius / 2, 0}, {shoulder + radius, 0}
        };
        PolyBezierTo(dc, left, ARRAYSIZE(left));
        CloseFigure(dc);
        EndPath(dc);
        const HRGN region = PathToRegion(dc);
        DeleteDC(dc);
        return region;
    }

    void shapeWindow(int width, int height) {
        glassShape.clear();
        glassPane.clear();
        if (width <= 0 || height <= 0) return;
        if (appearance.surface == Appearance::Surface::Glass) {
            constexpr int samples = 4;
            if (const auto region = dockRegion(width, height, samples)) {
                glassShape.resize(static_cast<size_t>(width) * height, 255);
                const int straight = pixels(shoulderWidth) + pixels(12);
                for (int y = 0; y < height; ++y) {
                    for (int x = 0; x < width; ++x) {
                        if (x >= straight && x < width - straight) continue;
                        unsigned hits = 0;
                        for (int sy = 0; sy < samples; ++sy)
                            for (int sx = 0; sx < samples; ++sx)
                                hits += PtInRegion(region, x * samples + sx, y * samples + sy) != FALSE;
                        glassShape[static_cast<size_t>(y) * width + x] = static_cast<unsigned char>((hits * 255 + 8) / 16);
                    }
                }
                DeleteObject(region);
                SetWindowRgn(window, nullptr, TRUE);
                return;
            }
        }
        if (const auto region = dockRegion(width, height, 1))
            if (!SetWindowRgn(window, region, TRUE)) DeleteObject(region);
    }

    void layout() {
        MONITORINFO monitor{sizeof(MONITORINFO)};
        if (!GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &monitor)) return;
        const auto& screen = monitor.rcMonitor;
        const UINT current = GetDpiForWindow(window);
        if (current && current != dpi) {
            dpi = current;
            resetTarget();
        }
        const int available = MulDiv(screen.right - screen.left, 96, static_cast<int>(dpi));
        hiddenPins.clear();
        if (expanded) {
            for (size_t i = 0; i < pinned.size(); ++i) {
                if (std::ranges::none_of(apps, [&](const auto& app) { return sameProgram(app, pinned[i]); })) {
                    hiddenPins.push_back(i);
                }
            }
        }
        itemCount = apps.size() + hiddenPins.size();
        constexpr float trayWidth = 24;
        const int fixed = static_cast<int>(32 + 5 + 26 + 8 + 31 + 26 + trayWidth + 63 + 2 * (padding + shoulderWidth));
        const int plainSlots = std::max(1, (available - fixed) / static_cast<int>(appWidth));
        const bool overflow = itemCount > static_cast<size_t>(plainSlots);
        const int slots = overflow
            ? std::max(1, (available - fixed - 2 * static_cast<int>(arrowWidth)) / static_cast<int>(appWidth))
            : plainSlots;
        visible = std::min(itemCount, static_cast<size_t>(slots));
        first = std::min(first, itemCount - visible);
        buttons.clear();
        float x = padding + shoulderWidth;
        const auto add = [&](float width, Action action, HWND app = nullptr, size_t appIndex = 0,
                             std::wstring_view launcher = {}) {
            buttons.push_back({D2D1::RectF(x, padding, x + width, dockHeight - padding),
                               action, app, appIndex, std::wstring(launcher)});
            x += width;
        };
        add(32, Action::Start);
        x += 5;
        if (overflow) add(arrowWidth, Action::Back);
        for (size_t i = first; i < first + visible; ++i) {
            if (i < apps.size()) add(appWidth, Action::App, apps[i].window, i);
            else {
                const auto index = hiddenPins[i - apps.size()];
                add(appWidth, Action::Pin, nullptr, index, pinned[index].launcher);
            }
        }
        if (overflow) add(arrowWidth, Action::Forward);
        add(26, Action::Expand);
        x += 8;
        add(31, Action::Settings);
        add(26, Action::Network);
        add(trayWidth, Action::Tray);
        add(63, Action::Clock);
        const int width = pixels(x + padding + shoulderWidth);
        const int height = pixels(dockHeight);
        const int left = screen.left + (screen.right - screen.left - width) / 2;
        const int top = screen.bottom - height;
        const RECT next{left, top, left + width, top + height};
        if (!EqualRect(&bounds, &next)) {
            closePreview();
            bounds = next;
            SetWindowPos(window, HWND_TOPMOST, left, top, width, height, SWP_NOACTIVATE);
            shapeWindow(width, height);
        }
    }

    void refresh() {
        if (managingNative) {
            const HWND currentBar = FindWindowW(nativeTaskbarClass, nullptr);
            if (currentBar) {
                if (restored && (currentBar != nativeTaskbar ||
                    (workArea.device[0] && !dock_recovery::sameMonitor(workArea, recoveryMonitor(workArea)))))
                    restoreNativeTaskbar();
                if (!restored) {
                    if (!hideNativeTaskbar()) {
                        diagnostics::log(diagnostics::Event::DockRecovery, diagnostics::Domain::Win32, GetLastError());
                        managingNative = false;
                    }
                } else if (IsWindowVisible(currentBar)) {
                    ShowWindowAsync(currentBar, SW_HIDE);
                }
            }
        }
        auto previous = std::move(apps);
        apps.clear();
        EnumWindows(collect, reinterpret_cast<LPARAM>(this));
        // Keep existing buttons in place when z-order changes.
        auto insertHere = apps.begin();
        for (auto& old : previous) {
            if (old.icon) {
                const auto pin = std::ranges::find_if(pinned, [&](const auto& item) {
                    return sameProgram(item, old);
                });
                if (pin != pinned.end() && !pin->icon) {
                    pin->icon = old.icon;
                    pin->triedIcon = true;
                }
            }
            const auto found = std::ranges::find(insertHere, apps.end(), old.window, &App::window);
            if (found != apps.end()) {
                found->icon = std::move(old.icon);
                found->triedIcon = old.triedIcon;
                found->store = old.store;
                found->launcher = std::move(old.launcher);
                found->packaged = old.packaged;
                std::rotate(insertHere, found, found + 1);
                ++insertHere;
            }
        }
        for (auto it = apps.end(); it != insertHere;) {
            auto& app = *--it;
            resolveLauncher(app);
        }
        const HWND foreground = GetForegroundWindow();
        const auto active = std::ranges::find(apps, foreground, &App::window);
        if (active == apps.end() || !visible) {
            lastActive = foreground;
        } else if (lastActive != foreground) {
            lastActive = foreground;
            const auto index = static_cast<size_t>(active - apps.begin());
            if (index < first || index >= first + visible) first = index;
        }
        layout();
        if (previewTarget && std::ranges::none_of(apps, [&](const auto& app) { return app.window == previewTarget; }))
            closePreview();
        POINT cursor{};
        hovered = GetCursorPos(&cursor) && ScreenToClient(window, &cursor) ? hit(cursor.x, cursor.y) : -1;
        InvalidateRect(window, nullptr, FALSE);
    }

    void updateClock() {
        SYSTEMTIME now{};
        GetLocalTime(&now);
        GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &now, nullptr,
                        time, ARRAYSIZE(time));
        GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &now, nullptr,
                        date, ARRAYSIZE(date), nullptr);
        KillTimer(window, clockTimer);
        SetTimer(window, clockTimer, 60000 - now.wSecond * 1000u - now.wMilliseconds, nullptr);
        InvalidateRect(window, nullptr, FALSE);
    }

    bool hideNativeTaskbar() {
        const HWND bar = FindWindowW(nativeTaskbarClass, nullptr);
        if (!bar) return true;
        originalTrayState = trayState();
        MONITORINFOEXW monitor{};
        monitor.cbSize = sizeof(monitor);
        RECT tray{};
        workArea = {};
        if (GetMonitorInfoW(MonitorFromWindow(bar, MONITOR_DEFAULTTONULL), reinterpret_cast<MONITORINFO*>(&monitor)) &&
            (monitor.dwFlags & MONITORINFOF_PRIMARY) && GetWindowRect(bar, &tray)) {
            workArea.monitor = monitor.rcMonitor;
            workArea.original = workArea.extended = monitor.rcWork;
            wcscpy_s(workArea.device, monitor.szDevice);
            if (tray.bottom >= monitor.rcMonitor.bottom && tray.top == monitor.rcWork.bottom)
                workArea.extended.bottom = monitor.rcMonitor.bottom;
        }
        SECURITY_ATTRIBUTES inheritable{sizeof(inheritable), nullptr, TRUE};
        using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;
        Handle event(CreateEventW(&inheritable, TRUE, FALSE, nullptr), CloseHandle);
        Handle areaEvent(CreateEventW(&inheritable, TRUE, FALSE, nullptr), CloseHandle);
        Handle ready(CreateEventW(&inheritable, TRUE, FALSE, nullptr), CloseHandle);
        if (!event || !areaEvent || !ready) return false;
        HANDLE parentHandle{};
        const HANDLE self = GetCurrentProcess();
        if (!DuplicateHandle(self, self, self, &parentHandle, SYNCHRONIZE, TRUE, 0)) return false;
        Handle parent(parentHandle, CloseHandle);
        wchar_t executable[32768]{};
        const DWORD length = GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable));
        if (!length || length >= ARRAYSIZE(executable)) return false;
        std::wstring command = L"\"";
        command += executable;
        command += L"\" --recover-taskbar ";
        command += std::to_wstring(reinterpret_cast<UINT_PTR>(parent.get())) + L" ";
        command += std::to_wstring(reinterpret_cast<UINT_PTR>(event.get())) + L" ";
        command += workArea.device[0] ? workArea.device : L"-";
        for (const auto& rect : {workArea.monitor, workArea.original, workArea.extended}) {
            for (LONG edge : {rect.left, rect.top, rect.right, rect.bottom}) command += L" " + std::to_wstring(edge);
        }
        command += L" " + std::to_wstring(originalTrayState);
        command += L" " + std::to_wstring(reinterpret_cast<UINT_PTR>(areaEvent.get()));
        command += L" " + std::to_wstring(reinterpret_cast<UINT_PTR>(ready.get()));

        SIZE_T attributeBytes{};
        InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeBytes);
        if (!attributeBytes) return false;
        auto storage = std::make_unique<std::byte[]>(attributeBytes);
        auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.get());
        if (!InitializeProcThreadAttributeList(attributes, 1, 0, &attributeBytes)) return false;
        const std::unique_ptr<_PROC_THREAD_ATTRIBUTE_LIST, decltype(&DeleteProcThreadAttributeList)> attributeGuard(
            attributes, DeleteProcThreadAttributeList);
        HANDLE inherited[]{parent.get(), event.get(), areaEvent.get(), ready.get()};
        if (!UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                inherited, sizeof(inherited), nullptr, nullptr)) return false;

        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.lpAttributeList = attributes;
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(executable, command.data(), nullptr, nullptr, TRUE,
                CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
                &startup.StartupInfo, &process)) return false;
        CloseHandle(process.hThread);
        const Handle recovery(process.hProcess, CloseHandle);
        const HANDLE startupSignals[]{recovery.get(), ready.get()};
        constexpr DWORD readyTimeoutMs = 2000;
        if (WaitForMultipleObjects(ARRAYSIZE(startupSignals), startupSignals, FALSE, readyTimeoutMs) !=
                WAIT_OBJECT_0 + 1 || WaitForSingleObject(recovery.get(), 0) != WAIT_TIMEOUT) {
            SetEvent(event.get());
            SetLastError(ERROR_NOT_READY);
            return false;
        }
        nativeTaskbar = bar;
        restored = event.release();
        workAreaRecovery = areaEvent.release();
        ShowWindowAsync(bar, SW_HIDE);
        syncWorkArea();
        return true;
    }

    void syncWorkArea() {
        if (!restored) return;
        const bool armed = WaitForSingleObject(workAreaRecovery, 0) == WAIT_OBJECT_0;
        if (!appearance.maximizeBehindDock) {
            if (armed) {
                restoreWorkArea(workArea);
                restoreAutoHide(true, originalTrayState);
                ShowWindowAsync(nativeTaskbar, SW_HIDE);
                ResetEvent(workAreaRecovery);
            }
        } else if (!armed && !EqualRect(&workArea.original, &workArea.extended)) {
            const auto monitor = recoveryMonitor(workArea);
            if (dock_recovery::sameMonitor(workArea, monitor) && EqualRect(&monitor.rcWork, &workArea.original) &&
                nativeTaskbar == FindWindowW(nativeTaskbarClass, nullptr) && trayState() == originalTrayState &&
                SetEvent(workAreaRecovery)) {
                setTrayState(nativeTaskbar, originalTrayState | ABS_AUTOHIDE);
                if (!(trayState() & ABS_AUTOHIDE) ||
                    !SystemParametersInfoW(SPI_SETWORKAREA, 0, &workArea.extended, SPIF_SENDCHANGE)) {
                    restoreAutoHide(true, originalTrayState);
                    ResetEvent(workAreaRecovery);
                }
                ShowWindowAsync(nativeTaskbar, SW_HIDE);
            }
        }
    }

    void restoreNativeTaskbar() {
        closeTrayFlyout();
        const bool armed = workAreaRecovery && WaitForSingleObject(workAreaRecovery, 0) == WAIT_OBJECT_0;
        if (armed) {
            restoreWorkArea(workArea);
            restoreAutoHide(true, originalTrayState);
        }
        if (const auto event = std::exchange(workAreaRecovery, nullptr)) CloseHandle(event);
        nativeTaskbar = nullptr;
        showNativeTaskbar(restored != nullptr);
        if (const auto event = std::exchange(restored, nullptr)) {
            SetEvent(event);
            CloseHandle(event);
        }
    }

    bool createTarget() {
        if (target) return true;
        RECT client{};
        GetClientRect(window, &client);
        if (client.right <= 0 || client.bottom <= 0) return false;
        if (appearance.surface == Appearance::Surface::Glass) {
            if (FAILED(wic->CreateBitmap(client.right, client.bottom, GUID_WICPixelFormat32bppPBGRA,
                WICBitmapCacheOnLoad, glassBitmap.ReleaseAndGetAddressOf()))) return false;
            const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            if (FAILED(factory->CreateWicBitmapRenderTarget(glassBitmap.Get(), properties,
                target.GetAddressOf()))) return false;
        } else {
            if (FAILED(factory->CreateHwndRenderTarget(D2D1::RenderTargetProperties(),
                D2D1::HwndRenderTargetProperties(window, D2D1::SizeU(client.right, client.bottom)),
                solidTarget.ReleaseAndGetAddressOf()))) return false;
            target = solidTarget;
        }
        if (SUCCEEDED(target->CreateSolidColorBrush(D2D1::ColorF(palette::foreground),
                                                   brush.GetAddressOf()))) return true;
        target.Reset();
        return false;
    }

    ID2D1Bitmap* appIcon(App& app) {
        if (app.triedIcon) return app.icon.Get();
        app.triedIcon = true;
        const int desired = pixels(iconSize);
        if (app.store || (!app.window && !app.launcher.empty())) {
            ComPtr<IWICBitmap> source;
            if (Launcher::icon(app.launcher, desired, wic.Get(), source.GetAddressOf())) {
                loadBitmap(app, source.Get(), desired);
            }
            return app.icon.Get();
        }
        HICON icon{};
        int bestWidth{};
        const auto consider = [&](HICON candidate) {
            if (candidate == icon || bestWidth == desired) return;
            const int width = iconWidth(candidate);
            if (width > 0 && (!icon || (bestWidth < desired && width > bestWidth) ||
                              (width >= desired && width < bestWidth))) {
                icon = candidate;
                bestWidth = width;
            }
        };
        for (const auto kind : {ICON_SMALL2, ICON_BIG}) {
            DWORD_PTR result{};
            SendMessageTimeoutW(app.window, WM_GETICON, kind, dpi, SMTO_ABORTIFHUNG, 35, &result);
            consider(reinterpret_cast<HICON>(result));
            if (bestWidth == desired) break;
        }
        consider(reinterpret_cast<HICON>(GetClassLongPtrW(app.window, GCLP_HICONSM)));
        consider(reinterpret_cast<HICON>(GetClassLongPtrW(app.window, GCLP_HICON)));
        if (!icon) return nullptr;
        ComPtr<IWICBitmap> source;
        if (SUCCEEDED(wic->CreateBitmapFromHICON(icon, source.GetAddressOf()))) {
            loadBitmap(app, source.Get(), desired);
        }
        return app.icon.Get();
    }

    void loadBitmap(App& app, IWICBitmap* source, int desired) {
        UINT width{}, height{};
        if (FAILED(source->GetSize(&width, &height))) return;
        ComPtr<IWICFormatConverter> converter;
        ComPtr<IWICBitmapScaler> scaler;
        if (SUCCEEDED(wic->CreateFormatConverter(converter.GetAddressOf())) &&
            SUCCEEDED(converter->Initialize(source, GUID_WICPixelFormat32bppPBGRA,
                WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) &&
            SUCCEEDED(wic->CreateBitmapScaler(scaler.GetAddressOf())) &&
            SUCCEEDED(scaler->Initialize(converter.Get(), desired, desired,
                std::max(width, height) > static_cast<UINT>(desired)
                    ? WICBitmapInterpolationModeFant : WICBitmapInterpolationModeCubic))) {
            const auto properties = D2D1::BitmapProperties(
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                static_cast<float>(dpi), static_cast<float>(dpi));
            target->CreateBitmapFromWicBitmap(scaler.Get(), &properties, app.icon.GetAddressOf());
        }
    }

    void resetTarget() {
        for (auto* group : {&apps, &pinned}) {
            for (auto& app : *group) {
                app.icon.Reset();
                app.triedIcon = false;
            }
        }
        brush.Reset();
        target.Reset();
        solidTarget.Reset();
        glassBitmap.Reset();
        glassFrame.reset();
        glassPane.clear();
    }

    void drawText(std::wstring_view text, IDWriteTextFormat* style, D2D1_RECT_F box) {
        target->DrawText(text.data(), static_cast<UINT32>(text.size()), style, ui_pixels::Grid(target.Get()).origin(box), brush.Get(),
                         D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    void windowsMark(float x, float y, float tile) {
        const float scale = static_cast<float>(dpi) / 96.0f;
        const float size = std::round(tile * scale);
        const float gap = std::max(1.0f, std::round(scale));
        const float left = std::round(x * scale - size - gap / 2);
        const float top = std::round(y * scale - size - gap / 2);
        for (const float dy : {0.0f, size + gap}) {
            for (const float dx : {0.0f, size + gap}) {
                target->FillRectangle(D2D1::RectF((left + dx) / scale, (top + dy) / scale,
                    (left + dx + size) / scale, (top + dy + size) / scale), brush.Get());
            }
        }
    }

    void storeGlyph(float x, float y) {
        target->DrawRoundedRectangle(D2D1::RoundedRect(
            D2D1::RectF(x - 7, y - 4, x + 7, y + 8), 1, 1), brush.Get(), 1.2f);
        target->DrawRoundedRectangle(D2D1::RoundedRect(
            D2D1::RectF(x - 3, y - 8, x + 3, y - 4), 2, 2), brush.Get(), 1.2f);
        windowsMark(x, y + 2, 2);
    }

    void glyph(Action action, float x, float y) {
        if (action == Action::Start) {
            windowsMark(x, y, 7.5f);
        } else if (action == Action::Settings) {
            const float scale = static_cast<float>(dpi) / 96.0f;
            const float centerX = std::round(x * scale);
            const float centerY = std::round(y * scale);
            const float halfWidth = std::round(8 * scale);
            const float spacing = std::round(5 * scale);
            const float trackHeight = std::round(2 * scale);
            const float knobWidth = std::round(3 * scale);
            const float knobHeight = std::round(4 * scale);
            const float gap = std::round(scale);
            const auto fill = [&](float left, float top, float right, float bottom) {
                target->FillRectangle(D2D1::RectF(left / scale, top / scale,
                                                  right / scale, bottom / scale), brush.Get());
            };
            for (int i = 0; i < 3; ++i) {
                const float line = centerY + (static_cast<float>(i) - 1) * spacing;
                const float trackTop = line - std::floor(trackHeight / 2);
                const float knobTop = line - std::floor(knobHeight / 2);
                const float knobLeft = centerX + (i == 1 ? 1 : -1) * std::round(3 * scale)
                    - std::floor(knobWidth / 2);
                fill(centerX - halfWidth, trackTop, knobLeft - gap, trackTop + trackHeight);
                fill(knobLeft, knobTop, knobLeft + knobWidth, knobTop + knobHeight);
                fill(knobLeft + knobWidth + gap, trackTop, centerX + halfWidth, trackTop + trackHeight);
            }
        } else if (action == Action::Tray) {
            const float direction = trayPopup ? 1.0f : -1.0f;
            ui_pixels::line(target.Get(), {x - 4, y - 2 * direction}, {x, y + 2 * direction}, brush.Get(), 1.3f);
            ui_pixels::line(target.Get(), {x, y + 2 * direction}, {x + 4, y - 2 * direction}, brush.Get(), 1.3f);
        } else {
            const float direction = action == Action::Back || (action == Action::Expand && expanded)
                ? -1.0f : 1.0f;
            ui_pixels::line(target.Get(), {x - 2 * direction, y - 3}, {x + direction, y}, brush.Get(), 1.3f);
            ui_pixels::line(target.Get(), {x + direction, y}, {x - 2 * direction, y + 3}, brush.Get(), 1.3f);
        }
    }

    void networkGlyph(float x, float y) {
        brush->SetColor(D2D1::ColorF(network == Network::Offline ? palette::secondary : palette::foreground));
        if (network == Network::Ethernet) {
            target->DrawRoundedRectangle(D2D1::RoundedRect(
                {x - 7, y - 5, x + 7, y + 5}, 1.5f, 1.5f), brush.Get(), 1.25f);
            ui_pixels::line(target.Get(), {x - 3, y + 5}, {x - 3, y + 2}, brush.Get(), 1.25f);
            ui_pixels::line(target.Get(), {x - 3, y + 2}, {x + 3, y + 2}, brush.Get(), 1.25f);
            ui_pixels::line(target.Get(), {x + 3, y + 2}, {x + 3, y + 5}, brush.Get(), 1.25f);
            for (float pin : {-3.0f, 0.0f, 3.0f}) {
                ui_pixels::line(target.Get(), {x + pin, y - 4}, {x + pin, y - 1}, brush.Get(), 1.0f);
            }
        } else if (network == Network::Wifi) {
            for (int band = 0; band < 3; ++band) {
                const float span = 7.0f - 2.1f * static_cast<float>(band);
                const float top = y - 6.0f + 3.0f * static_cast<float>(band);
                for (int segment = 0; segment < 6; ++segment) {
                    const auto point = [&](int at) {
                        const float t = static_cast<float>(at - 3) / 3;
                        return D2D1::Point2F(x + t * span, top + 0.38f * span * t * t);
                    };
                    ui_pixels::line(target.Get(), point(segment), point(segment + 1), brush.Get(), 1.25f);
                }
            }
            target->FillEllipse(D2D1::Ellipse({x, y + 4.5f}, 1.2f, 1.2f), brush.Get());
        } else {
            target->DrawEllipse(D2D1::Ellipse({x, y}, 6.5f, 6.5f), brush.Get(), 1.25f);
            ui_pixels::line(target.Get(), {x - 4.5f, y + 4.5f}, {x + 4.5f, y - 4.5f}, brush.Get(), 1.25f);
        }
    }

    void presentGlass() {
        RECT client{};
        GetClientRect(window, &client);
        const int width = client.right, height = client.bottom;
        if (width <= 0 || height <= 0) return;
        if (!glassFrame || glassFrameSize.cx != width || glassFrameSize.cy != height) {
            glassFrame = std::make_unique<glass::Frame>(width, height);
            glassFrameSize = {width, height};
            glassPane.clear();
        }
        auto& frame = *glassFrame;
        const WICRect area{0, 0, width, height};
        if (!frame.pixels || FAILED(glassBitmap->CopyPixels(&area, width * 4, width * height * 4,
            reinterpret_cast<BYTE*>(frame.pixels)))) return;
        const bool hasBackdrop = liveGlass.ready(window);
        const auto version = liveGlass.version();
        const auto base = appearance.backgroundColor();
        const auto count = static_cast<size_t>(width) * height;
        if (glassPane.size() != count || glassPaneVersion != version || glassPaneBase != base ||
            glassPaneHasBackdrop != hasBackdrop) {
            buildGlassPane(width, height, hasBackdrop);
            glassPaneVersion = version;
            glassPaneBase = base;
            glassPaneHasBackdrop = hasBackdrop;
        }
        const bool masked = glassShape.size() == count;
        for (size_t i = 0; i < count; ++i) {
            const unsigned outer = masked ? glassShape[i] : 255;
            frame.pixels[i] = outer ? glass::coverage(glass::over(frame.pixels[i], glassPane[i]), outer)
                                    : glassPane[i];
        }
        frame.present(window);
    }

    void buildGlassPane(int width, int height, bool hasBackdrop) {
        glassPane.resize(static_cast<size_t>(width) * height);
        if (hasBackdrop) liveGlass.prepare(width, height);
        const bool hasShape = glassShape.size() == static_cast<size_t>(width) * height;
        const auto coverageAt = [&](int x, int y) -> unsigned {
            if (x < 0 || x >= width || y < 0 || y >= height) return 0;
            return hasShape ? glassShape[static_cast<size_t>(y) * width + x] : 255;
        };
        const int edge = std::max(1, pixels(hasBackdrop ? glass::liquid.rimWidth : 1.0f));
        const int shadowRadius = pixels(glass::liquid.shadowRadius);
        glass::Stop stops[5];
        glass::surfaceStops(appearance.backgroundColor(), stops, hasBackdrop);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                auto& color = glassPane[static_cast<size_t>(y) * width + x];
                const auto outer = coverageAt(x, y);
                if (!outer) {
                    color = 0;
                    if (hasBackdrop) for (int step = 1; step < shadowRadius; ++step) {
                        if (coverageAt(x - step, y) || coverageAt(x + step, y) ||
                            coverageAt(x, y - step) || coverageAt(x, y + step)) {
                            color = glass::shadow(1.0f - static_cast<float>(step) / shadowRadius);
                            break;
                        }
                    }
                    continue;
                }
                auto pane = glass::pixel(stops, static_cast<float>(x), static_cast<float>(y),
                    width * (hasBackdrop ? glass::liquid.surfaceAngle : glass::fallbackSurfaceAngle),
                    static_cast<float>(height));
                if (hasBackdrop) pane = glass::over(pane, liveGlass.sample(x, y, width, height));
                const auto inner = std::min({outer, coverageAt(x - edge, y), coverageAt(x + edge, y),
                                              coverageAt(x, y - edge), coverageAt(x, y + edge)});
                if (inner < outer) {
                    const auto rim = glass::pixel(glass::edgeStops(hasBackdrop), static_cast<float>(x),
                        static_cast<float>(y), width * (hasBackdrop ? glass::liquid.rimAngle : glass::fallbackRimAngle),
                        static_cast<float>(height));
                    pane = glass::over(glass::coverage(rim, (outer - inner) * 255 / outer), pane);
                }
                color = pane;
            }
        }
    }

    void paint() {
        PAINTSTRUCT paint{};
        BeginPaint(window, &paint);
        if (createTarget()) {
            target->SetDpi(static_cast<float>(dpi), static_cast<float>(dpi));
            target->BeginDraw();
            const auto base = appearance.backgroundColor();
            const auto accent = appearance.accentColor();
            const bool glassMode = appearance.surface == Appearance::Surface::Glass;
            target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            target->SetTextAntialiasMode(glassMode ? D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE :
                                                   D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
            target->Clear(D2D1::ColorF(base, glassMode ? 0.0f : 1.0f));
            format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            const auto now = ui_motion::Clock::now();
            const float hoveredOpacity = static_cast<float>(hoverIn.value(now));
            const float fadingOpacity = static_cast<float>(hoverOut.value(now));
            for (size_t i = 0; i < buttons.size(); ++i) {
                const auto& button = buttons[i];
                const bool active = button.target && isForeground(button.target);
                const bool enabled =
                    (button.action != Action::Tray || restored) &&
                    (button.action != Action::Back || first > 0) &&
                    (button.action != Action::Forward || first + visible < itemCount);
                auto box = button.box;
                box.left += 2;
                box.right -= 2;
                const float hover = hovered == static_cast<int>(i) ? hoveredOpacity :
                    fadingHover == static_cast<int>(i) ? fadingOpacity : 0.0f;
                if (enabled && (active || hover > 0 || button.action == Action::Expand || button.action == Action::Pin)) {
                    brush->SetColor(D2D1::ColorF(mixColor(base, accent,
                        active ? 16 : button.action == Action::Expand || button.action == Action::Pin
                        ? static_cast<unsigned>(std::lround(7 + 5 * hover)) : 12),
                        active || button.action == Action::Expand || button.action == Action::Pin ? 1.0f : hover));
                    target->FillRoundedRectangle(D2D1::RoundedRect(box, 8, 8), brush.Get());
                }
                const float x = (box.left + box.right) / 2;
                const float y = dockHeight / 2;
                brush->SetColor(D2D1::ColorF(enabled
                    ? palette::foreground : palette::muted));
                if (button.action == Action::App || button.action == Action::Pin) {
                    const bool pinnedShortcut = button.action == Action::Pin;
                    auto& app = pinnedShortcut ? pinned[button.appIndex] : apps[button.appIndex];
                    if (auto* icon = appIcon(app)) {
                        const float scale = static_cast<float>(dpi) / 96;
                        const float size = static_cast<float>(pixels(iconSize));
                        const float left = std::round(x * scale - size / 2);
                        const float top = std::round(y * scale - size / 2);
                        target->DrawBitmap(icon, D2D1::RectF(left / scale, top / scale,
                            (left + size) / scale, (top + size) / scale), 1.0f,
                            D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                    } else if (app.store) {
                        storeGlyph(x, y);
                    } else {
                        drawText(std::wstring_view(app.title).substr(0, 1), format.Get(), box);
                    }
                } else if (button.action == Action::Network) {
                    networkGlyph(x, y);
                } else if (button.action == Action::Clock) {
                    const bool feedback = trayFeedbackUntil != 0;
                    drawText(feedback ? L"Tray" : time, format.Get(), D2D1::RectF(box.left, y - 15, box.right, y + 1));
                    brush->SetColor(D2D1::ColorF(glassMode ? 0xDDDDDD : palette::secondary));
                    drawText(feedback ? L"nicht verf\u00FCgbar" : date, dateFormat.Get(), D2D1::RectF(box.left, y + 1, box.right, y + 14));
                } else {
                    glyph(button.action, x, y);
                }
                if (active) {
                    brush->SetColor(D2D1::ColorF(accent));
                    target->FillRoundedRectangle(D2D1::RoundedRect(
                        D2D1::RectF(x - 4, box.bottom + 1, x + 4, box.bottom + 3), 1, 1), brush.Get());
                }
            }
            if (FAILED(target->EndDraw())) resetTarget();
            else if (glassMode) presentGlass();
        }
        EndPaint(window, &paint);
    }

    int hit(int x, int y) const {
        const float logicalX = static_cast<float>(x) * 96.0f / static_cast<float>(dpi);
        const float logicalY = static_cast<float>(y) * 96.0f / static_cast<float>(dpi);
        for (size_t i = 0; i < buttons.size(); ++i) {
            const auto& box = buttons[i].box;
            if (logicalX >= box.left && logicalX < box.right && logicalY >= box.top && logicalY < box.bottom) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    void page(bool forward) {
        if (forward && first + visible < itemCount) ++first;
        if (!forward && first) --first;
        layout();
        InvalidateRect(window, nullptr, FALSE);
    }

    void appMenu(LPARAM position) {
        closePreview();
        dismissMenu();
        POINT point{GET_X_LPARAM(position), GET_Y_LPARAM(position)};
        const int index = hit(point.x, point.y);
        if (index < 0) return;
        const auto button = buttons[static_cast<size_t>(index)];
        if (button.action != Action::App && button.action != Action::Pin) return;
        if (button.action == Action::App && !IsWindow(button.target)) return;

        contextProcess = 0;
        if (button.target && !GetWindowThreadProcessId(button.target, &contextProcess)) return;
        if (!ClientToScreen(window, &point)) return;
        contextTarget = button.target;
        contextApp = button.action == Action::Pin ? pinned[button.appIndex] : apps[button.appIndex];
        contextApp.icon.Reset();
        contextApp.triedIcon = false;
        contextTitle = contextApp.title;
        contextPinned = std::ranges::any_of(pinned, [&](const auto& pin) { return sameProgram(pin, contextApp); });
        MONITORINFO monitor{sizeof(monitor)};
        if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &monitor)) return;
        const int width = pixels(205);
        const bool twoActions = contextTarget && !contextApp.launcher.empty();
        const int height = pixels(twoActions ? 94.0f : 65.0f);
        const int left = std::clamp<int>(point.x - width / 2, monitor.rcMonitor.left,
            std::max<int>(monitor.rcMonitor.left, monitor.rcMonitor.right - width));
        contextWindow = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
            L"IslandOverlay.DockMenu", contextTitle.c_str(), WS_POPUP,
            left, bounds.top - height - pixels(2), width, height, window, nullptr,
            reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window, GWLP_HINSTANCE)), this);
        if (!contextWindow) return;
        if (auto region = CreateRoundRectRgn(0, 0, width, height, pixels(14), pixels(14))) {
            if (!SetWindowRgn(contextWindow, region, FALSE)) DeleteObject(region);
        }
        ShowWindow(contextWindow, SW_SHOWNOACTIVATE);
        SetTimer(window, menuTimer, 15000, nullptr);
    }

    static void closeThumbnail(HWND& popup, HTHUMBNAIL& thumbnail) {
        if (const auto registered = std::exchange(thumbnail, nullptr)) DwmUnregisterThumbnail(registered);
        if (const auto opened = std::exchange(popup, nullptr)) DestroyWindow(opened);
    }

    void showPeek() {
        if (peekSource || !IsWindow(previewTarget)) return;
        DWORD process{};
        GetWindowThreadProcessId(previewTarget, &process);
        if (!process) return;
        peekSource = previewTarget;
        peekSourceProcess = process;
        peekPreviousWindow = GetWindow(peekSource, GW_HWNDPREV);
        peekWasMinimized = IsIconic(peekSource) != FALSE;
        peekWasTopmost = (GetWindowLongPtrW(peekSource, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        previewPreviousForeground = GetForegroundWindow();
        if (peekWasMinimized) ShowWindowAsync(peekSource, SW_SHOWNOACTIVATE);
        SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, peekPositionFlags);
        SetWindowPos(previewWindow, HWND_TOPMOST, 0, 0, 0, 0, peekPositionFlags);
        // Keep the real window above other always-on-top apps, but below the dock and thumbnail.
        SetWindowPos(peekSource, HWND_TOPMOST, 0, 0, 0, 0, peekPositionFlags | SWP_ASYNCWINDOWPOS);
        SetWindowPos(peekSource, window, 0, 0, 0, 0, peekPositionFlags | SWP_ASYNCWINDOWPOS);
    }

    void closePeek(bool keepOpen = false) {
        if (const auto source = std::exchange(peekSource, nullptr)) {
            DWORD process{};
            GetWindowThreadProcessId(source, &process);
            if (!process || process != peekSourceProcess) return;
            if (!peekWasTopmost) {
                SetWindowPos(source, HWND_NOTOPMOST, 0, 0, 0, 0, peekPositionFlags | SWP_ASYNCWINDOWPOS);
            }
            if (keepOpen || (isForeground(source) && GetForegroundWindow() != previewPreviousForeground)) return;
            if (peekWasMinimized) ShowWindowAsync(source, SW_SHOWMINNOACTIVE);
            HWND insertAfter = peekWasTopmost ? HWND_TOP : HWND_NOTOPMOST;
            if (IsWindow(peekPreviousWindow) &&
                ((GetWindowLongPtrW(peekPreviousWindow, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0) == peekWasTopmost)
                insertAfter = peekPreviousWindow;
            SetWindowPos(source, insertAfter, 0, 0, 0, 0, peekPositionFlags | SWP_ASYNCWINDOWPOS);
        }
    }

    void closePreview() {
        KillTimer(window, previewTimer);
        KillTimer(window, previewLeaveTimer);
        KillTimer(window, previewCaptureTimer);
        previewCapture.stop();
        previewCaptured = false;
        closePeek();
        closeThumbnail(previewWindow, previewThumbnail);
        previewTarget = nullptr;
        previewName.clear();
        previewAppId.clear();
        previewExecutable.clear();
        previewPlaybackBox = {};
    }

    void findPreviewPlayback(const App& app) {
        if (app.packaged) {
            previewAppId = app.launcher;
            return;
        }
        previewExecutable = app.launcher;
        ComPtr<IPropertyStore> store;
        if (FAILED(SHGetPropertyStoreForWindow(app.window, IID_PPV_ARGS(store.GetAddressOf())))) return;
        PROPVARIANT id{};
        if (SUCCEEDED(store->GetValue(PKEY_AppUserModel_ID, &id)) && id.vt == VT_LPWSTR && id.pwszVal)
            previewAppId = id.pwszVal;
        PropVariantClear(&id);
    }

    static std::wstring previewLabel(const App& app) {
        if (app.launcher.empty()) return app.title;
        const auto path = app.packaged ? L"shell:AppsFolder\\" + app.launcher : app.launcher;
        ComPtr<IShellItem2> item;
        if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(item.GetAddressOf()))))
            return app.title;
        PWSTR text{};
        const auto result = app.packaged ? item->GetDisplayName(SIGDN_NORMALDISPLAY, &text) :
            item->GetString(PKEY_FileDescription, &text);
        std::wstring label = SUCCEEDED(result) && text && *text ? text : app.title;
        CoTaskMemFree(text);
        return label;
    }

    HFONT previewFont() const {
        return CreateFontW(-pixels(11), 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH, L"Segoe UI");
    }

    int previewLabelWidth(int limit, bool playback) const {
        const auto dc = CreateCompatibleDC(nullptr);
        if (!dc) return std::min(limit, pixels(96));
        const auto font = previewFont();
        const auto old = font ? SelectObject(dc, font) : nullptr;
        SIZE text{};
        GetTextExtentPoint32W(dc, previewName.c_str(), static_cast<int>(previewName.size()), &text);
        if (old) SelectObject(dc, old);
        if (font) DeleteObject(font);
        DeleteDC(dc);
        return std::min<int>(limit, text.cx + pixels(playback ? 51.0f : 20.0f));
    }

    bool showThumbnail(RECT monitor, int center, std::wstring_view title) {
        auto& popup = previewWindow;
        auto& thumbnail = previewThumbnail;
        constexpr DWORD style = WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE;
        const std::wstring caption(title);
        popup = CreateWindowExW(style, previewClass, caption.c_str(), WS_POPUP, 0, 0, 1, 1,
            window, nullptr, reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window, GWLP_HINSTANCE)), this);
        SIZE source{};
        if (!popup || FAILED(DwmRegisterThumbnail(popup, previewTarget, &thumbnail)) ||
            FAILED(DwmQueryThumbnailSourceSize(thumbnail, &source)) || source.cx <= 0 || source.cy <= 0) {
            closeThumbnail(popup, thumbnail);
            return false;
        }
        const int margin = std::max(1, pixels(2));
        const int cardTop = pixels(25);
        const int imageTop = cardTop + margin;
        const int footer = bounds.top - pixels(4);
        const int maxWidth = std::max(1, std::min<int>(pixels(255), monitor.right - monitor.left - 2 * margin));
        const int maxHeight = pixels(151);
        const double scale = std::min(static_cast<double>(maxWidth) / source.cx,
            static_cast<double>(maxHeight) / source.cy);
        const int imageWidth = std::max(1, static_cast<int>(source.cx * scale));
        const int imageHeight = std::max(1, static_cast<int>(source.cy * scale));
        const int cardWidth = imageWidth + 2 * margin;
        const bool playback = media && media->canToggleForApp(previewAppId, previewExecutable);
        const int labelWidth = previewLabelWidth(std::min<int>(pixels(220), monitor.right - monitor.left),
            playback);
        const int width = std::max(cardWidth, labelWidth);
        const int cardLeft = (width - cardWidth) / 2;
        const int height = imageHeight + imageTop + margin;
        const int left = std::clamp<int>(center - width / 2, monitor.left, monitor.right - width);
        const int top = std::max<int>(monitor.top, footer - height);
        const DWM_THUMBNAIL_PROPERTIES properties{DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE,
            {cardLeft + margin, imageTop, cardLeft + margin + imageWidth, imageTop + imageHeight}, {}, 255, TRUE, FALSE};
        previewImageBox = properties.rcDestination;
        const int corner = pixels(14);
        if (auto region = CreateRoundRectRgn(cardLeft, cardTop, cardLeft + cardWidth, height, corner, corner)) {
            const int labelLeft = (width - labelWidth) / 2;
            const int labelHeight = pixels(19);
            previewLabelBox = {labelLeft, 0, labelLeft + labelWidth, labelHeight};
            if (playback) previewPlaybackBox = {previewLabelBox.right - pixels(32), 0,
                previewLabelBox.right, labelHeight};
            if (const auto label = CreateRoundRectRgn(labelLeft, 0, labelLeft + labelWidth,
                labelHeight, labelHeight, labelHeight)) {
                CombineRgn(region, region, label, RGN_OR);
                DeleteObject(label);
            }
            if (!SetWindowRgn(popup, region, FALSE)) DeleteObject(region);
        }
        if (FAILED(DwmUpdateThumbnailProperties(thumbnail, &properties)) ||
            !SetWindowPos(popup, HWND_TOPMOST, left, top, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW)) {
            closeThumbnail(popup, thumbnail);
            return false;
        }
        if (playback && previewCapture.start(previewTarget, {imageWidth, imageHeight})) {
            if (!SetTimer(window, previewCaptureTimer, 66, nullptr)) previewCapture.stop();
        }
        return true;
    }

    void previewCaptureTick() {
        if (!previewWindow) return;
        const bool updated = previewCapture.update();
        if (!previewCapture.active()) {
            KillTimer(window, previewCaptureTimer);
            if (previewCaptured) {
                DWM_THUMBNAIL_PROPERTIES properties{};
                properties.dwFlags = DWM_TNP_VISIBLE;
                properties.fVisible = TRUE;
                DwmUpdateThumbnailProperties(previewThumbnail, &properties);
                previewCaptured = false;
                InvalidateRect(previewWindow, &previewImageBox, FALSE);
            }
            return;
        }
        if (!updated) return;
        if (!previewCaptured) {
            DWM_THUMBNAIL_PROPERTIES properties{};
            properties.dwFlags = DWM_TNP_VISIBLE;
            properties.fVisible = FALSE;
            if (FAILED(DwmUpdateThumbnailProperties(previewThumbnail, &properties))) return;
            previewCaptured = true;
        }
        InvalidateRect(previewWindow, &previewImageBox, FALSE);
    }

    void previewTick() {
        KillTimer(window, previewTimer);
        if (contextWindow || pressed || !IsWindow(previewTarget)) { closePreview(); return; }
        POINT point{};
        if (!GetCursorPos(&point) || !ScreenToClient(window, &point)) { closePreview(); return; }
        const int index = hit(point.x, point.y);
        if (index < 0 || buttons[static_cast<size_t>(index)].target != previewTarget) {
            closePreview();
            return;
        }
        const auto& button = buttons[static_cast<size_t>(index)];
        const auto& app = apps[button.appIndex];
        previewName = previewLabel(app);
        findPreviewPlayback(app);
        previewAnchor = {bounds.left + pixels(button.box.left), bounds.top,
            bounds.left + pixels(button.box.right), bounds.top + pixels(button.box.bottom)};
        MONITORINFO monitor{sizeof(monitor)};
        if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONULL), &monitor) ||
            !showThumbnail(monitor.rcMonitor, bounds.left + pixels((button.box.left + button.box.right) / 2),
                app.title)) closePreview();
        else SetTimer(window, previewLeaveTimer, 125, nullptr);
    }

    void previewLeaveTick() {
        POINT point{};
        RECT popup{};
        if (previewWindow && GetCursorPos(&point) && GetWindowRect(previewWindow, &popup)) {
            if (PtInRect(&popup, point)) return;
            closePeek();
            if (PtInRect(&previewAnchor, point)) return;
            // Bridge the path between the icon and its preview, even over the dock's top padding.
            const RECT passage{std::min(previewAnchor.left, popup.left), popup.bottom,
                std::max(previewAnchor.right, popup.right), previewAnchor.top + pixels(6)};
            if (PtInRect(&passage, point)) {
                return;
            }
        }
        closePreview();
    }

    static LRESULT CALLBACK previewDispatch(HWND popup, UINT message, WPARAM wp, LPARAM lp) {
        if (message == WM_NCCREATE) {
            const auto* create = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(popup, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        const auto self = reinterpret_cast<State*>(GetWindowLongPtrW(popup, GWLP_USERDATA));
        if (!self) return DefWindowProcW(popup, message, wp, lp);
        switch (message) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_MOUSEMOVE: {
            if (popup != self->previewWindow) break;
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, popup, 0};
            TrackMouseEvent(&tracking);
            self->showPeek();
            return 0;
        }
        case WM_MOUSELEAVE:
            if (popup == self->previewWindow) {
                self->closePeek();
            }
            return 0;
        case WM_LBUTTONUP:
            if (popup == self->previewWindow) {
                const POINT click{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                if (PtInRect(&self->previewPlaybackBox, click)) {
                    self->media->toggleForApp(self->previewAppId, self->previewExecutable);
                    return 0;
                }
                const HWND target = self->previewTarget;
                self->closePeek(true);
                self->closePreview();
                if (IsWindow(target)) {
                    if (IsIconic(target)) ShowWindowAsync(target, SW_RESTORE);
                    SetForegroundWindow(target);
                }
            }
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT paint{};
            const auto dc = BeginPaint(popup, &paint);
            RECT box{};
            GetClientRect(popup, &box);
            const auto color = mixColor(self->appearance.backgroundColor(), self->appearance.accentColor(), 21);
            const auto edge = CreateSolidBrush(RGB((color >> 16) & 255, (color >> 8) & 255, color & 255));
            FillRect(dc, &box, edge);
            DeleteObject(edge);
            if (popup == self->previewWindow) {
                if (self->previewCaptured) self->previewCapture.paint(dc, self->previewImageBox);
                auto heading = self->previewLabelBox;
                const auto label = CreateSolidBrush(RGB(28, 28, 28));
                FillRect(dc, &heading, label);
                DeleteObject(label);
                InflateRect(&heading, -self->pixels(8), 0);
                if (!IsRectEmpty(&self->previewPlaybackBox)) heading.right = self->previewPlaybackBox.left;
                const auto font = self->previewFont();
                const auto old = font ? SelectObject(dc, font) : nullptr;
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, RGB(245, 245, 245));
                DrawTextW(dc, self->previewName.c_str(), -1, &heading,
                    DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
                if (!IsRectEmpty(&self->previewPlaybackBox)) {
                    auto playbackBox = self->previewPlaybackBox;
                    playbackBox.right -= self->pixels(3);
                    DrawTextW(dc, L"\u25B6\u2161", -1, &playbackBox,
                        DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
                }
                if (old) SelectObject(dc, old);
                if (font) DeleteObject(font);
            }
            EndPaint(popup, &paint);
            return 0;
        }
        }
        return DefWindowProcW(popup, message, wp, lp);
    }

    void dismissMenu() {
        KillTimer(window, menuTimer);
        if (const auto menu = std::exchange(contextWindow, nullptr)) DestroyWindow(menu);
        contextHover = 0;
    }

    int menuRow(RECT box, POINT point) const {
        box.left += pixels(6);
        box.right -= pixels(6);
        const auto inside = [&](float y) {
            box.top = pixels(y);
            box.bottom = pixels(y + 28);
            return PtInRect(&box, point) != FALSE;
        };
        if (contextTarget && inside(30)) return 1;
        if (!contextApp.launcher.empty() && inside(contextTarget ? 60.0f : 30.0f)) return 2;
        return 0;
    }

    static LRESULT CALLBACK menuDispatch(HWND menu, UINT message, WPARAM wp, LPARAM lp) {
        if (message == WM_NCCREATE) {
            const auto* creation = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(menu, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(creation->lpCreateParams));
        }
        auto* self = reinterpret_cast<State*>(GetWindowLongPtrW(menu, GWLP_USERDATA));
        if (!self) return DefWindowProcW(menu, message, wp, lp);
        switch (message) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_MOUSEMOVE: {
            RECT box{};
            GetClientRect(menu, &box);
            const int row = self->menuRow(box, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            if (std::exchange(self->contextHover, row) != row) InvalidateRect(menu, nullptr, FALSE);
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, menu, 0};
            TrackMouseEvent(&tracking);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (std::exchange(self->contextHover, 0)) InvalidateRect(menu, nullptr, FALSE);
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT paint{};
            HDC dc = BeginPaint(menu, &paint);
            RECT rect{};
            GetClientRect(menu, &rect);
            const auto colorRef = [](unsigned color) {
                return RGB((color >> 16) & 255, (color >> 8) & 255, color & 255);
            };
            const auto base = self->appearance.backgroundColor();
            const auto accent = self->appearance.accentColor();
            auto background = CreateSolidBrush(colorRef(mixColor(base, accent, 4)));
            FillRect(dc, &rect, background);
            DeleteObject(background);
            SetBkMode(dc, TRANSPARENT);
            const auto font = CreateFontW(-self->pixels(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            const auto old = font ? SelectObject(dc, font) : nullptr;
            RECT text{self->pixels(12), self->pixels(7), rect.right - self->pixels(12), self->pixels(29)};
            SetTextColor(dc, RGB(172, 172, 172));
            DrawTextW(dc, self->contextTitle.c_str(), -1, &text,
                      DT_SINGLELINE | DT_END_ELLIPSIS | DT_VCENTER | DT_NOPREFIX);
            const RECT divider{self->pixels(6), self->pixels(28), rect.right - self->pixels(6), self->pixels(29)};
            const auto dividerBrush = CreateSolidBrush(colorRef(mixColor(base, accent, 31)));
            FillRect(dc, &divider, dividerBrush);
            DeleteObject(dividerBrush);
            auto actionBackground = CreateSolidBrush(colorRef(mixColor(base, accent, 22)));
            const auto hoverBackground = CreateSolidBrush(colorRef(mixColor(base, accent, 13)));
            const auto item = [&](int row, float top, PCWSTR label) {
                RECT action{self->pixels(6), self->pixels(top), rect.right - self->pixels(6),
                            self->pixels(top + 28)};
                FillRect(dc, &action, self->contextHover == row ? hoverBackground : actionBackground);
                action.left += self->pixels(6);
                SetTextColor(dc, RGB(245, 245, 245));
                DrawTextW(dc, label, -1, &action, DT_SINGLELINE | DT_VCENTER);
            };
            if (self->contextTarget) item(1, 30, L"Fenster schlie\u00DFen");
            if (!self->contextApp.launcher.empty()) {
                item(2, self->contextTarget ? 60.0f : 30.0f,
                    self->contextPinned ? L"Von der Taskleiste l\u00F6sen" : L"An Taskleiste anheften");
            }
            DeleteObject(actionBackground);
            DeleteObject(hoverBackground);
            if (old) SelectObject(dc, old);
            if (font) DeleteObject(font);
            EndPaint(menu, &paint);
            return 0;
        }
        case WM_LBUTTONUP: {
            RECT box{};
            GetClientRect(menu, &box);
            const POINT click{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            const int row = self->menuRow(box, click);
            if (row == 1) {
                const HWND target = self->contextTarget;
                DWORD process{};
                GetWindowThreadProcessId(target, &process);
                self->dismissMenu();
                if (process && process == self->contextProcess) PostMessageW(target, WM_CLOSE, 0, 0);
            } else if (row == 2) {
                self->dismissMenu();
                self->togglePin(self->contextApp);
            }
            return 0;
        }
        default: return DefWindowProcW(menu, message, wp, lp);
        }
    }

    bool validTrayFlyout(HWND candidate) const {
        DWORD process{};
        wchar_t name[64]{};
        return candidate && GetWindowThreadProcessId(candidate, &process) && process == trayProcess &&
            GetClassNameW(candidate, name, ARRAYSIZE(name)) &&
            (std::wstring_view(name) == L"NotifyIconOverflowWindow" ||
             std::wstring_view(name) == L"TopLevelWindowForOverflowXamlIsland");
    }

    void closeTrayFlyout() {
        if (validTrayFlyout(trayPopup)) {
            SetWindowPos(trayPopup, trayWasTopmost ? HWND_TOPMOST : HWND_NOTOPMOST,
                trayOriginal.left, trayOriginal.top, 0, 0,
                SWP_HIDEWINDOW | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_ASYNCWINDOWPOS);
        }
        trayPopup = nullptr;
        trayDeadline = trayFeedbackUntil = 0;
        KillTimer(window, trayTimer);
        InvalidateRect(window, nullptr, FALSE);
    }

    bool openTrayFlyout() {
        const auto monitor = MonitorFromRect(&trayAnchor, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{sizeof(info)};
        if (!GetMonitorInfoW(monitor, &info)) return false;
        for (const auto name : {L"TopLevelWindowForOverflowXamlIsland", L"NotifyIconOverflowWindow"}) {
            const auto flyout = FindWindowW(name, nullptr);
            RECT rect{};
            if (!validTrayFlyout(flyout) || !GetWindowRect(flyout, &rect) || IsRectEmpty(&rect)) continue;
            if (const auto toolbar = FindWindowExW(flyout, nullptr, TOOLBARCLASSNAMEW, nullptr)) {
                DWORD_PTR count{};
                if (SendMessageTimeoutW(toolbar, TB_BUTTONCOUNT, 0, 0, SMTO_ABORTIFHUNG, 50, &count) && !count)
                    continue;
            }
            const auto position = tray_flyout::above(info.rcWork, trayAnchor,
                {rect.right - rect.left, rect.bottom - rect.top}, pixels(4));
            const bool topmost = (GetWindowLongPtrW(flyout, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
            if (!SetWindowPos(flyout, HWND_TOPMOST, position.x, position.y, 0, 0,
                SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_ASYNCWINDOWPOS)) continue;
            trayPopup = flyout;
            trayOriginal = rect;
            trayWasTopmost = topmost;
            trayHadFocus = false;
            return true;
        }
        return false;
    }

    void trayUnavailable() {
        closeTrayFlyout();
        trayFeedbackUntil = GetTickCount64() + 2000;
        if (!SetTimer(window, trayTimer, 100, nullptr)) trayFeedbackUntil = 0;
        InvalidateRect(window, nullptr, FALSE);
    }

    void toggleTrayFlyout(D2D1_RECT_F box) {
        if (trayPopup || trayDeadline) {
            closeTrayFlyout();
            return;
        }
        const auto bar = FindWindowW(nativeTaskbarClass, nullptr);
        if (!restored || !bar || bar != nativeTaskbar || !GetWindowThreadProcessId(bar, &trayProcess)) return;
        trayPreviousForeground = GetForegroundWindow();
        trayAnchor = {bounds.left + pixels(box.left), bounds.top + pixels(box.top),
                      bounds.left + pixels(box.right), bounds.top + pixels(box.bottom)};
        trayFeedbackUntil = 0;
        trayDeadline = GetTickCount64() + 500;
        if (!openTrayFlyout()) {
            const auto notify = FindWindowExW(bar, nullptr, L"TrayNotifyWnd", nullptr);
            const auto button = notify ? FindWindowExW(notify, nullptr, L"Button", nullptr) : nullptr;
            // Only dispatch to an unambiguous legacy chevron.
            const bool legacy = button && !FindWindowExW(notify, button, L"Button", nullptr) &&
                PostMessageW(button, BM_CLICK, 0, 0);
            if (!legacy && !invokeXamlChevron(bar)) {
                trayUnavailable();
                return;
            }
        }
        if (!SetTimer(window, trayTimer, 40, nullptr)) trayUnavailable();
        InvalidateRect(window, nullptr, FALSE);
    }

    void trayTick() {
        const auto now = GetTickCount64();
        if (trayFeedbackUntil) {
            if (now >= trayFeedbackUntil) closeTrayFlyout();
            return;
        }
        if (FindWindowW(nativeTaskbarClass, nullptr) != nativeTaskbar) {
            closeTrayFlyout();
            return;
        }
        if (!trayPopup && trayDeadline) openTrayFlyout();
        if (trayPopup && validTrayFlyout(trayPopup) && IsWindowVisible(trayPopup)) {
            trayDeadline = 0;
            const HWND foreground = GetForegroundWindow();
            if (isForeground(trayPopup)) trayHadFocus = true;
            else if (trayHadFocus || foreground != trayPreviousForeground) {
                closeTrayFlyout();
                return;
            }
            POINT cursor{};
            RECT popup{};
            if (((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8000) &&
                GetCursorPos(&cursor) && GetWindowRect(trayPopup, &popup) &&
                !PtInRect(&popup, cursor) && !PtInRect(&trayAnchor, cursor)) closeTrayFlyout();
        } else if (trayDeadline) {
            if (now >= trayDeadline) trayUnavailable();
        } else {
            closeTrayFlyout();
        }
    }

    void activate(const Button& button) {
        if (button.action != Action::Tray && (trayPopup || trayDeadline)) closeTrayFlyout();
        switch (button.action) {
        case Action::Start: shortcut(); break;
        case Action::Settings: shortcut('A'); break;
        case Action::Network:
            if (reinterpret_cast<INT_PTR>(ShellExecuteW(window, L"open", L"ms-availablenetworks:",
                    nullptr, nullptr, SW_SHOWNORMAL)) <= 32) {
                ShellExecuteW(window, L"open", L"ms-settings:network-wifi", nullptr, nullptr, SW_SHOWNORMAL);
            }
            break;
        case Action::Back: page(false); break;
        case Action::Tray: toggleTrayFlyout(button.box); break;
        case Action::Forward: page(true); break;
        case Action::Expand:
            expanded = !expanded;
            layout();
            if (expanded && !hiddenPins.empty() && first + visible <= apps.size()) {
                first = apps.size() - visible + 1;
                layout();
            }
            setHovered(-1);
            InvalidateRect(window, nullptr, FALSE);
            break;
        case Action::App:
            if (IsWindow(button.target)) {
                if (!IsIconic(button.target) && isForeground(button.target)) {
                    ShowWindowAsync(button.target, SW_MINIMIZE);
                    break;
                }
                if (IsIconic(button.target)) ShowWindowAsync(button.target, SW_RESTORE);
                SetForegroundWindow(button.target);
            }
            break;
        case Action::Pin: {
            const auto& app = pinned[button.appIndex];
            const auto path = app.packaged ? L"shell:AppsFolder\\" + app.launcher : app.launcher;
            if (reinterpret_cast<INT_PTR>(ShellExecuteW(window, L"open", path.c_str(),
                    nullptr, nullptr, SW_SHOWNORMAL)) <= 32) {
                diagnostics::log(diagnostics::Event::DockShortcut, diagnostics::Domain::Win32, GetLastError());
            }
            break;
        }
        case Action::Clock: toggleCalendar(); break;
        }
    }

    static LRESULT CALLBACK dispatch(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
        if (message == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
            auto* self = static_cast<State*>(create->lpCreateParams);
            self->window = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto* self = reinterpret_cast<State*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self) return DefWindowProcW(hwnd, message, wp, lp);
        return self->handle(message, wp, lp);
    }

    LRESULT handle(UINT message, WPARAM wp, LPARAM lp) {
        switch (message) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: paint(); return 0;
        case WM_SIZE:
            if (glassBitmap || (solidTarget && FAILED(solidTarget->Resize(D2D1::SizeU(LOWORD(lp), HIWORD(lp)))))) {
                resetTarget();
            }
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        case WM_MOUSEMOVE: {
            const int current = hit(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            const HWND targetWindow = current >= 0 && !contextWindow && !pressed
                ? buttons[static_cast<size_t>(current)].target : nullptr;
            if ((targetWindow || !previewWindow) && targetWindow != previewTarget) {
                closePreview();
                if (targetWindow) {
                    previewTarget = targetWindow;
                    SetTimer(window, previewTimer, 400, nullptr);
                }
            }
            if (current != hovered) {
                setHovered(current);
            }
            if (!trackingHover) {
                TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, window, 0};
                trackingHover = TrackMouseEvent(&tracking) != FALSE;
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            trackingHover = false;
            if (!previewWindow) closePreview();
            pressed.reset();
            setHovered(-1);
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        case WM_LBUTTONDOWN: {
            closePreview();
            dismissMenu();
            const int current = hit(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            pressed.reset();
            if (current >= 0) pressed = buttons[static_cast<size_t>(current)];
            return 0;
        }
        case WM_LBUTTONUP: {
            const int current = hit(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (const auto down = std::exchange(pressed, std::nullopt); current >= 0 && down) {
                const auto button = buttons[static_cast<size_t>(current)];
                if (button.action == down->action && button.target == down->target &&
                    button.launcher == down->launcher) activate(button);
            }
            return 0;
        }
        case WM_RBUTTONUP:
            appMenu(lp);
            return 0;
        case WM_MOUSEWHEEL:
            closePreview();
            page(GET_WHEEL_DELTA_WPARAM(wp) < 0);
            return 0;
        case WM_DPICHANGED:
        case WM_DISPLAYCHANGE:
            closeTrayFlyout();
            queueRefresh();
            return 0;
        case WM_SETTINGCHANGE: queueRefresh(); return 0;
        case WM_TIMECHANGE: updateClock(); return 0;
        case WM_TIMER:
            if (wp == hoverMotionTimer) {
                const auto now = ui_motion::Clock::now();
                if (!hoverIn.active(now) && !hoverOut.active(now)) KillTimer(window, hoverMotionTimer);
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            }
            if (wp == glass::WindowBackdrop::timer) liveGlass.tick(window);
            if (wp == clockTimer) updateClock();
            if (wp == trayTimer) trayTick();
            if (wp == menuTimer) dismissMenu();
            if (wp == previewTimer) previewTick();
            if (wp == previewLeaveTimer) previewLeaveTick();
            if (wp == previewCaptureTimer) previewCaptureTick();
            return 0;
        case refreshMessage: pending = false; refresh(); return 0;
        case dismissMenuMessage:
            closePreview();
            dismissMenu();
            return 0;
        case networkMessage: {
            const auto updated = networkStatus();
            if (updated != network) {
                network = updated;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        }
        case WM_DESTROY:
            restoreNativeTaskbar();
            closePreview();
            liveGlass.sync(window, false);
            dismissMenu();
            if (interfaceEvents) CancelMibChangeNotify2(interfaceEvents);
            if (routeEvents) CancelMibChangeNotify2(routeEvents);
            if (listening == this) listening = nullptr;
            for (const auto hook : hooks) if (hook) UnhookWinEvent(hook);
            KillTimer(window, clockTimer);
            return 0;
        case WM_NCDESTROY: {
            const auto saved = window;
            window = nullptr;
            return DefWindowProcW(saved, message, wp, lp);
        }
        default:
            if (taskbarCreated && message == taskbarCreated) {
                queueRefresh();
                return 0;
            }
            return DefWindowProcW(window, message, wp, lp);
        }
    }

    HWND lastActive{};
};

Dock::Dock() = default;
Dock::~Dock() { close(); }

void Dock::close() {
    if (state && state->window) DestroyWindow(state->window);
}

void Dock::setAppearance(const Appearance& appearance) {
    if (!state) return;
    const bool modeChanged = state->appearance.surface != appearance.surface;
    state->appearance = appearance;
    state->syncWorkArea();
    if (state->window) {
        if (modeChanged) {
            state->resetTarget();
            setPerPixelSurface(state->window, appearance.surface == Appearance::Surface::Glass);
            RECT client{};
            GetClientRect(state->window, &client);
            state->shapeWindow(client.right, client.bottom);
            state->liveGlass.sync(state->window, appearance.surface == Appearance::Surface::Glass);
        }
        InvalidateRect(state->window, nullptr, FALSE);
        if (modeChanged) UpdateWindow(state->window);
    }
    if (state->contextWindow) InvalidateRect(state->contextWindow, nullptr, FALSE);
}

bool Dock::open(HINSTANCE instance, HWND owner, Media& media) {
    state = std::make_unique<State>();
    state->media = &media;
    if (!state->initialize()) return false;
    WNDCLASSW definition{};
    definition.lpfnWndProc = State::dispatch;
    definition.hInstance = instance;
    definition.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    definition.lpszClassName = L"IslandOverlay.Dock";
    if (!RegisterClassW(&definition) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    definition.lpfnWndProc = State::menuDispatch;
    definition.lpszClassName = L"IslandOverlay.DockMenu";
    if (!RegisterClassW(&definition) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    definition.lpfnWndProc = State::previewDispatch;
    definition.lpszClassName = previewClass;
    if (!RegisterClassW(&definition) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    if (!CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"IslandOverlay.Dock",
        L"NotchDock Taskleiste", WS_POPUP, 0, 0, 1, 1, owner, nullptr, instance, state.get())) return false;
    if (!state->listen()) {
        DestroyWindow(state->window);
        return false;
    }
    state->loadPins();
    state->refresh();
    state->watchNetwork();
    state->updateClock();
    if (!state->hideNativeTaskbar()) {
        const auto error = GetLastError();
        diagnostics::log(diagnostics::Event::DockRecovery, diagnostics::Domain::Win32, error);
        DestroyWindow(state->window);
        SetLastError(error);
        return false;
    }
    state->taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    state->managingNative = true;
    state->layout();
    ShowWindow(state->window, SW_SHOWNOACTIVATE);
    return true;
}

bool Dock::runRecovery(const wchar_t* commandLine) {
    constexpr std::wstring_view prefix = L"--recover-taskbar ";
    if (!std::wstring_view(commandLine).starts_with(prefix)) return false;
    unsigned long long parentValue{}, eventValue{};
    dock_recovery::WorkArea workArea;
    long long stateValue{};
    unsigned long long areaEventValue{}, readyValue{};
    if (swscanf_s(commandLine + prefix.size(),
                  L"%llu %llu %31ls %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %lld %llu %llu",
                  &parentValue, &eventValue, workArea.device, static_cast<unsigned>(ARRAYSIZE(workArea.device)),
                  &workArea.monitor.left, &workArea.monitor.top, &workArea.monitor.right, &workArea.monitor.bottom,
                  &workArea.original.left, &workArea.original.top, &workArea.original.right, &workArea.original.bottom,
                  &workArea.extended.left, &workArea.extended.top, &workArea.extended.right, &workArea.extended.bottom,
                  &stateValue, &areaEventValue, &readyValue) == 18) {
        const HANDLE parent = reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(parentValue));
        const HANDLE event = reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(eventValue));
        const HANDLE areaEvent = reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(areaEventValue));
        const HANDLE ready = reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(readyValue));
        const std::unique_ptr<void, decltype(&CloseHandle)> instanceGuard(
            OpenMutexW(SYNCHRONIZE, FALSE, instanceMutex), CloseHandle);
        const HANDLE handles[]{event, parent};
        // Keep the instance name alive until crash recovery has finished.
        if (!instanceGuard || WaitForMultipleObjects(ARRAYSIZE(handles), handles, FALSE, 0) != WAIT_TIMEOUT ||
            WaitForSingleObject(areaEvent, 0) != WAIT_TIMEOUT || !SetEvent(ready)) return true;
        CloseHandle(ready);
        if (WaitForMultipleObjects(ARRAYSIZE(handles), handles, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
            if (WaitForSingleObject(areaEvent, 0) == WAIT_OBJECT_0) {
                restoreWorkArea(workArea);
                restoreAutoHide(true, static_cast<LPARAM>(stateValue));
            }
            showNativeTaskbar(true);
        }
        CloseHandle(event);
        CloseHandle(areaEvent);
        CloseHandle(parent);
    }
    return true;
}

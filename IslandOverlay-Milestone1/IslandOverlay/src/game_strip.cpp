#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winternl.h>
#include <dwmapi.h>
#include <d3dkmthk.h>
#include <evntrace.h>
#include <evntcons.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <pdh.h>
#include <pdhmsg.h>

#include "game_strip.h"
#include "widgets.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <map>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
constexpr wchar_t className[] = L"NotchDock.GameStrip";
constexpr GUID dxgiProvider{0xca11c036, 0x0102, 0x4a2d, {0xa6, 0xad, 0xf0, 0x3c, 0xfe, 0xd5, 0xd3, 0xc9}};

struct TraceProperties {
    EVENT_TRACE_PROPERTIES properties{};
    wchar_t name[64]{};
};

class PresentRate {
public:
    ~PresentRate() { stop(); }

    void start(DWORD process) {
        events = 0;
        TraceProperties trace{};
        trace.properties.Wnode.BufferSize = sizeof(trace);
        trace.properties.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
        trace.properties.Wnode.ClientContext = 1;
        trace.properties.LogFileMode = EVENT_TRACE_REAL_TIME_MODE;
        trace.properties.FlushTimer = 1;
        trace.properties.MinimumBuffers = 2;
        trace.properties.MaximumBuffers = 24;
        trace.properties.LoggerNameOffset = offsetof(TraceProperties, name);
        name = L"NotchDock.Game." + std::to_wstring(GetCurrentProcessId());
        if (StartTraceW(&session, name.c_str(), &trace.properties) != ERROR_SUCCESS) {
            session = 0;
            return;
        }
        EVENT_FILTER_DESCRIPTOR filter{reinterpret_cast<ULONGLONG>(&process), sizeof(process), EVENT_FILTER_TYPE_PID};
        ENABLE_TRACE_PARAMETERS parameters{};
        parameters.Version = ENABLE_TRACE_PARAMETERS_VERSION_2;
        parameters.EnableFilterDesc = &filter;
        parameters.FilterDescCount = 1;
        if (EnableTraceEx2(session, &dxgiProvider, EVENT_CONTROL_CODE_ENABLE_PROVIDER,
            TRACE_LEVEL_VERBOSE, 0x8000000000000002ULL, 0, 0, &parameters) != ERROR_SUCCESS) {
            stop();
            return;
        }
        EVENT_TRACE_LOGFILEW log{};
        log.LoggerName = name.data();
        log.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
        log.Context = this;
        log.EventRecordCallback = [](EVENT_RECORD* record) {
            const auto id = record->EventHeader.EventDescriptor.Id;
            auto* self = static_cast<PresentRate*>(record->UserContext);
            if (record->EventHeader.ProcessId == self->pid &&
                IsEqualGUID(record->EventHeader.ProviderId, dxgiProvider) && (id == 0x2a || id == 0x37))
                self->events.fetch_add(1, std::memory_order_relaxed);
        };
        reader = OpenTraceW(&log);
        if (reader == INVALID_PROCESSTRACE_HANDLE) {
            stop();
            return;
        }
        pid = process;
        worker = std::thread([handle = reader]() mutable { ProcessTrace(&handle, 1, nullptr, nullptr); });
    }

    void stop() {
        if (session) {
            TraceProperties trace{};
            trace.properties.Wnode.BufferSize = sizeof(trace);
            trace.properties.LoggerNameOffset = offsetof(TraceProperties, name);
            ControlTraceW(session, name.c_str(), &trace.properties, EVENT_TRACE_CONTROL_STOP);
            session = 0;
        }
        if (reader != INVALID_PROCESSTRACE_HANDLE) {
            CloseTrace(reader);
            reader = INVALID_PROCESSTRACE_HANDLE;
        }
        if (worker.joinable()) worker.join();
    }

    unsigned take() { return events.exchange(0, std::memory_order_relaxed); }

private:
    DWORD pid{};
    TRACEHANDLE session{};
    TRACEHANDLE reader{INVALID_PROCESSTRACE_HANDLE};
    std::wstring name;
    std::thread worker;
    std::atomic<unsigned> events{};
};

ULONGLONG networkBytes() {
    MIB_IF_TABLE2* table{};
    if (GetIfTable2(&table) != NO_ERROR) return 0;
    ULONGLONG bytes{};
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const auto& adapter = table->Table[i];
        if (adapter.OperStatus == IfOperStatusUp && adapter.InterfaceAndOperStatusFlags.HardwareInterface)
            bytes += adapter.InOctets;
    }
    FreeMibTable(table);
    return bytes;
}

std::wstring percent(int value) {
    return value < 0 ? L"—" : std::to_wstring(value) + L"%";
}

bool fullscreenWindow(HWND window, MONITORINFOEXW& monitor) {
    if (!window || window == GetShellWindow() || window == GetDesktopWindow() || IsIconic(window) ||
        !IsWindowVisible(window)) return false;
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    if (IsZoomed(window) && (style & WS_CAPTION) == WS_CAPTION) return false;
    RECT bounds{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))) &&
        !GetWindowRect(window, &bounds)) return false;
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONULL), &monitor)) return false;
    const auto& screen = monitor.rcMonitor;
    return bounds.left <= screen.left && bounds.top <= screen.top &&
        bounds.right >= screen.right && bounds.bottom >= screen.bottom;
}
}

struct GameStrip::State {
    HWND window{};
    DWORD game{};
    PresentRate presents;
    Widgets system;
    PDH_HQUERY query{};
    PDH_HCOUNTER gpu{};
    D3DKMT_HANDLE adapter{};
    std::wstring display;
    std::array<std::wstring, 6> labels{};
    ULONGLONG previousBytes{}, previousTick{};
    UINT dpi{96};

    ~State() { close(); }

    void close() {
        if (window) DestroyWindow(window);
        window = nullptr;
        stopSampling();
    }

    void stopSampling() {
        presents.stop();
        if (query) PdhCloseQuery(query);
        if (adapter) {
            D3DKMT_CLOSEADAPTER closeAdapter{adapter};
            D3DKMTCloseAdapter(&closeAdapter);
        }
        adapter = 0;
        display.clear();
        query = nullptr;
        gpu = nullptr;
        game = 0;
        previousBytes = previousTick = 0;
    }

    int gpuTemperature() const {
        if (!adapter) return -1;
        D3DKMT_ADAPTER_PERFDATA data{};
        D3DKMT_QUERYADAPTERINFO request{adapter, KMTQAITYPE_ADAPTERPERFDATA, &data, sizeof(data)};
        if (D3DKMTQueryAdapterInfo(&request) < 0 || !data.Temperature || data.Temperature > 1500) return -1;
        return static_cast<int>((data.Temperature + 5) / 10);
    }

    int gpuLoad() const {
        if (!gpu || PdhCollectQueryData(query) != ERROR_SUCCESS) return -1;
        DWORD size{}, count{};
        if (PdhGetFormattedCounterArrayW(gpu, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100,
            &size, &count, nullptr) != PDH_MORE_DATA) return -1;
        std::vector<PDH_FMT_COUNTERVALUE_ITEM_W> storage(
            (size + sizeof(PDH_FMT_COUNTERVALUE_ITEM_W) - 1) / sizeof(PDH_FMT_COUNTERVALUE_ITEM_W));
        if (PdhGetFormattedCounterArrayW(gpu, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100,
            &size, &count, storage.data()) != ERROR_SUCCESS) return -1;
        std::map<std::wstring_view, double> engines;
        for (DWORD i = 0; i < count; ++i) {
            const std::wstring_view name = storage[i].szName;
            const auto engineStart = name.find(L"_luid_");
            const auto status = storage[i].FmtValue.CStatus;
            if (engineStart != name.npos && name.ends_with(L"_engtype_3D") &&
                (status == PDH_CSTATUS_VALID_DATA || status == PDH_CSTATUS_NEW_DATA))
                engines[name.substr(engineStart)] += storage[i].FmtValue.doubleValue;
        }
        if (engines.empty()) return -1;
        double busiest{};
        for (const auto& engine : engines) busiest = std::max(busiest, engine.second);
        return static_cast<int>(std::lround(std::clamp(busiest, 0.0, 100.0)));
    }

    void sample(bool first) {
        system.sample(first);
        const auto elapsed = GetTickCount64();
        const auto bytes = networkBytes();
        const auto frames = presents.take();
        const auto interval = elapsed - previousTick;
        wchar_t time[32]{}, speed[32]{};
        GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &system.local, nullptr, time, ARRAYSIZE(time));
        if (previousTick && interval && bytes >= previousBytes)
            swprintf_s(speed, L"%.1f Mbps", static_cast<double>(bytes - previousBytes) * 0.008 / interval);
        else wcscpy_s(speed, L"—");
        const auto temperature = gpuTemperature();
        labels = {L"FPS " + (frames && interval && !first ?
            std::to_wstring(std::lround(frames * 1000.0 / interval)) : L"—"),
            L"CPU " + percent(system.cpu), L"GPU " + percent(gpuLoad()) +
            (temperature >= 0 ? L"  " + std::to_wstring(temperature) + L"\u00B0" : L""),
            L"RAM " + percent(system.memory), std::wstring(L"↓ ") + speed, time};
        previousBytes = bytes;
        previousTick = elapsed;
    }

    void paint(HWND surface) const {
        PAINTSTRUCT paint{};
        const auto dc = BeginPaint(surface, &paint);
        RECT rect{};
        GetClientRect(surface, &rect);
        FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        const auto font = CreateFontW(-MulDiv(12, dpi, 96), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE,
            FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH, L"Segoe UI");
        const auto old = font ? SelectObject(dc, font) : nullptr;
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(245, 245, 245));
        for (int i = 0; i < static_cast<int>(labels.size()); ++i) {
            RECT cell{rect.right * i / 6, 0, rect.right * (i + 1) / 6, rect.bottom};
            DrawTextW(dc, labels[i].c_str(), -1, &cell, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
        }
        if (old) SelectObject(dc, old);
        if (font) DeleteObject(font);
        EndPaint(surface, &paint);
    }

    static LRESULT CALLBACK dispatch(HWND window, UINT message, WPARAM wp, LPARAM lp) {
        if (message == WM_NCCREATE) {
            const auto* create = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        const auto self = reinterpret_cast<State*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_PAINT && self) { self->paint(window); return 0; }
        if (message == WM_NCHITTEST) return HTTRANSPARENT;
        if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        return DefWindowProcW(window, message, wp, lp);
    }
};

GameStrip::GameStrip() : state(std::make_unique<State>()) {}
GameStrip::~GameStrip() = default;
void GameStrip::close() { state->close(); }

void GameStrip::update(HINSTANCE instance, HWND owner) {
    const HWND active = GetForegroundWindow();
    DWORD pid{};
    GetWindowThreadProcessId(active, &pid);
    MONITORINFOEXW monitor{sizeof(monitor)};
    if (!pid || pid == GetCurrentProcessId() || !fullscreenWindow(active, monitor)) {
        close();
        return;
    }
    const bool first = state->game != pid;
    if (first) {
        state->stopSampling();
        state->game = pid;
        state->presents.start(pid);
        if (PdhOpenQueryW(nullptr, 0, &state->query) == ERROR_SUCCESS)
            PdhAddEnglishCounterW(state->query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &state->gpu);
    }
    if (state->display != monitor.szDevice) {
        if (state->adapter) {
            D3DKMT_CLOSEADAPTER closeAdapter{state->adapter};
            D3DKMTCloseAdapter(&closeAdapter);
            state->adapter = 0;
        }
        state->display = monitor.szDevice;
        D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME adapter{};
        wcscpy_s(adapter.DeviceName, monitor.szDevice);
        if (D3DKMTOpenAdapterFromGdiDisplayName(&adapter) >= 0) state->adapter = adapter.hAdapter;
    }
    if (!state->window) {
        WNDCLASSW definition{};
        definition.hInstance = instance;
        definition.lpfnWndProc = State::dispatch;
        definition.lpszClassName = className;
        if (!RegisterClassW(&definition) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) { close(); return; }
        state->window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
            WS_EX_TRANSPARENT | WS_EX_TOPMOST, className, L"NotchDock Spielleiste", WS_POPUP,
            monitor.rcMonitor.left, monitor.rcMonitor.top, 1, 1, owner, nullptr, instance, state.get());
        if (!state->window) { close(); return; }
        SetLayeredWindowAttributes(state->window, 0, 230, LWA_ALPHA);
    }
    state->dpi = GetDpiForWindow(active);
    if (!state->dpi) state->dpi = 96;
    const auto& screen = monitor.rcMonitor;
    const int width = std::min<int>(screen.right - screen.left, MulDiv(580, state->dpi, 96));
    const int height = MulDiv(34, state->dpi, 96);
    state->sample(first);
    SetWindowPos(state->window, HWND_TOPMOST, screen.left + (screen.right - screen.left - width) / 2,
        screen.top, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(state->window, nullptr, FALSE);
}

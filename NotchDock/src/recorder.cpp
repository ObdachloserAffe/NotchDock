#include "recorder.h"
#include "diagnostics.h"
#include "device_lifecycle.h"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <shlobj.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <cwchar>

namespace {
using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using device_lifecycle::Recording;
constexpr UINT32 framesPerSecond = 60;
constexpr auto frameInterval = std::chrono::nanoseconds(1000000000 / framesPerSecond);

struct FramePacer {
    HANDLE timer{CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                      TIMER_MODIFY_STATE | SYNCHRONIZE)};
    ~FramePacer() { if (timer) CloseHandle(timer); }
    void wait(Clock::time_point deadline) const {
        using Ticks = std::chrono::duration<LONGLONG, std::ratio<1, 10000000>>;
        const auto remaining = std::chrono::ceil<Ticks>(deadline - Clock::now()).count();
        if (remaining <= 0) return;
        LARGE_INTEGER due{};
        due.QuadPart = -remaining;
        if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) {
            WaitForSingleObject(timer, INFINITE);
        } else {
            std::this_thread::sleep_until(deadline);
        }
    }
};

std::wstring recordingPath() {
    PWSTR videos{};
    const auto result = SHGetKnownFolderPath(FOLDERID_Videos, KF_FLAG_CREATE, nullptr, &videos);
    if (FAILED(result) || !videos) return {};
    std::wstring folder(videos);
    CoTaskMemFree(videos);
    folder += L"\\IslandOverlay";
    if (!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return {};
    SYSTEMTIME now{};
    GetLocalTime(&now);
    GUID id{};
    if (FAILED(CoCreateGuid(&id))) return {};
    wchar_t name[100]{};
    swprintf_s(name, L"\\Aufnahme-%04u%02u%02u-%02u%02u%02u-%08lX.mp4",
        static_cast<unsigned>(now.wYear), static_cast<unsigned>(now.wMonth),
        static_cast<unsigned>(now.wDay), static_cast<unsigned>(now.wHour),
        static_cast<unsigned>(now.wMinute), static_cast<unsigned>(now.wSecond), id.Data1);
    return folder + name;
}

struct CaptureBuffer {
    HDC screen{}, target{};
    HBITMAP image{};
    HGDIOBJ previous{};
    void* pixels{};
    HCURSOR cursorShape{};
    POINT cursorHotspot{};
    SIZE cursorSize{};
    ~CaptureBuffer() {
        if (target && previous && previous != HGDI_ERROR) SelectObject(target, previous);
        if (image) DeleteObject(image);
        if (target) DeleteDC(target);
        if (screen) ReleaseDC(nullptr, screen);
    }
    bool open(UINT32 width, UINT32 height) {
        screen = GetDC(nullptr);
        if (!screen) return false;
        target = CreateCompatibleDC(screen);
        if (!target) return false;
        BITMAPINFO bitmap{};
        bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bitmap.bmiHeader.biWidth = static_cast<LONG>(width);
        bitmap.bmiHeader.biHeight = -static_cast<LONG>(height);
        bitmap.bmiHeader.biPlanes = 1;
        bitmap.bmiHeader.biBitCount = 32;
        bitmap.bmiHeader.biCompression = BI_RGB;
        image = CreateDIBSection(target, &bitmap, DIB_RGB_COLORS, &pixels, nullptr, 0);
        if (!image || !pixels) return false;
        previous = SelectObject(target, image);
        SetStretchBltMode(target, COLORONCOLOR);
        return previous && previous != HGDI_ERROR;
    }
    void drawCursor(const CURSORINFO& cursor, RECT source, UINT32 width, UINT32 height) {
        if (!(cursor.flags & CURSOR_SHOWING) || !cursor.hCursor ||
            !PtInRect(&source, cursor.ptScreenPos)) return;
        if (cursorShape != cursor.hCursor) {
            ICONINFO info{};
            if (!GetIconInfo(cursor.hCursor, &info)) return;
            BITMAP shape{};
            const auto bitmap = info.hbmColor ? info.hbmColor : info.hbmMask;
            const bool valid = bitmap && GetObjectW(bitmap, sizeof(shape), &shape) != 0;
            if (info.hbmColor) DeleteObject(info.hbmColor);
            if (info.hbmMask) DeleteObject(info.hbmMask);
            if (!valid) return;
            cursorShape = cursor.hCursor;
            cursorHotspot = {static_cast<LONG>(info.xHotspot), static_cast<LONG>(info.yHotspot)};
            cursorSize = {shape.bmWidth, info.hbmColor ? shape.bmHeight : shape.bmHeight / 2};
        }
        const int sourceWidth = source.right - source.left;
        const int sourceHeight = source.bottom - source.top;
        const int x = MulDiv(cursor.ptScreenPos.x - source.left - cursorHotspot.x, width, sourceWidth);
        const int y = MulDiv(cursor.ptScreenPos.y - source.top - cursorHotspot.y, height, sourceHeight);
        const int w = std::max(1, MulDiv(cursorSize.cx, width, sourceWidth));
        const int h = std::max(1, MulDiv(cursorSize.cy, height, sourceHeight));
        DrawIconEx(target, x, y, cursor.hCursor, w, h, 0, nullptr, DI_NORMAL);
    }

    bool grab(RECT source, UINT32 width, UINT32 height) {
        const int w = source.right - source.left;
        const int h = source.bottom - source.top;
        const bool copied = w == static_cast<int>(width) && h == static_cast<int>(height)
            ? BitBlt(target, 0, 0, w, h, screen, source.left, source.top, SRCCOPY | CAPTUREBLT)
            : StretchBlt(target, 0, 0, width, height, screen, source.left, source.top, w, h,
                         SRCCOPY | CAPTUREBLT);
        if (!copied) return false;
        CURSORINFO cursor{sizeof(cursor)};
        if (GetCursorInfo(&cursor)) drawCursor(cursor, source, width, height);
        return GdiFlush() != FALSE;
    }
};

HRESULT videoType(IMFMediaType* type, REFGUID subtype, UINT32 width, UINT32 height) {
    HRESULT status = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    if (SUCCEEDED(status)) status = type->SetGUID(MF_MT_SUBTYPE, subtype);
    if (SUCCEEDED(status)) status = type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    if (SUCCEEDED(status)) status = MFSetAttributeSize(type, MF_MT_FRAME_SIZE, width, height);
    if (SUCCEEDED(status)) status = MFSetAttributeRatio(type, MF_MT_FRAME_RATE, framesPerSecond, 1);
    if (SUCCEEDED(status)) status = MFSetAttributeRatio(type, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    return status;
}

HRESULT writeFrame(IMFSinkWriter* writer, DWORD stream, const void* pixels, DWORD bytes, LONGLONG time) {
    ComPtr<IMFMediaBuffer> buffer;
    ComPtr<IMFSample> sample;
    BYTE* destination{};
    HRESULT status = MFCreateMemoryBuffer(bytes, buffer.GetAddressOf());
    if (SUCCEEDED(status)) status = buffer->Lock(&destination, nullptr, nullptr);
    if (SUCCEEDED(status)) {
        std::memcpy(destination, pixels, bytes);
        status = buffer->Unlock();
    }
    if (SUCCEEDED(status)) status = buffer->SetCurrentLength(bytes);
    if (SUCCEEDED(status)) status = MFCreateSample(sample.GetAddressOf());
    if (SUCCEEDED(status)) status = sample->AddBuffer(buffer.Get());
    if (SUCCEEDED(status)) status = sample->SetSampleTime(time);
    if (SUCCEEDED(status)) status = sample->SetSampleDuration(10000000 / framesPerSecond);
    if (SUCCEEDED(status)) status = writer->WriteSample(stream, sample.Get());
    return status;
}

template <typename Frame, typename Started, typename Saving>
Recording writeVideo(const std::wstring& path, UINT32 width, UINT32 height, std::stop_token stop,
                     Frame grab, Started started, Saving saving) {
    ComPtr<IMFSinkWriter> writer;
    ComPtr<IMFMediaType> encoded, raw;
    DWORD stream{};
    HRESULT status = MFCreateSinkWriterFromURL(path.c_str(), nullptr, nullptr, writer.GetAddressOf());
    if (SUCCEEDED(status)) status = MFCreateMediaType(encoded.GetAddressOf());
    if (SUCCEEDED(status)) status = videoType(encoded.Get(), MFVideoFormat_H264, width, height);
    if (SUCCEEDED(status)) status = encoded->SetUINT32(MF_MT_AVG_BITRATE, 10000000);
    if (SUCCEEDED(status)) status = writer->AddStream(encoded.Get(), &stream);
    if (SUCCEEDED(status)) status = MFCreateMediaType(raw.GetAddressOf());
    if (SUCCEEDED(status)) status = videoType(raw.Get(), MFVideoFormat_RGB32, width, height);
    if (SUCCEEDED(status)) status = raw->SetUINT32(MF_MT_DEFAULT_STRIDE, width * 4);
    if (SUCCEEDED(status)) status = writer->SetInputMediaType(stream, raw.Get(), nullptr);
    if (SUCCEEDED(status)) status = writer->BeginWriting();
    if (FAILED(status)) return Recording::Failed;
    const FramePacer pacer;
    const auto start = Clock::now();
    auto next = start;
    bool wrote = false;
    while (!stop.stop_requested()) {
        const auto* pixels = grab();
        if (!pixels) { status = E_FAIL; break; }
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
        status = writeFrame(writer.Get(), stream, pixels, width * height * 4,
                            wrote ? elapsed / 100 : 0);
        if (FAILED(status)) break;
        if (!wrote) started();
        wrote = true;
        next += frameInterval;
        const auto now = Clock::now();
        if (now - next >= frameInterval) next = now;
        if (!stop.stop_requested()) pacer.wait(next);
    }
    if (!wrote) return device_lifecycle::recordingResult(false, false, stop.stop_requested());
    saving();
    diagnostics::log(diagnostics::Event::RecorderFinalizeStart, diagnostics::Domain::Internal, 0);
    const auto finalizeStart = Clock::now();
    const auto finalized = writer->Finalize();
    diagnostics::elapsed(diagnostics::Event::RecorderFinalize, diagnostics::Domain::HResult,
                         static_cast<DWORD>(finalized), finalizeStart, device_lifecycle::shutdownWarning);
    return device_lifecycle::recordingResult(wrote, SUCCEEDED(status) && SUCCEEDED(finalized), stop.stop_requested());
}

Recording record(const std::wstring& path, RECT source, std::stop_token stop, auto started, auto saving) {
    if (stop.stop_requested()) return Recording::Cancelled;
    const int width = source.right - source.left;
    const int height = source.bottom - source.top;
    if (width < 2 || height < 2) return Recording::Failed;
    const double scale = std::min({1.0, 1920.0 / width, 1080.0 / height});
    const auto videoWidth = std::max(2u, static_cast<UINT32>(width * scale) & ~1u);
    const auto videoHeight = std::max(2u, static_cast<UINT32>(height * scale) & ~1u);
    CaptureBuffer screen;
    if (!screen.open(videoWidth, videoHeight)) return Recording::Failed;
    return writeVideo(path, videoWidth, videoHeight, stop, [&]() -> const void* {
        return screen.grab(source, videoWidth, videoHeight) ? screen.pixels : nullptr;
    }, started, saving);
}
}

ScreenRecorder::~ScreenRecorder() { shutdown(); }

void ScreenRecorder::start(HWND window, UINT message, RECT monitor) {
    const auto current = status();
    if (current == Status::Starting || current == Status::Recording ||
        current == Status::Saving || current == Status::SlowSaving) return;
    if (worker.joinable()) worker.join();
    output = recordingPath();
    if (output.empty()) {
        diagnostics::log(diagnostics::Event::RecorderFailure, diagnostics::Domain::Internal, 1);
        phase = Status::Failed;
        return;
    }
    phase = Status::Starting;
    try {
        const auto partial = output.substr(0, output.size() - 4) + L".unfinished.mp4";
        worker = std::jthread([this, window, message, monitor, partial](std::stop_token stop) {
            const auto apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            auto result = Recording::Failed;
            if (SUCCEEDED(apartment)) {
                if (SUCCEEDED(MFStartup(MF_VERSION))) {
                    result = record(partial, monitor, stop, [&] {
                        auto expected = Status::Starting;
                        phase.compare_exchange_strong(expected, Status::Recording);
                        PostMessageW(window, message, 0, 0);
                    }, [&] {
                        auto expected = Status::Recording;
                        if (phase.compare_exchange_strong(expected, Status::Saving))
                            PostMessageW(window, message, 0, 0);
                    });
                    MFShutdown();
                }
                CoUninitialize();
            }
            if (result == Recording::Saved && !MoveFileW(partial.c_str(), output.c_str())) {
                diagnostics::log(diagnostics::Event::RecorderFailure, diagnostics::Domain::Win32, GetLastError());
                result = Recording::Incomplete;
            }
            if (result == Recording::Failed || result == Recording::Incomplete) {
                diagnostics::log(diagnostics::Event::RecorderFailure,
                                 FAILED(apartment) ? diagnostics::Domain::HResult : diagnostics::Domain::Internal,
                                 FAILED(apartment) ? static_cast<DWORD>(apartment) :
                                 result == Recording::Incomplete ? 4 : 2);
            }
            if (result == Recording::Incomplete) {
                phase = Status::Incomplete;
            } else if (result == Recording::Saved) {
                phase = Status::Saved;
            } else {
                DeleteFileW(partial.c_str());
                phase = result == Recording::Cancelled ? Status::Idle : Status::Failed;
            }
            PostMessageW(window, message, 0, 0);
        });
    } catch (...) {
        diagnostics::log(diagnostics::Event::RecorderFailure, diagnostics::Domain::Internal, 3);
        phase = Status::Failed;
    }
}

void ScreenRecorder::stop() {
    auto previous = status();
    while (previous == Status::Starting || previous == Status::Recording) {
        if (phase.compare_exchange_weak(previous, Status::Saving)) {
            worker.request_stop();
            return;
        }
    }
}

void ScreenRecorder::noteSlowSave() {
    auto expected = Status::Saving;
    if (phase.compare_exchange_strong(expected, Status::SlowSaving))
        diagnostics::log(diagnostics::Event::RecorderSaveDelay, diagnostics::Domain::Win32, WAIT_TIMEOUT);
}

void ScreenRecorder::shutdown() {
    if (worker.joinable()) {
        stop();
        const auto start = Clock::now();
        const auto waited = WaitForSingleObject(worker.native_handle(),
            static_cast<DWORD>(std::chrono::milliseconds(device_lifecycle::shutdownWarning).count()));
        diagnostics::elapsed(diagnostics::Event::RecorderShutdownWait, diagnostics::Domain::Win32,
            waited == WAIT_FAILED ? GetLastError() : waited, start, device_lifecycle::shutdownWarning);
        worker.join();
    }
}

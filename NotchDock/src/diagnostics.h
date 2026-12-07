#pragma once

#include <cstdint>
#include <chrono>

namespace diagnostics {
// Events are fixed at compile time. Call sites cannot log user strings, paths or URLs.
enum class Event {
    WindowOperation, RenderRetry, DockRecovery, DockShortcut, LauncherCommand,
    MediaOperation, LyricsTransport, LyricsHttp, LyricsResponse, LyricsWorker,
    ClipboardBusy, ClipboardPreview, ClipboardWorker, ClipboardRestore,
    RadioEnumeration, BrightnessWorker, CameraCapture, MicMute, RecorderFailure,
    TransferRequest, TransferWorker, TransferMarker, TransferKeyCleanup,
    RecorderFinalizeStart, RecorderFinalize, RecorderSaveDelay, RecorderShutdownWait, CameraFrameWait,
    CameraShutdown, CameraShutdownWait, TransferStart, DdcEnumerate, DdcRead, DdcWrite,
    DdcRelease, DdcShutdownWait
};
enum class Domain { Win32, HResult, Http, Internal };
void log(Event event, Domain domain, std::uint32_t code) noexcept;
void elapsed(Event event, Domain domain, std::uint32_t code,
             std::chrono::steady_clock::time_point start, std::chrono::milliseconds threshold) noexcept;
}

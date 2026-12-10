#include "ui_motion.h"
#include "work_area_layout.h"
#include "device_lifecycle.h"
#include "ui_pixels.h"
#include "diagnostics.h"
#include <windows.h>
#include <ole2.h>
#include <shellapi.h>
#include <d2d1.h>
#include <dwrite.h>
#include <windowsx.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cwchar>
#include <string_view>
#include <utility>

#include "media.h"
#include "shelf.h"
#include "dock.h"
#include "palette.h"
#include "volume.h"
#include "clipboard.h"
#include "widgets.h"
#include "phone_share.h"
#include "controls.h"
#include "lyrics.h"
#include "lyrics_view.h"
#include "notch_tabs.h"
#include "controller_session.h"
#include "tray_icon.h"
#include "launcher.h"
#include "recorder.h"
#include "call_devices.h"
#include "settings.h"
#include "glass.h"
#include "glass_backdrop.h"
#include "desktop_clock.h"
#include "game_strip.h"

namespace {
using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;

constexpr wchar_t windowClass[] = L"IslandOverlay.Window";
constexpr LONG_PTR passiveStyle = WS_EX_LAYERED | WS_EX_TOPMOST |
                                  WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
constexpr UINT_PTR animationTimer = 1;
constexpr UINT_PTR progressTimer = 2;
constexpr UINT_PTR dropHoverTimer = 3;
constexpr UINT_PTR compactMediaTimer = 4;
constexpr UINT_PTR widgetsTimer = 6;
constexpr UINT_PTR focusTimer = 7;
constexpr UINT_PTR phoneShareTimer = 8;
constexpr UINT_PTR widgetDragTimer = 9;
constexpr UINT_PTR brightnessTimer = 10;
constexpr UINT_PTR captureTimer = 11;
constexpr UINT_PTR meterTimer = 12;
constexpr UINT_PTR desktopClockTimer = 13;
constexpr UINT_PTR glassTimer = 14;
constexpr UINT_PTR gameStripTimer = 15;
constexpr UINT_PTR renderRetryTimer = 16;
constexpr UINT_PTR phoneCopyTimer = 17;
constexpr UINT_PTR clockOrderTimer = 18;
constexpr UINT_PTR clockOrderFallbackTimer = 19;
constexpr UINT_PTR recorderSaveTimer = 20;
constexpr UINT_PTR phoneReceiptTimer = 21;
constexpr UINT_PTR trayIconRetryTimer = 22;
constexpr UINT_PTR controllerPairTimer = 23;
constexpr UINT phoneShareLifetime = 5 * 60 * 1000;
constexpr UINT redrawMessage = WM_APP;
constexpr UINT openViewMessage = WM_APP + 13;
constexpr UINT layoutMessage = WM_APP + 1;
constexpr UINT mediaMessage = WM_APP + 2;
constexpr UINT volumeMessage = WM_APP + 3;
constexpr UINT controlsMessage = WM_APP + 6;
constexpr UINT lyricsMessage = WM_APP + 7;
constexpr UINT recorderMessage = WM_APP + 8;
constexpr UINT cameraMessage = WM_APP + 9;
constexpr UINT appearanceMessage = WM_APP + 10;
constexpr UINT raiseIslandMessage = WM_APP + 4;
constexpr UINT clockOrderMessage = WM_APP + 40;
constexpr UINT trayIconMessage = WM_APP + 41;
constexpr UINT appIconResource = 101;
constexpr wchar_t desktopClockClass[] = L"NotchDock.DesktopClock";
constexpr UINT redrawDesktopMessage = WM_APP + 5;
constexpr int expandedWidth = 460;
constexpr int expandedHeight = 174;
constexpr int phoneWidth = 228;
constexpr int phoneHeight = 466;
constexpr int phoneInactiveHeight = 256;
constexpr int lyricsWidth = 226;
constexpr int lyricsHeight = 248;
constexpr int cameraWidth = 208;
constexpr int cameraHeight = 177;
constexpr float phoneLeft = expandedWidth + 8;
constexpr float phoneRight = expandedWidth + phoneWidth - 1;

constexpr auto previousButton = D2D1_RECT_F{301, 72, 340, 112};
constexpr auto toggleButton = D2D1_RECT_F{345, 72, 392, 112};
constexpr auto nextButton = D2D1_RECT_F{397, 72, 436, 112};
constexpr auto seekArea = D2D1_RECT_F{28, 132, 432, 150};
constexpr auto muteButton = D2D1_RECT_F{159, 150, 183, 170};
constexpr auto volumeBar = D2D1_RECT_F{188, 150, 296, 170};
constexpr auto mediaTab = D2D1_RECT_F{84, 4, 114, 38};
constexpr auto shelfTab = D2D1_RECT_F{118, 4, 148, 38};
constexpr auto clipboardTab = D2D1_RECT_F{152, 4, 182, 38};
constexpr auto widgetsTab = D2D1_RECT_F{186, 4, 216, 38};
constexpr auto controlsTab = D2D1_RECT_F{220, 4, 250, 38};
constexpr auto launcherTab = D2D1_RECT_F{254, 4, 284, 38};
constexpr auto callTab = D2D1_RECT_F{288, 4, 318, 38};
constexpr auto controllerTab = D2D1_RECT_F{322, 4, 352, 38};
constexpr auto settingsButton = D2D1_RECT_F{357, 4, 387, 38};
constexpr auto microphoneMute = D2D1_RECT_F{39, 48, 126, 135};
constexpr auto outputPick = D2D1_RECT_F{151, 45, 430, 79};
constexpr auto inputPick = D2D1_RECT_F{151, 84, 430, 118};
constexpr auto cameraPick = D2D1_RECT_F{151, 123, 333, 157};
constexpr auto cameraToggle = D2D1_RECT_F{338, 123, 430, 157};
constexpr auto cameraClose = D2D1_RECT_F{632, 8, 658, 29};
constexpr auto chooserBack = D2D1_RECT_F{373, 42, 429, 63};
constexpr auto chooserPrevious = D2D1_RECT_F{310, 42, 337, 63};
constexpr auto chooserNext = D2D1_RECT_F{341, 42, 368, 63};
constexpr size_t chooserSlots = 4;
constexpr D2D1_RECT_F deviceChoice(size_t index) {
    const float y = 65.0f + 23.0f * static_cast<float>(index);
    return {28, y, 432, y + 20};
}
constexpr D2D1_RECT_F captureButtons[]{{28, 45, 157, 83}, {165, 45, 294, 83}, {302, 45, 432, 83}};
constexpr auto recordingFile = D2D1_RECT_F{302, 7, 432, 33};
constexpr D2D1_RECT_F launcherSlot(size_t index) {
    const float x = 28.0f + 68.0f * static_cast<float>(index);
    return {x, 94, x + 60, 164};
}
constexpr auto brightnessControl = D2D1_RECT_F{28, 43, 85, 139};
constexpr auto soundControl = D2D1_RECT_F{91, 43, 148, 139};
constexpr auto muteControl = D2D1_RECT_F{155, 93, 290, 139};
constexpr auto batteryControl = D2D1_RECT_F{297, 93, 432, 139};
constexpr auto wifiControl = D2D1_RECT_F{155, 43, 290, 88};
constexpr auto bluetoothControl = D2D1_RECT_F{297, 43, 432, 88};
struct PlanTile { D2D1_RECT_F box; std::wstring_view title; };
constexpr PlanTile planTiles[]{
    {{28, 145, 160, 165}, L"Energiesparen"},
    {{164, 145, 296, 165}, L"Ausbalanciert"},
    {{300, 145, 432, 165}, L"H\u00F6chstleistung"}
};
constexpr auto focusToggle = D2D1_RECT_F{311, 74, 365, 94};
constexpr auto focusReset = D2D1_RECT_F{370, 74, 422, 94};
constexpr D2D1_RECT_F widgetCards[]{{28, 42, 224, 99}, {236, 42, 432, 99},
                                   {28, 106, 224, 163}, {236, 106, 432, 163}};
constexpr auto closeWidget = D2D1_RECT_F{175, 3, 192, 20};
constexpr auto clipboardBack = D2D1_RECT_F{326, 42, 350, 64};
constexpr auto clipboardForward = D2D1_RECT_F{354, 42, 378, 64};
constexpr auto clipboardClear = D2D1_RECT_F{383, 42, 432, 64};
constexpr size_t clipboardSlots = 3;
using ClipKind = ClipboardHistory::Kind;
struct ClipboardFilter { ClipKind kind; D2D1_RECT_F box; std::wstring_view title; };
constexpr ClipboardFilter clipboardFilters[]{
    {ClipKind::All, {28, 42, 72, 64}, L"Alle"}, {ClipKind::Text, {76, 42, 123, 64}, L"Text"},
    {ClipKind::Link, {127, 42, 173, 64}, L"Links"}, {ClipKind::Image, {177, 42, 229, 64}, L"Bilder"},
    {ClipKind::Files, {233, 42, 294, 64}, L"Dateien"}
};

constexpr D2D1_RECT_F clipboardCard(size_t slot) {
    const float x = 28 + 137.0f * static_cast<float>(slot);
    return {x, 73, x + 130, 153};
}
constexpr auto clearShelf = D2D1_RECT_F{405, 41, 430, 65};
constexpr auto sendPhone = D2D1_RECT_F{203, 41, 331, 65};
constexpr auto startControllerButton = D2D1_RECT_F{28, 102, 207, 135};
constexpr float phoneContentLeft = phoneLeft + 16, phoneContentRight = phoneRight - 16;
constexpr float phoneCenter = (phoneContentLeft + phoneContentRight) / 2;
constexpr auto finishPhone = D2D1_RECT_F{phoneContentLeft, 416, phoneContentRight, 448};
constexpr auto finishInactivePhone = D2D1_RECT_F{phoneContentLeft, 206, phoneContentRight, 238};
constexpr auto openPhoneFolder = D2D1_RECT_F{phoneContentLeft, 378, phoneContentRight, 410};
constexpr auto openInactivePhoneFolder = D2D1_RECT_F{phoneContentLeft, 168, phoneContentRight, 200};
constexpr auto approvePhone = D2D1_RECT_F{phoneContentLeft, 331, phoneCenter - 4, 362};
constexpr auto declinePhone = D2D1_RECT_F{phoneCenter + 4, 331, phoneContentRight, 362};
constexpr auto copyPhone = D2D1_RECT_F{phoneContentLeft, 211, phoneContentRight, 243};
constexpr auto networkSettingsPhone = D2D1_RECT_F{phoneContentLeft, 84, phoneContentRight, 115};
constexpr auto allowPublicPhone = D2D1_RECT_F{phoneContentLeft, 123, phoneContentRight, 154};
enum class PhoneAction { Finish, Copy, Approve, Decline, NetworkSettings, AllowPublic, OpenFolder };
enum class PhoneCopy { None, Copied, Failed, FolderFailed };
constexpr D2D1_RECT_F phoneButtons[]{finishPhone, copyPhone, approvePhone, declinePhone, networkSettingsPhone, allowPublicPhone, openPhoneFolder};
D2D1_RECT_F phoneButton(const PhoneShare& share, int index) {
    if (!share.active() && index == static_cast<int>(PhoneAction::OpenFolder)) return openInactivePhoneFolder;
    return index == static_cast<int>(PhoneAction::Finish) && !share.active()
        ? finishInactivePhone : phoneButtons[index];
}
bool phoneActionAvailable(const PhoneShare& share, PhoneAction action) {
    switch (action) {
    case PhoneAction::Finish: return true;
    case PhoneAction::OpenFolder: return !share.controllerMode();
    case PhoneAction::Copy: return share.active();
    case PhoneAction::Approve:
    case PhoneAction::Decline: return share.approval() != PhoneShare::Approval::None;
    case PhoneAction::NetworkSettings: return share.publicBlocked();
    case PhoneAction::AllowPublic: return share.asksPublicPermission();
    }
    return false;
}
constexpr auto closePhone = D2D1_RECT_F{phoneContentRight - 26, 13, phoneContentRight, 39};
constexpr auto lyricsButton = D2D1_RECT_F{392, 7, 444, 32};
constexpr auto retryLyrics = D2D1_RECT_F{456, 139, 572, 164};
constexpr auto olderFiles = D2D1_RECT_F{346, 41, 371, 65};
constexpr auto newerFiles = D2D1_RECT_F{375, 41, 400, 65};
constexpr size_t shelfSlots = 5;
constexpr float controlsY = (toggleButton.top + toggleButton.bottom) / 2.0f;

constexpr float centerX(D2D1_RECT_F box) { return (box.left + box.right) / 2.0f; }
constexpr D2D1_RECT_F fileCard(size_t slot) {
    const float x = 28.0f + 82.0f * static_cast<float>(slot);
    return {x, 69, x + 74, 160};
}
constexpr D2D1_RECT_F removeFile(size_t slot) {
    const auto box = fileCard(slot);
    return {box.right - 17, box.top, box.right, box.top + 17};
}

float panelRadius(float height, float scale, double expansion) {
    return std::lerp(height / 2 - 1, 24 * scale, static_cast<float>(expansion));
}

bool contains(D2D1_RECT_F area, float x, float y) {
    return x >= area.left && x < area.right && y >= area.top && y < area.bottom;
}

void report(const wchar_t* operation, DWORD code, bool dialog = false,
            diagnostics::Event event = diagnostics::Event::WindowOperation) {
    wchar_t message[256]{};
    std::swprintf(message, 256, L"%ls (code %lu / 0x%08lX%ls)\n",
                  operation, code, code, code ? L"" : L", no error code provided");
    diagnostics::log(event, (code & 0x80000000u) ? diagnostics::Domain::HResult : diagnostics::Domain::Win32, code);
    OutputDebugStringW(message);
    if (dialog) MessageBoxW(nullptr, message, L"NotchDock", MB_OK | MB_ICONERROR);
}

bool writeWindowLong(HWND window, int index, LONG_PTR value, const wchar_t* operation) {
    SetLastError(ERROR_SUCCESS);
    if (SetWindowLongPtrW(window, index, value) != 0) return true;
    const DWORD error = GetLastError();
    if (!error) return true; // A previous value of zero is valid.
    report(operation, error);
    return false;
}

bool requestForeground(HWND target, const wchar_t* operation) {
    SetLastError(ERROR_SUCCESS);
    const BOOL result = SetForegroundWindow(target);
    const DWORD error = GetLastError();
    // SetForegroundWindow does not guarantee a last-error code on refusal.
    const bool confirmed = GetForegroundWindow() == target;
    if (!result || !confirmed) report(operation, error);
    return confirmed;
}

struct ComApartment {
    const HRESULT result = OleInitialize(nullptr);
    ~ComApartment() { if (SUCCEEDED(result)) OleUninitialize(); }
};

class Surface {
public:
    Surface() = default;
    Surface(const Surface&) = delete;
    Surface& operator=(const Surface&) = delete;
    ~Surface() { reset(); }
    DWORD errorCode() const { return drawError; }
    void discardRenderResources() { reset(); }
    bool lyricsAnimating(Clock::time_point now) const {
        return lyricView.animating(now);
    }
    void finishLyricsAnimation() { lyricView.finish(); }

    bool refreshGlass(unsigned dpi) {
        if (!liveGlass.update(glassBounds, dpi)) return false;
        liveGlassBrush.Reset();
        return true;
    }

    void stopGlass() {
        liveGlass.clear();
        liveGlassBrush.Reset();
    }

    bool initialize() {
        return SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
                                          factory.GetAddressOf())) &&
               SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                                          CLSCTX_INPROC_SERVER,
                                          IID_PPV_ARGS(wic.GetAddressOf()))) &&
               SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                   reinterpret_cast<IUnknown**>(textFactory.GetAddressOf()))) &&
               makeFormat(15.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, titleFormat) &&
               makeFormat(21.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, trackFormat) &&
               makeFormat(14.0f, DWRITE_FONT_WEIGHT_NORMAL, artistFormat) &&
               makeFormat(11.0f, DWRITE_FONT_WEIGHT_NORMAL, detailFormat) &&
               makeFormat(11.0f, DWRITE_FONT_WEIGHT_NORMAL, phoneFormat) &&
               SUCCEEDED(phoneFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_CHARACTER)) &&
               makeFormat(12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, phoneActionFormat) &&
               makeFormat(23.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, phonePinFormat, L"Consolas") &&
               makeFormat(13.0f, DWRITE_FONT_WEIGHT_MEDIUM, lyricFormat) &&
               SUCCEEDED(lyricFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP)) &&
               makeFormat(9.0f, DWRITE_FONT_WEIGHT_NORMAL, lyricSourceFormat) &&
               makeNotchOutline(expandedWidth, expandedHeight, 14, 16, 32, expandedOutline) &&
               makeNotchOutline(expandedWidth + lyricsWidth, lyricsHeight, 14, 16, 32, lyricsOutline) &&
               makeNotchOutline(156, 32, 7, 9, 13, compactOutline) &&
               makeTriangle(centerX(previousButton) + 1, -1, previousIcon) &&
               makeTriangle(centerX(toggleButton) + 1, 1, playIcon) &&
               makeTriangle(centerX(nextButton) - 1, 1, nextIcon);
    }

    bool draw(HWND window, POINT position, SIZE size, SIZE capacity, bool focused,
              const Media& media, double expansion, float scale, std::optional<double> scrub,
              const std::array<float, 3>& hover, float contentOpacity, const FileShelf& shelf, size_t firstFile,
              bool shelfOpen, bool incoming, const Volume& volume, const ClipboardHistory& history,
              bool clipboardOpen, ClipKind filter, size_t firstClip, std::wstring_view clipStatus,
              bool widgetsOpen, const Widgets& widgets, const PhoneShare& phoneShare, bool phonePanel, int phoneFocus,
              PhoneCopy phoneCopy, bool phoneReceipt, bool controllerOpen, const PhoneShare& controller,
              bool controlsOpen, const Controls& controls, std::optional<float> brightnessPreview,
              bool lyricsOpen, const Lyrics& lyrics, bool launcherOpen, const Launcher& launcher,
              ScreenRecorder::Status recording, bool callOpen, const CallDevices& call,
              std::optional<CallDevices::Kind> chooser, size_t firstDevice, bool cameraOpen,
              const Appearance& appearance) {
        if (!lyricsOpen || expansion != 1.0) {
            lyricView.reset();
        }
        drawError = ERROR_GEN_FAILURE;
        if (capacity.cx > width || capacity.cy > height) {
            if (!allocate({std::max(capacity.cx, width), std::max(capacity.cy, height)})) {
                reset();
                return false;
            }
        }

        const float right = static_cast<float>(size.cx) - 1.0f;
        const float bottom = static_cast<float>(size.cy) - 1.0f;
        const float radius = panelRadius(static_cast<float>(size.cy), scale, expansion);
        const bool phoneRail = phonePanel && !incoming && expansion == 1.0;
        const auto pill = D2D1::RoundedRect(D2D1::RectF(1, 1,
            phoneRail ? std::min(right, expandedWidth * scale - 1) : right,
            phoneRail ? std::min(bottom, expandedHeight * scale - 1) : bottom), radius, radius);
        target->BeginDraw();
        target->PushAxisAlignedClip({0, 0, static_cast<float>(size.cx), static_cast<float>(size.cy)},
                                    D2D1_ANTIALIAS_MODE_ALIASED);
        target->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        const auto border = focused ? appearance.accentColor() :
            incoming ? palette::secondary : appearance.edgeColor();
        if (!cameraOpen) {
            cameraImage.reset();
            cameraBitmap.Reset();
        }
        const bool showMusic = !shelfOpen && !incoming && !clipboardOpen && !widgetsOpen && !controllerOpen &&
            !controlsOpen && !launcherOpen && !callOpen;
        const unsigned background = appearance.backgroundColor();
        auto* backdrop = expansion == 1.0 && showMusic &&
            appearance.musicBackground == Appearance::MusicBackground::Album
            ? albumBackdrop(background, media.cover()) : nullptr;
        brush->SetColor(D2D1::ColorF(background));
        const bool fullLyrics = lyricsOpen && size.cx == std::lround((expandedWidth + lyricsWidth) * scale) &&
            size.cy == std::lround(lyricsHeight * scale);
        const bool musicRail = showMusic && size.cx > std::lround(expandedWidth * scale);
        const auto outline = appearance.shape == Appearance::Shape::Notch ?
            fullLyrics && expansion == 1.0 ? lyricsOutline.Get() :
            expansion == 1.0 && !musicRail ? expandedOutline.Get() :
            expansion == 0.0 ? compactOutline.Get() : nullptr
            : nullptr;
        const bool glass = appearance.surface == Appearance::Surface::Glass;
        glassBounds = {position.x, position.y, position.x + size.cx, position.y + size.cy};
        const float units = outline ? scale : 1.0f;
        const auto dpi = GetDpiForWindow(window);
        auto* live = glass && liveGlass.matches(glassBounds, dpi)
            ? liveGlassBackground(size.cx / units, size.cy / units) : nullptr;
        // The compact capture cannot cover the expanded surface. Use a dark base until
        // the worker has captured these exact bounds, or while capture is unavailable.
        const bool glassBase = glass && expansion > 0 && !live;
        const bool darkGlass = live || glassBase;
        auto* panelBrush = glass ? glassBackground(background, right / units, bottom / units, darkGlass)
                                 : brush.Get();
        auto* rim = glass ? glassRim(right / units, bottom / units, darkGlass) : brush.Get();
        auto* base = live ? live : glassBase ? brush.Get() : nullptr;
        const float rimWidth = glass ? glass::liquid.rimWidth : 1.0f;
        const auto drawPhoneSurface = [&](float factor) {
            if (!phoneRail || right <= (phoneLeft + 16) * scale) return;
            const auto card = D2D1::RoundedRect(
                {phoneLeft * factor, 5 * factor, right / units, bottom / units}, 19 * factor, 19 * factor);
            if (live) {
                drawGlassShadow([&](float stroke) { target->DrawRoundedRectangle(card, brush.Get(), stroke / units); });
            }
            brush->SetColor(D2D1::ColorF(background));
            if (base) target->FillRoundedRectangle(card, base);
            target->FillRoundedRectangle(card, panelBrush);
            brush->SetColor(D2D1::ColorF(appearance.edgeColor()));
            target->DrawRoundedRectangle(card, rim, rimWidth / units);
        };
        if (backdrop) backdrop->SetOpacity(glass ? 0.16f : 1.0f);
        if (outline) {
            target->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
            if (live) drawGlassShadow([&](float stroke) { target->DrawGeometry(outline, brush.Get(), stroke / scale); });
            if (base) target->FillGeometry(outline, base);
            target->FillGeometry(outline, panelBrush);
            if (backdrop) {
                sizeAlbumBackdrop(1.0f);
                target->FillGeometry(outline, backdrop);
            }
            brush->SetColor(D2D1::ColorF(border));
            target->DrawGeometry(outline, focused ? brush.Get() : rim, rimWidth / scale);
            drawPhoneSurface(1);
        } else {
            if (live) {
                drawGlassShadow([&](float stroke) { target->DrawRoundedRectangle(pill, brush.Get(), stroke); });
            }
            if (base) target->FillRoundedRectangle(pill, base);
            target->FillRoundedRectangle(pill, panelBrush);
            if (backdrop) {
                sizeAlbumBackdrop(scale);
                target->PushAxisAlignedClip(D2D1::RectF(0, 0, expandedWidth * scale, expandedHeight * scale),
                    D2D1_ANTIALIAS_MODE_ALIASED);
                target->FillRoundedRectangle(pill, backdrop);
                target->PopAxisAlignedClip();
            }
            brush->SetColor(D2D1::ColorF(border));
            target->DrawRoundedRectangle(pill, focused ? brush.Get() : rim, rimWidth);
            drawPhoneSurface(scale);
        }
        target->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
        const bool fadeContent = contentOpacity < 1.0f &&
            (contentLayer || SUCCEEDED(target->CreateLayer(nullptr, contentLayer.GetAddressOf())));
        if (fadeContent) {
            auto layer = D2D1::LayerParameters();
            layer.opacity = contentOpacity;
            target->PushLayer(layer, contentLayer.Get());
        }
        if (expansion == 1.0 && (shelfOpen || incoming)) {
            drawShelf(shelf, firstFile, incoming);
            if (phoneRail && right >= (phoneRight - 1) * scale) drawPhoneShare(phoneShare, phoneFocus, scale, phoneCopy);
        } else if (expansion == 1.0 && controllerOpen) {
            text(L"Controller", trackFormat.Get(), {28, 47, 430, 76}, palette::foreground);
            if (controller.active()) {
                const auto status = controller.displayStatus();
                text(status.kind == PhoneShare::DisplayStatus::Kind::Pin ? L"Warte auf Kopplung" : status.text,
                     artistFormat.Get(), {28, 79, 430, 99}, palette::foreground);
                label(startControllerButton, controller.controllerOnline() ? L"Trennen" : L"Kopplung abbrechen", true, true);
                if (phoneRail && right >= (phoneRight - 1) * scale) drawPhoneShare(controller, phoneFocus, scale, phoneCopy);
            } else {
                text(controller.error().empty() ? std::wstring_view(L"Nicht verbunden") : std::wstring_view(controller.error()),
                     artistFormat.Get(), {28, 79, 430, 99}, palette::secondary);
                label(startControllerButton, L"Controller koppeln", true, true);
            }
        } else if (expansion == 1.0 && clipboardOpen) {
            drawClipboard(history, filter, firstClip, clipStatus);
        } else if (expansion == 1.0 && widgetsOpen) {
            drawWidgets(widgets);
        } else if (expansion == 1.0 && controlsOpen) {
            drawControls(controls, volume, brightnessPreview);
        } else if (expansion == 1.0 && launcherOpen) {
            drawLauncher(launcher, recording, scale);
        } else if (expansion == 1.0 && callOpen) {
            if (chooser) drawDeviceChooser(call, *chooser, firstDevice);
            else drawCall(call, cameraOpen);
            if (cameraOpen) drawCamera(call);
        } else {
            drawMedia(media, expansion, scrub, hover, appearance);
            if (expansion == 1.0) {
                if (volume.available()) drawVolume(volume);
                if (media.available() || lyricsOpen) label(lyricsButton, L"Songtext", true, lyricsOpen);
                if (lyricsOpen) drawLyrics(lyrics, media, scrub);
            }
        }
        if (fadeContent) target->PopLayer();
        if (expansion == 1.0) {
            drawTabs(shelfOpen || incoming, clipboardOpen && !incoming, widgetsOpen && !incoming,
                     controlsOpen && !incoming, launcherOpen && !incoming, callOpen && !incoming,
                     controllerOpen && !incoming, glass);
            if (phoneReceipt) text(L"Empfangen", detailFormat.Get(), {19, 13, 83, 33}, palette::foreground);
        } else if (expansion == 0.0 && phoneReceipt &&
                   recording != ScreenRecorder::Status::Starting && recording != ScreenRecorder::Status::Recording) {
            text(L"Empfangen", detailFormat.Get(), {49, 9, 112, 25}, palette::foreground);
        }
        if (recording == ScreenRecorder::Status::Starting || recording == ScreenRecorder::Status::Recording) {
            if (expansion == 0.0) {
                brush->SetColor(D2D1::ColorF(0xF15A5A));
                target->FillEllipse(D2D1::Ellipse({62, 16}, 3, 3), brush.Get());
                text(L"REC", detailFormat.Get(), {70, 9, 104, 25}, palette::foreground);
            } else if (expansion == 1.0 && !launcherOpen && !incoming) {
                brush->SetColor(D2D1::ColorF(0xF15A5A));
                target->FillEllipse(D2D1::Ellipse({309, 20}, 3, 3), brush.Get());
                text(L"REC", detailFormat.Get(), {316, 13, 350, 30}, palette::foreground);
            }
        }
        target->SetTransform(D2D1::Matrix3x2F::Identity());
        target->PopAxisAlignedClip();
        return present(window, position, size);
    }

    bool drawDesktopWidget(HWND window, POINT position, UINT dpi, size_t index, const Widgets& widgets) {
        const SIZE size{MulDiv(196, dpi, 96), MulDiv(57, dpi, 96)};
        if (size.cx != width || size.cy != height) {
            if (!allocate(size)) { reset(); return false; }
        }
        const float scale = static_cast<float>(dpi) / 96.0f;
        const auto card = widgetCards[index];
        target->BeginDraw();
        target->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        target->SetTransform(D2D1::Matrix3x2F::Translation(-card.left, -card.top) *
                             D2D1::Matrix3x2F::Scale(scale, scale));
        drawWidgets(widgets);
        target->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
        label(closeWidget, L"\u00D7", true);
        target->SetTransform(D2D1::Matrix3x2F::Identity());
        return present(window, position, size);
    }

    bool drawDesktopClock(HWND window, POINT position, UINT dpi, const SYSTEMTIME& now) {
        const SIZE size{MulDiv(desktop_clock::width, dpi, 96), MulDiv(desktop_clock::height, dpi, 96)};
        if ((width != size.cx || height != size.cy) && !allocate(size)) {
            reset();
            return false;
        }
        if (!desktop_clock::draw(*factory.Get(), *textFactory.Get(), *target.Get(), *brush.Get(), dpi, now)) return false;
        return present(window, position, size);
    }

    bool containsNotch(float x, float y, bool expanded) const {
        BOOL inside{};
        const auto& outline = expanded ? expandedOutline : compactOutline;
        return SUCCEEDED(outline->FillContainsPoint({x, y}, nullptr, &inside)) && inside;
    }

private:
    bool present(HWND window, POINT position, SIZE size) {
        const HRESULT endResult = target->EndDraw();
        if (FAILED(endResult)) {
            drawError = static_cast<DWORD>(endResult);
            reset();
            return false;
        }

        WICRect region{0, 0, static_cast<INT>(size.cx), static_cast<INT>(size.cy)};
        const HRESULT copyResult = bitmap->CopyPixels(&region, static_cast<UINT>(width * 4),
            static_cast<UINT>(width * height * 4), pixels);
        if (FAILED(copyResult)) {
            drawError = static_cast<DWORD>(copyResult);
            return false;
        }
        POINT source{};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        SetLastError(ERROR_SUCCESS);
        if (UpdateLayeredWindow(window, nullptr, &position, &size, dc,
                                &source, 0, &blend, ULW_ALPHA)) return true;
        drawError = GetLastError();
        return false;
    }

    bool makeNotchOutline(float widthDip, float heightDip, float shoulder, float shoulderDepth,
                          float corner, ComPtr<ID2D1PathGeometry>& outline) {
        const float right = widthDip - 1;
        const float bottom = heightDip - 1;
        const float leftWall = 1 + shoulder;
        const float rightWall = right - shoulder;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(factory->CreatePathGeometry(outline.GetAddressOf())) ||
            FAILED(outline->Open(sink.GetAddressOf()))) return false;
        sink->BeginFigure({1, 0}, D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine({right, 0});
        sink->AddBezier(D2D1::BezierSegment(
            {right - shoulder / 2, 0}, {rightWall, shoulderDepth / 3}, {rightWall, shoulderDepth}));
        sink->AddLine({rightWall, bottom - corner});
        sink->AddBezier(D2D1::BezierSegment(
            {rightWall, bottom - corner * 0.375f}, {rightWall - corner * 0.375f, bottom},
            {rightWall - corner, bottom}));
        sink->AddLine({leftWall + corner, bottom});
        sink->AddBezier(D2D1::BezierSegment(
            {leftWall + corner * 0.375f, bottom}, {leftWall, bottom - corner * 0.375f},
            {leftWall, bottom - corner}));
        sink->AddLine({leftWall, shoulderDepth});
        sink->AddBezier(D2D1::BezierSegment(
            {leftWall, shoulderDepth / 3}, {1 + shoulder / 2, 0}, {1, 0}));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        return SUCCEEDED(sink->Close());
    }

    ID2D1Brush* liveGlassBackground(float panelWidth, float panelHeight) {
        if (liveGlass.image().empty()) return nullptr;
        if (!liveGlassBrush) {
            ComPtr<ID2D1Bitmap> sample;
            const auto properties = D2D1::BitmapProperties(
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
            if (FAILED(target->CreateBitmap(D2D1::SizeU(liveGlass.columns(), liveGlass.rows()), liveGlass.image().data(),
                liveGlass.columns() * sizeof(unsigned), properties, sample.GetAddressOf())) ||
                FAILED(target->CreateBitmapBrush(sample.Get(), D2D1::BitmapBrushProperties(),
                    liveGlassBrush.GetAddressOf()))) return nullptr;
        }
        liveGlassBrush->SetTransform(D2D1::Matrix3x2F::Scale(panelWidth / liveGlass.columns(),
            panelHeight / liveGlass.rows()));
        return liveGlassBrush.Get();
    }

    template <typename Draw>
    void drawGlassShadow(Draw draw) {
        constexpr int passes = 3;
        const auto color = brush->GetColor();
        for (int i = passes; i > 0; --i) {
            const float distance = static_cast<float>(i) / passes;
            brush->SetColor(D2D1::ColorF(0, glass::liquid.shadowOpacity * (1.0f - distance / 2) / passes));
            draw(2 * glass::liquid.shadowRadius * distance);
        }
        brush->SetColor(color);
    }

    ID2D1Brush* glassBackground(unsigned color, float panelWidth, float panelHeight, bool live) {
        if (!glassBrush || glassColor != color || live != glassBrushLive) {
            glassBrush.Reset();
            glassColor = color;
            glassBrushLive = live;
            glass::Stop colors[5];
            glass::surfaceStops(color, colors, live);
            D2D1_GRADIENT_STOP stops[5];
            for (size_t i = 0; i < ARRAYSIZE(stops); ++i)
                stops[i] = {colors[i].position, D2D1::ColorF(colors[i].color, colors[i].opacity)};
            ComPtr<ID2D1GradientStopCollection> collection;
            if (SUCCEEDED(target->CreateGradientStopCollection(stops, ARRAYSIZE(stops),
                collection.GetAddressOf()))) {
                target->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {0, panelHeight}),
                    collection.Get(), glassBrush.GetAddressOf());
            }
        }
        if (!glassBrush) return brush.Get();
        glassBrush->SetEndPoint({panelWidth * (live ? glass::liquid.surfaceAngle : glass::fallbackSurfaceAngle),
                                 panelHeight});
        return glassBrush.Get();
    }

    ID2D1Brush* glassRim(float panelWidth, float panelHeight, bool live) {
        if (!rimBrush || live != glassRimLive) {
            rimBrush.Reset();
            glassRimLive = live;
            D2D1_GRADIENT_STOP stops[ARRAYSIZE(glass::rimStops)];
            for (size_t i = 0; i < ARRAYSIZE(stops); ++i) {
                const auto& stop = glass::edgeStops(live)[i];
                stops[i] = {stop.position, D2D1::ColorF(stop.color, stop.opacity)};
            }
            ComPtr<ID2D1GradientStopCollection> collection;
            if (SUCCEEDED(target->CreateGradientStopCollection(stops, ARRAYSIZE(stops),
                collection.GetAddressOf()))) {
                target->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {1, 1}),
                    collection.Get(), rimBrush.GetAddressOf());
            }
        }
        if (!rimBrush) return brush.Get();
        rimBrush->SetEndPoint({panelWidth * (live ? glass::liquid.rimAngle : glass::fallbackRimAngle),
                               panelHeight});
        return rimBrush.Get();
    }

    static constexpr int albumWidth = 40;
    static constexpr int albumHeight = 24;

    void sizeAlbumBackdrop(float scale) {
        albumBrush->SetTransform(D2D1::Matrix3x2F::Scale(
            expandedWidth * scale / albumWidth, expandedHeight * scale / albumHeight));
    }

    ID2D1BitmapBrush* albumBackdrop(unsigned base, const std::shared_ptr<const Media::Cover>& cover) {
        if (albumSource == cover && albumBase == base) return albumBrush.Get();
        albumBrush.Reset();
        albumSource = cover;
        albumBase = base;
        if (!cover || !cover->width || !cover->height ||
            cover->pixels.size() < static_cast<size_t>(cover->width) * cover->height * 4) return nullptr;

        std::array<std::array<unsigned, 3>, albumWidth * albumHeight> samples{};
        for (int y = 0; y < albumHeight; ++y) {
            const unsigned top = y * cover->height / albumHeight;
            const unsigned bottom = std::max(top + 1, (y + 1) * cover->height / albumHeight);
            for (int x = 0; x < albumWidth; ++x) {
                const unsigned left = x * cover->width / albumWidth;
                const unsigned right = std::max(left + 1, (x + 1) * cover->width / albumWidth);
                auto& sample = samples[y * albumWidth + x];
                for (unsigned row = top; row < bottom; ++row) {
                    for (unsigned col = left; col < right; ++col) {
                        const auto* pixel = cover->pixels.data() +
                            (static_cast<size_t>(row) * cover->width + col) * 4;
                        for (unsigned c = 0; c < 3; ++c) sample[c] += pixel[c];
                    }
                }
                for (auto& channel : sample) channel /= (bottom - top) * (right - left);
            }
        }

        // Blur the cover more across the panel than down it, preserving horizontal bands.
        std::array<UINT32, albumWidth * albumHeight> backdropPixels{};
        for (int y = 0; y < albumHeight; ++y) {
            for (int x = 0; x < albumWidth; ++x) {
                std::array<unsigned, 3> totals{};
                unsigned weightSum{};
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -7; dx <= 7; ++dx) {
                        const unsigned weight = (8 - std::abs(dx)) * (2 - std::abs(dy));
                        const auto& sample = samples[std::clamp(y + dy, 0, albumHeight - 1) * albumWidth +
                            std::clamp(x + dx, 0, albumWidth - 1)];
                        for (unsigned c = 0; c < 3; ++c) totals[c] += weight * sample[c];
                        weightSum += weight;
                    }
                }
                UINT32 color = 0xFF000000;
                for (unsigned c = 0; c < 3; ++c) {
                    const unsigned shift = 8 * c;
                    const unsigned channel = (38 * totals[c] / weightSum + 25 * ((base >> shift) & 255)) / 100;
                    color |= channel << shift;
                }
                backdropPixels[y * albumWidth + x] = color;
            }
        }
        ComPtr<ID2D1Bitmap> backdropBitmap;
        const auto properties = D2D1::BitmapProperties(
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        if (SUCCEEDED(target->CreateBitmap(D2D1::SizeU(albumWidth, albumHeight), backdropPixels.data(),
            albumWidth * sizeof(UINT32), properties, backdropBitmap.GetAddressOf()))) {
            target->CreateBitmapBrush(backdropBitmap.Get(), D2D1::BitmapBrushProperties(),
                albumBrush.GetAddressOf());
        }
        return albumBrush.Get();
    }

    bool makeFormat(float size, DWRITE_FONT_WEIGHT weight, ComPtr<IDWriteTextFormat>& format,
                    PCWSTR family = L"Segoe UI") {
        if (FAILED(textFactory->CreateTextFormat(family, nullptr, weight,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"",
            format.GetAddressOf()))) return false;
        ComPtr<IDWriteInlineObject> sign;
        const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        return SUCCEEDED(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP)) &&
               SUCCEEDED(textFactory->CreateEllipsisTrimmingSign(format.Get(), sign.GetAddressOf())) &&
               SUCCEEDED(format->SetTrimming(&trimming, sign.Get()));
    }

    void text(std::wstring_view value, IDWriteTextFormat* format, D2D1_RECT_F box, UINT32 color) {
        brush->SetColor(D2D1::ColorF(color));
        target->DrawText(value.data(), static_cast<UINT32>(value.size()), format, ui_pixels::Grid(target.Get()).origin(box), brush.Get(),
                         D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    bool makeTriangle(float x, float direction, ComPtr<ID2D1PathGeometry>& geometry) {
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(factory->CreatePathGeometry(geometry.GetAddressOf())) ||
            FAILED(geometry->Open(sink.GetAddressOf()))) return false;
        sink->BeginFigure(D2D1::Point2F(x - 4 * direction, controlsY - 5),
                          D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(D2D1::Point2F(x + 5 * direction, controlsY));
        sink->AddLine(D2D1::Point2F(x - 4 * direction, controlsY + 5));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        return SUCCEEDED(sink->Close());
    }

    void skipButton(D2D1_RECT_F box, ID2D1PathGeometry* triangle, float direction,
                    bool enabled, float hover) {
        const float x = centerX(box);
        if (enabled && hover > 0) {
            brush->SetColor(D2D1::ColorF(palette::hover, hover));
            target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, controlsY), 17, 17), brush.Get());
        }
        brush->SetColor(D2D1::ColorF(enabled ? palette::foreground : palette::muted));
        target->FillGeometry(triangle, brush.Get());
        const float bar = x + 6 * direction;
        ui_pixels::fill(target.Get(), D2D1::RectF(bar - 1, controlsY - 5, bar + 1, controlsY + 5),
                              brush.Get());
    }

    void playButton(bool playing, bool enabled, float hover, bool glass) {
        const float x = centerX(toggleButton);
        if (glass) {
            const auto button = D2D1::RoundedRect({x - 19, controlsY - 19, x + 19, controlsY + 19}, 12, 12);
            brush->SetColor(D2D1::ColorF(0xFFFFFF, enabled ? std::lerp(0.22f, 0.38f, hover) : 0.10f));
            target->FillRoundedRectangle(button, brush.Get());
            brush->SetColor(D2D1::ColorF(0xFFFFFF, 0.24f));
            target->DrawRoundedRectangle(button, brush.Get());
            brush->SetColor(D2D1::ColorF(enabled ? palette::foreground : palette::secondary));
        } else {
            brush->SetColor(D2D1::ColorF(enabled ? mixColor(palette::foreground, 0xFFFFFF, static_cast<unsigned>(hover * 100)) : palette::track));
            target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, controlsY), 19, 19), brush.Get());
            brush->SetColor(D2D1::ColorF(enabled ? palette::background : palette::raised));
        }
        if (playing) {
            ui_pixels::fill(target.Get(), D2D1::RectF(x - 4, controlsY - 5, x - 1, controlsY + 5),
                                  brush.Get());
            ui_pixels::fill(target.Get(), D2D1::RectF(x + 1, controlsY - 5, x + 4, controlsY + 5),
                                  brush.Get());
        } else {
            target->FillGeometry(playIcon.Get(), brush.Get());
        }
    }

    void label(D2D1_RECT_F box, std::wstring_view value, bool enabled, bool primary = false) {
        brush->SetColor(D2D1::ColorF(primary ? palette::foreground : palette::hover));
        const float radius = primary ? (box.bottom - box.top) / 2 : 5;
        target->FillRoundedRectangle(D2D1::RoundedRect(box, radius, radius), brush.Get());
        detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        detailFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        text(value, detailFormat.Get(), box, primary ? palette::background :
             enabled ? palette::foreground : palette::muted);
        detailFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    void drawTabs(bool shelfSelected, bool clipboardSelected, bool widgetsSelected, bool controlsSelected,
                  bool launcherSelected, bool callSelected, bool controllerSelected, bool glass) {
        const unsigned inactive = glass ? 0xDADADA : palette::muted;
        const auto selected = shelfSelected ? shelfTab : clipboardSelected ? clipboardTab :
            widgetsSelected ? widgetsTab : controlsSelected ? controlsTab :
            launcherSelected ? launcherTab : callSelected ? callTab : controllerSelected ? controllerTab : mediaTab;
        const float pad = centerX(controllerTab);
        brush->SetColor(D2D1::ColorF(controllerSelected ? palette::foreground : inactive));
        target->DrawRoundedRectangle(D2D1::RoundedRect({pad - 8, 14, pad + 8, 26}, 3, 3), brush.Get(), 1.4f);
        ui_pixels::line(target.Get(), {pad - 3, 22}, {pad + 3, 22}, brush.Get(), 1.1f);
        brush->SetColor(D2D1::ColorF(selected.left == mediaTab.left ? palette::foreground : inactive));
        const float note = centerX(mediaTab);
        ui_pixels::line(target.Get(), {note - 3, 25}, {note - 3, 18}, brush.Get(), 1.5f);
        ui_pixels::line(target.Get(), {note - 3, 18}, {note + 6, 15}, brush.Get(), 1.5f);
        ui_pixels::line(target.Get(), {note + 6, 15}, {note + 6, 23}, brush.Get(), 1.5f);
        target->FillEllipse(D2D1::Ellipse({note - 5, 25}, 2.7f, 1.9f), brush.Get());
        target->FillEllipse(D2D1::Ellipse({note + 4, 23}, 2.7f, 1.9f), brush.Get());
        brush->SetColor(D2D1::ColorF(shelfSelected ? palette::foreground : inactive));
        const float folder = centerX(shelfTab);
        target->DrawRoundedRectangle(D2D1::RoundedRect(
            D2D1::RectF(folder - 8, 18, folder + 8, 27), 2, 2), brush.Get(), 1.5f);
        ui_pixels::line(target.Get(), {folder - 7, 18}, {folder - 7, 16}, brush.Get(), 1.5f);
        ui_pixels::line(target.Get(), {folder - 7, 16}, {folder - 2, 16}, brush.Get(), 1.5f);
        ui_pixels::line(target.Get(), {folder - 2, 16}, {folder, 18}, brush.Get(), 1.5f);
        const float clip = centerX(clipboardTab);
        brush->SetColor(D2D1::ColorF(clipboardSelected ? palette::foreground : inactive));
        target->DrawRoundedRectangle(D2D1::RoundedRect(
            D2D1::RectF(clip - 6, 15, clip + 6, 28), 2, 2), brush.Get(), 1.4f);
        target->DrawRoundedRectangle(D2D1::RoundedRect(
            D2D1::RectF(clip - 3, 13, clip + 3, 17), 1, 1), brush.Get(), 1.4f);
        const float grid = centerX(widgetsTab);
        brush->SetColor(D2D1::ColorF(widgetsSelected ? palette::foreground : inactive));
        for (const float y : {15.0f, 22.0f}) {
            for (const float x : {grid - 6, grid + 1}) {
                target->DrawRectangle(D2D1::RectF(x, y, x + 5, y + 5), brush.Get(), 1.25f);
            }
        }
        brush->SetColor(D2D1::ColorF(controlsSelected ? palette::foreground : inactive));
        const float sliders = centerX(controlsTab);
        for (int i = 0; i < 3; ++i) {
            const float y = 16 + 5.0f * static_cast<float>(i);
            const float x = sliders + (i == 1 ? 2.5f : -2.5f);
            ui_pixels::line(target.Get(), {sliders - 7, y}, {sliders + 7, y}, brush.Get(), 1.25f);
            ui_pixels::fill(target.Get(), {x - 1, y - 2, x + 1, y + 2}, brush.Get());
        }
        brush->SetColor(D2D1::ColorF(launcherSelected ? palette::foreground : inactive));
        const float launcher = centerX(launcherTab);
        for (const float y : {17.0f, 23.0f}) {
            for (const float offset : {-6.0f, 0.0f, 6.0f}) {
                target->FillEllipse(D2D1::Ellipse({launcher + offset, y}, 1.45f, 1.45f), brush.Get());
            }
        }
        brush->SetColor(D2D1::ColorF(callSelected ? palette::foreground : inactive));
        const float headset = centerX(callTab);
        D2D1_POINT_2F last{headset - 7, 21};
        for (int segment = 1; segment <= 12; ++segment) {
            const float angle = segment * (3.14159265f / 12);
            const D2D1_POINT_2F point{headset - 7 * std::cos(angle), 21 - 8 * std::sin(angle)};
            ui_pixels::line(target.Get(), last, point, brush.Get(), 1.35f);
            last = point;
        }
        target->DrawRoundedRectangle(D2D1::RoundedRect({headset - 8, 21, headset - 4, 27}, 1, 1),
                                     brush.Get());
        target->DrawRoundedRectangle(D2D1::RoundedRect({headset + 4, 21, headset + 8, 27}, 1, 1),
                                     brush.Get());
        brush->SetColor(D2D1::ColorF(palette::border));
        ui_pixels::line(target.Get(), {324, 12}, {324, 28}, brush.Get(), 1.0f);
        brush->SetColor(D2D1::ColorF(glass ? 0xE3E3E3 : palette::secondary));
        const float gear = centerX(settingsButton);
        target->DrawEllipse(D2D1::Ellipse({gear, 20}, 5.4f, 5.4f), brush.Get(), 1.35f);
        target->DrawEllipse(D2D1::Ellipse({gear, 20}, 2.0f, 2.0f), brush.Get(), 1.2f);
        for (int tooth = 0; tooth < 8; ++tooth) {
            const float angle = static_cast<float>(tooth) * 0.78539816f;
            const float dx = std::cos(angle);
            const float dy = std::sin(angle);
            ui_pixels::line(target.Get(), {gear + 5.5f * dx, 20 + 5.5f * dy},
                {gear + 7.7f * dx, 20 + 7.7f * dy}, brush.Get(), 1.7f);
        }
        brush->SetColor(D2D1::ColorF(palette::foreground));
        const float x = centerX(selected);
        ui_pixels::fill(target.Get(), D2D1::RectF(x - 1.5f, 31, x + 1.5f, 34), brush.Get());
    }

    ID2D1Bitmap* launcherIcon(size_t index, const std::wstring& path, int size) {
        auto& cached = launcherIcons[index];
        if (cached.path != path || cached.size != size) {
            cached = {};
            cached.path = path;
            cached.size = size;
            ComPtr<IWICBitmap> original;
            if (Launcher::icon(path, size, wic.Get(), original.GetAddressOf())) {
                ComPtr<IWICFormatConverter> converter;
                if (SUCCEEDED(wic->CreateFormatConverter(converter.GetAddressOf())) &&
                    SUCCEEDED(converter->Initialize(original.Get(), GUID_WICPixelFormat32bppPBGRA,
                        WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
                    cached.source = converter;
                }
            }
        }
        if (cached.source && !cached.bitmap) {
            target->CreateBitmapFromWicBitmap(cached.source.Get(), cached.bitmap.GetAddressOf());
        }
        return cached.bitmap.Get();
    }

    void drawLauncher(const Launcher& launcher, ScreenRecorder::Status recording, float scale) {
        using Status = ScreenRecorder::Status;
        constexpr std::wstring_view captions[]{L"Screenshot", L"Snip", L"Record"};
        if (recording == Status::Saved) label(recordingFile, L"Aufnahmeordner \u2197", true);
        if (recording == Status::Failed) {
            text(L"Aufnahme fehlgeschlagen", detailFormat.Get(), recordingFile, palette::secondary);
        }
        if (recording == Status::Incomplete)
            label(recordingFile, L"Teilaufnahme \u2197", true);
        if (recording == Status::SlowSaving)
            text(L"Speichern dauert l\u00E4nger", detailFormat.Get(), recordingFile, palette::secondary);
        for (size_t i = 0; i < ARRAYSIZE(captureButtons); ++i) {
            const auto box = captureButtons[i];
            brush->SetColor(D2D1::ColorF(palette::raised));
            target->FillRoundedRectangle(D2D1::RoundedRect(box, 12, 12), brush.Get());
            const std::wstring_view caption = i != 2 ? captions[i] :
                recording == Status::Recording || recording == Status::Starting ? L"Stopp" :
                recording == Status::Saving || recording == Status::SlowSaving ? L"Speichert \u2026" : captions[i];
            text(caption, artistFormat.Get(), {box.left + 39, 55, box.right - 10, 76},
                 palette::foreground);
            const float x = box.left + 23;
            constexpr float y = 64;
            brush->SetColor(D2D1::ColorF(i == 2 ? 0xF15A5A : palette::foreground));
            if (i == 0) {
                target->DrawRoundedRectangle(D2D1::RoundedRect({x - 7, y - 4, x + 7, y + 5},
                                             1.5f, 1.5f), brush.Get(), 1.2f);
                target->DrawEllipse(D2D1::Ellipse({x, y + 0.5f}, 2.7f, 2.7f), brush.Get(), 1.1f);
                ui_pixels::line(target.Get(), {x - 3, y - 6}, {x + 2, y - 6}, brush.Get(), 1.25f);
            } else if (i == 1) {
                target->DrawEllipse(D2D1::Ellipse({x - 4, y - 4}, 2.5f, 2.5f), brush.Get(), 1.2f);
                target->DrawEllipse(D2D1::Ellipse({x - 4, y + 4}, 2.5f, 2.5f), brush.Get(), 1.2f);
                ui_pixels::line(target.Get(), {x - 2, y - 2}, {x + 6, y + 5}, brush.Get(), 1.2f);
                ui_pixels::line(target.Get(), {x - 2, y + 2}, {x + 6, y - 5}, brush.Get(), 1.2f);
            } else if (recording == Status::Recording || recording == Status::Starting) {
                ui_pixels::fill(target.Get(), {x - 4, y - 4, x + 4, y + 4}, brush.Get());
            } else {
                target->FillEllipse(D2D1::Ellipse({x, y}, 5, 5), brush.Get());
            }
        }
        detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        for (size_t i = 0; i < Launcher::count; ++i) {
            const auto box = launcherSlot(i);
            const auto& slot = launcher.at(i);
            const bool empty = slot.target.empty();
            const auto iconBox = D2D1::RoundedRect({box.left + 8, 96, box.right - 8, 140}, 10, 10);
            brush->SetColor(D2D1::ColorF(empty ? palette::border : palette::selected));
            if (empty) {
                target->DrawRoundedRectangle(iconBox, brush.Get());
                const float x = centerX(box);
                brush->SetColor(D2D1::ColorF(palette::secondary));
                ui_pixels::line(target.Get(), {x - 5, 118}, {x + 5, 118}, brush.Get(), 1.4f);
                ui_pixels::line(target.Get(), {x, 113}, {x, 123}, brush.Get(), 1.4f);
            } else {
                target->FillRoundedRectangle(iconBox, brush.Get());
                const float x = centerX(box);
                if (auto* icon = launcherIcon(i, slot.target, static_cast<int>(std::lround(32 * scale)))) {
                    const auto image = icon->GetPixelSize();
                    const float fit = 32.0f / static_cast<float>(std::max(image.width, image.height));
                    const float w = static_cast<float>(image.width) * fit;
                    const float h = static_cast<float>(image.height) * fit;
                    const float left = std::round((x - w / 2) * scale) / scale;
                    const float top = std::round((118 - h / 2) * scale) / scale;
                    ui_pixels::image(target.Get(), icon, {left, top, left + w, top + h});
                } else {
                    brush->SetColor(D2D1::ColorF(palette::secondary));
                    target->DrawRoundedRectangle(D2D1::RoundedRect({x - 9, 111, x + 9, 125}, 2, 2),
                                                 brush.Get(), 1.3f);
                    ui_pixels::line(target.Get(), {x - 8, 115}, {x + 8, 115}, brush.Get(), 1.1f);
                }
            }
            text(empty ? L"Hinzuf\u00FCgen" : std::wstring_view(slot.name), detailFormat.Get(),
                 {box.left, 145, box.right, 163}, palette::secondary);
        }
        detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    void drawCall(const CallDevices& call, bool cameraOpen) {
        const bool muted = call.muted();
        const bool available = call.canMute();
        const auto circle = D2D1::Ellipse({centerX(microphoneMute), 91}, 42, 42);
        brush->SetColor(D2D1::ColorF(muted && available ? 0xDD3333 : palette::selected));
        target->FillEllipse(circle, brush.Get());
        brush->SetColor(D2D1::ColorF(available ? palette::foreground : palette::muted));
        const float x = circle.point.x;
        target->DrawRoundedRectangle(D2D1::RoundedRect({x - 5, 75, x + 5, 94}, 5, 5),
                                     brush.Get(), 2.0f);
        ui_pixels::line(target.Get(), {x - 10, 90}, {x - 10, 95}, brush.Get(), 2.0f);
        ui_pixels::line(target.Get(), {x + 10, 90}, {x + 10, 95}, brush.Get(), 2.0f);
        ui_pixels::line(target.Get(), {x - 10, 95}, {x - 6, 101}, brush.Get(), 2.0f);
        ui_pixels::line(target.Get(), {x + 10, 95}, {x + 6, 101}, brush.Get(), 2.0f);
        ui_pixels::line(target.Get(), {x - 6, 101}, {x + 6, 101}, brush.Get(), 2.0f);
        ui_pixels::line(target.Get(), {x, 101}, {x, 108}, brush.Get(), 2.0f);
        if (muted && available) ui_pixels::line(target.Get(), {x - 15, 77}, {x + 15, 106}, brush.Get(), 2.4f);
        detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        text(!available ? L"Kein Mikrofon" : muted ? L"Mikrofon stumm" : L"Mikrofon an",
             detailFormat.Get(), {28, 140, 138, 161}, palette::foreground);
        detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

        const auto audioRow = [&](D2D1_RECT_F box, CallDevices::Kind kind, std::wstring_view heading) {
            const auto* device = call.selected(kind);
            brush->SetColor(D2D1::ColorF(palette::raised));
            target->FillRoundedRectangle(D2D1::RoundedRect(box, 8, 8), brush.Get());
            const float peak = call.peak(kind);
            const float db = peak > 0 ? 20.0f * std::log10(peak) : -120.0f;
            const float portion = std::clamp((db + 60) / 60, 0.0f, 1.0f);
            if (portion > 0) {
                target->PushAxisAlignedClip({box.left, box.top, std::lerp(box.left, box.right, portion),
                                            box.bottom}, D2D1_ANTIALIAS_MODE_ALIASED);
                brush->SetColor(D2D1::ColorF(palette::selected));
                target->FillRoundedRectangle(D2D1::RoundedRect(box, 8, 8), brush.Get());
                target->PopAxisAlignedClip();
                brush->SetColor(D2D1::ColorF(palette::foreground));
                ui_pixels::fill(target.Get(), {box.left + 7, box.bottom - 4,
                    std::lerp(box.left + 7, box.right - 7, portion), box.bottom - 2}, brush.Get());
            }
            text(heading, detailFormat.Get(), {box.left + 10, box.top + 2, box.right - 20, box.top + 17},
                 palette::secondary);
            text(device ? std::wstring_view(device->name) : L"Kein Ger\u00E4t", detailFormat.Get(),
                 {box.left + 10, box.top + 15, box.right - 20, box.bottom - 4}, palette::foreground);
            text(L"\u2304", detailFormat.Get(), {box.right - 14, box.top + 8, box.right - 3, box.bottom},
                 palette::secondary);
        };
        audioRow(outputPick, CallDevices::Kind::Output, L"Lautsprecher");
        audioRow(inputPick, CallDevices::Kind::Input, L"Mikrofon");
        const auto* camera = call.selected(CallDevices::Kind::Camera);
        label(cameraPick, camera ? std::wstring_view(camera->name) : L"Keine Kamera", camera != nullptr);
        label(cameraToggle, cameraOpen ? L"Beenden" : L"Vorschau", camera != nullptr, cameraOpen);
    }

    void drawDeviceChooser(const CallDevices& call, CallDevices::Kind kind, size_t first) {
        const auto& devices = call.list(kind);
        const auto selected = call.selected(kind);
        const auto caption = kind == CallDevices::Kind::Input ? L"Mikrofon ausw\u00E4hlen" :
            kind == CallDevices::Kind::Output ? L"Lautsprecher ausw\u00E4hlen" : L"Kamera ausw\u00E4hlen";
        text(caption, titleFormat.Get(), {28, 43, 300, 62}, palette::foreground);
        label(chooserBack, L"Zur\u00FCck", true);
        if (devices.size() > chooserSlots) {
            label(chooserPrevious, L"\u2039", first > 0);
            label(chooserNext, L"\u203A", first + chooserSlots < devices.size());
        }
        if (devices.empty()) {
            text(L"Kein Ger\u00E4t verf\u00FCgbar", artistFormat.Get(), {28, 77, 430, 109},
                 palette::secondary);
        }
        for (size_t i = 0; i < chooserSlots && first + i < devices.size(); ++i) {
            const auto& device = devices[first + i];
            const auto box = deviceChoice(i);
            brush->SetColor(D2D1::ColorF(&device == selected ? palette::selected : palette::raised));
            target->FillRoundedRectangle(D2D1::RoundedRect(box, 5, 5), brush.Get());
            text(device.name, detailFormat.Get(), {box.left + 8, box.top + 2, box.right - 30, box.bottom},
                 palette::foreground);
            if (&device == selected) text(L"\u2713", detailFormat.Get(), {box.right - 22, box.top + 2,
                box.right - 4, box.bottom}, palette::foreground);
        }
    }

    void drawCamera(const CallDevices& call) {
        const auto panel = D2D1::RoundedRect({444, 5, expandedWidth + cameraWidth - 1.0f,
            cameraHeight - 1.0f}, 12, 12);
        brush->SetColor(D2D1::ColorF(palette::background));
        target->FillRoundedRectangle(panel, brush.Get());
        brush->SetColor(D2D1::ColorF(palette::border));
        target->DrawRoundedRectangle(panel, brush.Get());
        text(L"Kameravorschau", titleFormat.Get(), {454, 10, 631, 32}, palette::foreground);
        label(cameraClose, L"\u00D7", true);
        const auto snapshot = call.frame();
        if (snapshot != cameraImage) {
            cameraImage = snapshot;
            cameraBitmap.Reset();
            if (snapshot) {
                const auto props = D2D1::BitmapProperties(
                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
                target->CreateBitmap(D2D1::SizeU(snapshot->width, snapshot->height), snapshot->pixels.data(),
                    snapshot->width * 4, props, cameraBitmap.GetAddressOf());
            }
        }
        if (cameraBitmap && snapshot) {
            const float frameWidth = static_cast<float>(snapshot->width);
            const float frameHeight = static_cast<float>(snapshot->height);
            const float zoom = std::min(200.0f / frameWidth, 129.0f / frameHeight);
            const float w = frameWidth * zoom / 2;
            const float h = frameHeight * zoom / 2;
            ui_pixels::image(target.Get(), cameraBitmap.Get(), {556 - w, 100 - h, 556 + w, 100 + h});
        } else {
            const bool failed = call.cameraStatus() == CallDevices::CameraStatus::Failed;
            text(failed ? L"Kamera nicht verf\u00FCgbar oder belegt." : L"Kamera wird gestartet \u2026",
                 lyricFormat.Get(), {455, 55, 655, 115}, palette::secondary);
        }
    }

    void drawControls(const Controls& controls, const Volume& volume, std::optional<float> brightnessPreview) {
        const auto tileBackground = [&](D2D1_RECT_F box, unsigned color) {
            brush->SetColor(D2D1::ColorF(color));
            target->FillRoundedRectangle(D2D1::RoundedRect(box, 12, 12), brush.Get());
        };
        const auto slider = [&](D2D1_RECT_F box, std::wstring_view name, std::optional<float> value) {
            tileBackground(box, palette::raised);
            const float filledTop = std::lerp(box.bottom, box.top, value.value_or(0.0f));
            detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            const auto number = value ? std::to_wstring(std::lround(*value * 100)) + L" %" : L"\u2013";
            const auto captions = [&](unsigned color) {
                text(number, detailFormat.Get(), {box.left, 53, box.right, 73}, color);
                text(name, detailFormat.Get(), {box.left, 118, box.right, 136}, color);
            };
            captions(palette::foreground);
            if (filledTop < box.bottom) {
                target->PushAxisAlignedClip({box.left, filledTop, box.right, box.bottom},
                                            D2D1_ANTIALIAS_MODE_ALIASED);
                tileBackground(box, palette::foreground);
                captions(palette::background);
                target->PopAxisAlignedClip();
            }
            detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        };
        slider(brightnessControl, L"Helligkeit",
               brightnessPreview ? brightnessPreview : controls.brightness());
        slider(soundControl, L"Lautst\u00E4rke", volume.available()
            ? std::optional<float>(volume.muted() ? 0.0f : volume.level()) : std::nullopt);

        const auto tile = [&](D2D1_RECT_F box, std::wstring_view title, std::wstring_view detail,
                              bool selected, bool enabled = true) {
            tileBackground(box, selected ? palette::selected : palette::raised);
            text(title, artistFormat.Get(), {box.left + 8, box.top + 5, box.right - 5, box.top + 25},
                 enabled ? palette::foreground : palette::muted);
            text(detail, detailFormat.Get(), {box.left + 8, box.top + 24, box.right - 5, box.bottom},
                 palette::secondary);
        };
        tile(wifiControl, L"WLAN", controls.radioStatus(false), controls.radioOn(false),
             controls.radioAvailable(false));
        tile(bluetoothControl, L"Bluetooth", controls.radioStatus(true), controls.radioOn(true),
             controls.radioAvailable(true));
        tile(muteControl, L"Stumm", volume.available() ? (volume.muted() ? L"Ton aus" : L"Ton an")
            : L"Kein Audioger\u00E4t", volume.available() && volume.muted());
        const bool battery = controls.power.BatteryLifePercent <= 100;
        const auto charge = battery ? std::to_wstring(controls.power.BatteryLifePercent) + L" %" :
            std::wstring(L"Energie");
        const auto source = controls.power.ACLineStatus == 1 ? L"Angeschlossen" :
            battery ? L"Akkubetrieb" : L"Kein Akku";
        tile(batteryControl, charge, source, false);
        for (int index = 0; index < ARRAYSIZE(planTiles); ++index) {
            label(planTiles[index].box, planTiles[index].title, controls.planAvailable(index),
                  controls.planActive(index));
        }
    }

    void drawWidgets(const Widgets& widgets) {
        brush->SetColor(D2D1::ColorF(palette::raised));
        for (const auto card : widgetCards) {
            target->FillRoundedRectangle(D2D1::RoundedRect(card, 11, 11), brush.Get());
        }
        using namespace std::chrono;
        const auto& local = widgets.local;
        const auto day = sys_days{year{local.wYear} / month{local.wMonth} / std::chrono::day{local.wDay}};
        const auto monday = day - days{(local.wDayOfWeek + 6) % 7};
        wchar_t date[70]{};
        GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &local, L"ddd, d. MMM",
                        date, ARRAYSIZE(date), nullptr);
        text(date, titleFormat.Get(), {39, 46, 208, 67}, palette::foreground);
        constexpr wchar_t weekdays[]{L'M', L'D', L'M', L'D', L'F', L'S', L'S'};
        detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        for (int i = 0; i < 7; ++i) {
            const auto dateDay = monday + days{i};
            const float x = 40 + 25.0f * static_cast<float>(i);
            if (dateDay == day) {
                brush->SetColor(D2D1::ColorF(palette::selected));
                target->FillRoundedRectangle(D2D1::RoundedRect({x, 68, x + 22, 94}, 5, 5),
                                             brush.Get());
            }
            text({&weekdays[i], 1}, detailFormat.Get(), {x, 68, x + 22, 82}, palette::secondary);
            text(std::to_wstring(static_cast<unsigned>(year_month_day{dateDay}.day())),
                 detailFormat.Get(), {x, 80, x + 22, 94}, palette::foreground);
        }
        detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

        const auto remaining = widgets.remaining();
        const auto secondsLeft = ceil<seconds>(remaining).count();
        const auto timeLeft = std::to_wstring(secondsLeft / 60) +
            (secondsLeft % 60 < 10 ? L":0" : L":") + std::to_wstring(secondsLeft % 60);
        const auto ring = D2D1::Ellipse({272, 71}, 23, 23);
        brush->SetColor(D2D1::ColorF(palette::border));
        target->DrawEllipse(ring, brush.Get(), 2);
        const auto fraction = duration<double>(remaining).count() /
            duration<double>(Widgets::focusDuration).count();
        const auto angle = static_cast<float>(fraction * 6.283185307);
        brush->SetColor(D2D1::ColorF(palette::foreground));
        target->FillEllipse(D2D1::Ellipse({272 + 23 * std::sin(angle),
                                         71 - 23 * std::cos(angle)}, 2.4f, 2.4f), brush.Get());
        detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        text(timeLeft, detailFormat.Get(), {248, 64, 296, 82}, palette::foreground);
        detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        text(widgets.finished() ? L"Fokus fertig" : L"Fokus", titleFormat.Get(),
             {311, 48, 422, 70}, palette::foreground);
        label(focusToggle, widgets.running() ? L"Pause" : L"Start", true);
        label(focusReset, L"Reset", true);

        wchar_t time[64]{};
        GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &local, nullptr,
                        time, ARRAYSIZE(time));
        text(time, trackFormat.Get(), {39, 112, 214, 138}, palette::foreground);
        const auto localLabel = widgets.battery >= 0
            ? L"Lokalzeit  \u00B7  Akku " + std::to_wstring(widgets.battery) + L" %"
            : std::wstring(L"Lokalzeit");
        text(localLabel, detailFormat.Get(), {39, 140, 214, 156}, palette::secondary);

        const auto metric = [&](float y, std::wstring_view name, int value) {
            text(name, detailFormat.Get(), {247, y - 6, 281, y + 10}, palette::secondary);
            brush->SetColor(D2D1::ColorF(palette::track));
            ui_pixels::fill(target.Get(), {283, y - 1, 381, y + 2}, brush.Get());
            if (value >= 0) {
                brush->SetColor(D2D1::ColorF(palette::foreground));
                ui_pixels::fill(target.Get(), {283, y - 1, 283 + 0.98f * static_cast<float>(value), y + 2},
                                      brush.Get());
            }
            const auto shown = value >= 0 ? std::to_wstring(value) + L" %" : std::wstring(L"\u2013");
            text(shown, detailFormat.Get(), {390, y - 6, 426, y + 10}, palette::foreground);
        };
        metric(123, L"CPU", widgets.cpu);
        metric(146, L"RAM", widgets.memory);
    }

    void drawClipboard(const ClipboardHistory& history, ClipKind filter, size_t first,
                       std::wstring_view status) {
        for (const auto& chip : clipboardFilters) {
            label(chip.box, chip.title, true);
            if (chip.kind == filter) {
                brush->SetColor(D2D1::ColorF(palette::foreground));
                target->FillRoundedRectangle(D2D1::RoundedRect(chip.box, 8, 8), brush.Get());
                detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                detailFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                text(chip.title, detailFormat.Get(), chip.box, palette::background);
                detailFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
                detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            }
        }
        if (!history.entries().empty()) label(clipboardClear, L"Leeren", true);
        const auto count = history.count(filter);
        if (count > clipboardSlots) {
            label(clipboardBack, L"\u2039", first > 0);
            label(clipboardForward, L"\u203A", first + clipboardSlots < count);
        }
        if (!count) {
            text(L"Keine Eintr\u00E4ge", titleFormat.Get(), D2D1::RectF(28, 87, 410, 117), palette::secondary);
        }
        for (size_t slot = 0; slot < clipboardSlots; ++slot) {
            const auto index = history.index(filter, first + slot);
            if (!index) break;
            const auto& item = history.entries()[*index];
            const auto& entry = *item;
            const auto box = clipboardCard(slot);
            brush->SetColor(D2D1::ColorF(palette::raised));
            target->FillRoundedRectangle(D2D1::RoundedRect(box, 10, 10), brush.Get());
            const auto kind = entry.kind == ClipKind::Link ? L"Link" :
                entry.kind == ClipKind::Image ? L"Bild" : entry.kind == ClipKind::Files ? L"Dateien" : L"Text";
            if (!entry.preview.empty()) {
                auto& cached = clipboardBitmaps[slot];
                if (cached.source.lock() != item || !cached.bitmap) {
                    cached.bitmap.Reset();
                    const auto props = D2D1::BitmapProperties(
                        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
                    if (SUCCEEDED(target->CreateBitmap(D2D1::SizeU(entry.width, entry.height), entry.preview.data(),
                        entry.width * 4, props, cached.bitmap.GetAddressOf()))) cached.source = item;
                }
                if (cached.bitmap) {
                    const float zoom = std::min(116.0f / entry.width, 55.0f / entry.height);
                    const float w = entry.width * zoom;
                    const float h = entry.height * zoom;
                    const float x = centerX(box) - w / 2;
                    const float y = 104 - h / 2;
                    ui_pixels::image(target.Get(), cached.bitmap.Get(), D2D1::RectF(x, y, x + w, y + h));
                }
            } else {
                text(kind, detailFormat.Get(), D2D1::RectF(box.left + 9, 79, box.right - 9, 96),
                     palette::secondary);
                text(entry.title, artistFormat.Get(), D2D1::RectF(box.left + 9, 102, box.right - 9, 125),
                     palette::foreground);
            }
            if (!entry.detail.empty()) {
                text(entry.detail, detailFormat.Get(), D2D1::RectF(box.left + 9, 133, box.right - 9, 150),
                     palette::secondary);
            }
        }
        if (!status.empty()) {
            text(status, detailFormat.Get(), D2D1::RectF(44, 155, 410, 171), palette::secondary);
        }
    }

    void drawShelf(const FileShelf& shelf, size_t firstFile, bool incoming) {
        coverBitmap.Reset();
        bitmapSource.reset();
        const auto& files = shelf.entries();
        const auto heading = L"Ablage  \u00B7  " + std::to_wstring(files.size()) +
            (files.size() == 1 ? L" Datei" : L" Dateien");
        text(heading, titleFormat.Get(), D2D1::RectF(28, 42, 310, 66), palette::foreground);
        if (files.size() > shelfSlots) {
            label(olderFiles, L"\u2039", firstFile > 0);
            label(newerFiles, L"\u203A", firstFile + shelfSlots < files.size());
        }
        label(sendPhone, L"Handy-Transfer", true, true);
        {
            brush->SetColor(D2D1::ColorF(palette::background));
            target->DrawRoundedRectangle(D2D1::RoundedRect(
                D2D1::RectF(211, 47, 218, 59), 1.4f, 1.4f), brush.Get(), 1.1f);
            ui_pixels::line(target.Get(), {213, 56.5f}, {216, 56.5f}, brush.Get(), 1.0f);
        }
        if (!files.empty()) {
            brush->SetColor(D2D1::ColorF(palette::secondary));
            const float x = centerX(clearShelf);
            target->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x - 5, 48, x + 5, 59),
                                         1, 1), brush.Get(), 1.2f);
            ui_pixels::line(target.Get(), {x - 7, 48}, {x + 7, 48}, brush.Get(), 1.2f);
            ui_pixels::line(target.Get(), {x - 2, 45.5f}, {x + 2, 45.5f}, brush.Get(), 1.2f);
        }
        if (incoming || files.empty()) {
            brush->SetColor(D2D1::ColorF(incoming ? palette::foreground : palette::border));
            target->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(28, 72, 432, 146),
                                         12, 12), brush.Get());
            detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            detailFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            text(L"Dateien hier ablegen", detailFormat.Get(), D2D1::RectF(28, 72, 432, 146),
                 incoming ? palette::foreground : palette::secondary);
            detailFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
            detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            return;
        }
        for (size_t slot = 0; slot < shelfSlots && firstFile + slot < files.size(); ++slot) {
            const auto& file = files[firstFile + slot];
            const auto box = fileCard(slot);
            drawFileSymbol(file, centerX(box));
            detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            text(file.name, detailFormat.Get(), D2D1::RectF(box.left, 138, box.right, 157),
                 file.valid ? palette::foreground : palette::muted);
            detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            const auto remove = removeFile(slot);
            const float x = centerX(remove);
            const float y = (remove.top + remove.bottom) / 2;
            brush->SetColor(D2D1::ColorF(palette::selected));
            target->FillEllipse(D2D1::Ellipse({x, y}, 8, 8), brush.Get());
            brush->SetColor(D2D1::ColorF(palette::secondary));
            ui_pixels::line(target.Get(), {x - 2.4f, y - 2.4f}, {x + 2.4f, y + 2.4f}, brush.Get(), 1.1f);
            ui_pixels::line(target.Get(), {x - 2.4f, y + 2.4f}, {x + 2.4f, y - 2.4f}, brush.Get(), 1.1f);
        }
    }

    void drawPhoneShare(const PhoneShare& share, int focus, float scale, PhoneCopy copy) {
        const auto centerText = [&](std::wstring_view value, IDWriteTextFormat* format,
                                    D2D1_RECT_F box, unsigned color) {
            format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            text(value, format, box, color);
            format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
            format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        };
        const auto button = [&](D2D1_RECT_F box, std::wstring_view value, bool primary = false) {
            const auto shape = D2D1::RoundedRect(box, 10, 10);
            brush->SetColor(D2D1::ColorF(0xFFFFFF, primary ? 0.96f : 0.085f));
            target->FillRoundedRectangle(shape, brush.Get());
            if (!primary) {
                brush->SetColor(D2D1::ColorF(0xFFFFFF, 0.16f));
                target->DrawRoundedRectangle(shape, brush.Get());
            }
            centerText(value, phoneActionFormat.Get(), box, primary ? 0x141414 : 0xFAFAFA);
        };
        text(share.controllerMode() ? L"Controller" : L"Handy-Transfer", titleFormat.Get(),
             {phoneContentLeft, 16, closePhone.left - 8, 39}, 0xFFFFFF);
        button(closePhone, L"\u00D7");
        if (share.active()) {
            const ui_pixels::Grid grid(target.Get());
            const float module = std::max(1.0f, std::floor(4 * scale)) / scale;
            const float quiet = 4 * module;
            const float size = (PhoneShare::qrSize + 8) * module;
            const float x = grid.x(phoneCenter - size / 2), y = grid.y(48);
            const auto tile = D2D1::RoundedRect({x, y, x + size, y + size}, 11, 11);
            brush->SetColor(D2D1::ColorF(0u, 0.22f));
            target->FillRoundedRectangle(D2D1::RoundedRect({x - 2, y + 2, x + size + 2, y + size + 5}, 13, 13),
                                         brush.Get());
            brush->SetColor(D2D1::ColorF(0xFFFFFF));
            target->FillRoundedRectangle(tile, brush.Get());
            const auto previous = target->GetAntialiasMode();
            target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
            brush->SetColor(D2D1::ColorF(0u));
            for (int row = 0; row < PhoneShare::qrSize; ++row) {
                for (int column = 0; column < PhoneShare::qrSize; ++column) {
                    if (!share.code()[row * PhoneShare::qrSize + column]) continue;
                    const float left = x + quiet + static_cast<float>(column) * module;
                    const float top = y + quiet + static_cast<float>(row) * module;
                    target->FillRectangle({left, top, left + module, top + module}, brush.Get());
                }
            }
            target->SetAntialiasMode(previous);
            button(copyPhone, copy == PhoneCopy::Copied ? L"Link kopiert" :
                   copy == PhoneCopy::Failed ? L"Kopieren fehlgeschlagen" : L"Link kopieren");
            centerText(L"SHA-256 \u00B7 Erste 12 Hex-Zeichen", detailFormat.Get(),
                       {phoneContentLeft, 250, phoneContentRight, 268}, 0xD4D4D4);
            centerText(share.fingerprint(), phoneActionFormat.Get(),
                       {phoneContentLeft, 268, phoneContentRight, 286}, 0xFFFFFF);
            const auto approval = share.approval();
            if (approval != PhoneShare::Approval::None) {
                const bool remember = approval == PhoneShare::Approval::Remember;
                const auto title = approval == PhoneShare::Approval::Strict ? share.peerLabel() :
                    std::wstring(remember ? L"Gekoppeltes Ger\u00E4t merken?" : L"Bekanntes Ger\u00E4t zulassen?");
                centerText(title, phoneFormat.Get(), {phoneContentLeft, 294, phoneContentRight, 325}, 0xFFFFFF);
                button(approvePhone, share.controllerMode() ? L"PC steuern" : remember ? L"Merken" : L"Zulassen");
                button(declinePhone, remember ? L"Nicht merken" : L"Ablehnen");
            } else {
                const auto status = share.displayStatus();
                if (status.kind == PhoneShare::DisplayStatus::Kind::Pin) {
                    centerText(L"Kopplungscode", phoneActionFormat.Get(),
                               {phoneContentLeft, 290, phoneContentRight, 310}, 0xD4D4D4);
                    centerText(status.text, phonePinFormat.Get(),
                               {phoneContentLeft, 310, phoneContentRight, 344}, 0xFFFFFF);
                } else {
                    centerText(status.text, phoneFormat.Get(),
                               {phoneContentLeft, 290, phoneContentRight, 344}, 0xFFFFFF);
                }
                if (share.strict())
                    centerText(L"Strenger Modus", detailFormat.Get(),
                               {phoneContentLeft, 347, phoneContentRight, 364}, 0xD4D4D4);
            }
        } else {
            const auto message = share.publicBlocked() ? std::wstring_view(L"Netzfreigabe gesperrt.") :
                share.error().empty() ? std::wstring_view(L"Freigabe beendet.") : std::wstring_view(share.error());
            text(message, phoneFormat.Get(), {phoneContentLeft, 48, phoneContentRight, 80}, 0xE2E2E2);
            if (share.publicBlocked()) {
                button(networkSettingsPhone, L"Netzwerk-Einstellungen");
                if (share.asksPublicPermission()) button(allowPublicPhone, L"Trotzdem erlauben");
            }
        }
        if (!share.controllerMode())
            button(phoneButton(share, static_cast<int>(PhoneAction::OpenFolder)),
                   copy == PhoneCopy::FolderFailed ? L"Ordner nicht verf\u00FCgbar" : L"Eingangsordner \u00F6ffnen");
        button(phoneButton(share, 0), share.connected() ? L"Trennen" :
               share.active() ? L"Fertig" : share.publicBlocked() ? L"Abbrechen" : L"Zur\u00FCck", true);
        if (focus >= 0 && phoneActionAvailable(share, static_cast<PhoneAction>(focus))) {
            const auto box = phoneButton(share, focus);
            brush->SetColor(D2D1::ColorF(0xFFFFFF));
            target->DrawRoundedRectangle(D2D1::RoundedRect(
                {box.left - 3, box.top - 3, box.right + 3, box.bottom + 3}, 13, 13), brush.Get(), 1.5f);
        }
    }

    void drawLyrics(const Lyrics& lyrics, const Media& media, std::optional<double> scrub) {
        constexpr lyrics_view::Viewport view{462, 19, 659, lyricsHeight - 22.0f};
        constexpr std::wstring_view source = L"LRCLIB";
        brush->SetColor(D2D1::ColorF(0xFFFFFF, 0.28f));
        target->DrawText(source.data(), static_cast<UINT32>(source.size()), lyricSourceFormat.Get(),
            {640, lyricsHeight - 20.0f, 675, lyricsHeight - 7.0f}, brush.Get());
        const auto position = media.progress();
        const auto& lines = lyrics.lines();
        if (lyrics.status() != Lyrics::Status::Ready || !position || lines.empty()) {
            lyricView.reset();
            const auto status = lyrics.status();
            const auto message = status == Lyrics::Status::Loading ? L"Songtext wird gesucht \u2026" :
                status == Lyrics::Status::Retrying ? L"Verbindung unterbrochen. Neuer Versuch folgt." :
                status == Lyrics::Status::Missing ? L"Kein synchronisierter Songtext gefunden." :
                status == Lyrics::Status::Unavailable ? L"Lyrics-Dienst gerade nicht erreichbar." :
                status == Lyrics::Status::Ready ? L"Der Player liefert keine Abspielposition." :
                L"Keine Titeldaten verf\u00FCgbar.";
            text(message, lyricFormat.Get(), {456, 65, 672, 133}, palette::secondary);
            if (status == Lyrics::Status::Unavailable) label(retryLyrics, L"Erneut versuchen", true);
            return;
        }
        const auto now = Clock::now();
        const auto duration = media.durationSeconds();
        const auto frame = lyricView.prepare(lines, {scrub.value_or(*position) * duration, duration,
            media.revision(), scrub.has_value(), media.playing(), media.advancing()},
            view, *textFactory.Get(), *lyricFormat.Get(), now);
        for (const auto& row : frame.rows) {
            const auto renderText = [&](D2D1_POINT_2F origin) {
                target->DrawTextLayout(origin, row.layout.Get(), brush.Get());
            };
            D2D1_MATRIX_3X2_F transform{};
            D2D1_POINT_2F origin{view.left, row.y - row.textTop};
            if (row.scale != 1) {
                target->GetTransform(&transform);
                target->SetTransform(D2D1::Matrix3x2F::Scale(row.scale, row.scale) *
                    D2D1::Matrix3x2F::Translation(view.left, row.y - row.textTop * row.scale) * transform);
                origin = {0, 0};
            }
            if (row.focused) {
                const auto& [length, upcomingOffset, word, emphasis] = frame.words;
                const auto applyWordColors = [&](float dim, float bright, float emerging) {
                    lyricDimBrush->SetOpacity(dim);
                    lyricWordBrush->SetOpacity(emerging);
                    brush->SetColor(D2D1::ColorF(0xFFFFFF, bright));
                    if (upcomingOffset < length)
                        row.layout->SetDrawingEffect(lyricDimBrush.Get(), {upcomingOffset, length - upcomingOffset});
                    if (word) {
                        row.layout->SetDrawingEffect(lyricWordBrush.Get(), {*word, upcomingOffset - *word});
                    }
                };
                constexpr float waiting = 0.55f;
                constexpr float glow = 0.075f;
                applyWordColors(0, glow, glow * emphasis);
                for (const auto offset : {D2D1::Point2F(-1.25f, 0), D2D1::Point2F(1.25f, 0),
                                         D2D1::Point2F(0, -1.25f), D2D1::Point2F(0, 1.25f)}) {
                    renderText({origin.x + offset.x, origin.y + offset.y});
                }
                applyWordColors(waiting, 1, std::lerp(waiting, 1.0f, emphasis));
            } else {
                brush->SetColor(D2D1::ColorF(0xFFFFFF, row.opacity));
            }
            renderText(origin);
            if (row.scale != 1) target->SetTransform(transform);
        }
        if (frame.pulseY) {
            const double elapsed = std::chrono::duration<double>(now.time_since_epoch()).count();
            for (float i : {0.0f, 1.0f, 2.0f}) {
                const float wave = frame.animatePulse ? static_cast<float>(std::cos(elapsed * 3.2 - i * 0.95)) : 0;
                brush->SetColor(D2D1::ColorF(0xFFFFFF, 0.32f + 0.12f * wave));
                const float radius = 2.4f + 0.35f * wave;
                target->FillEllipse(D2D1::Ellipse({view.left + 4 + 11 * i, *frame.pulseY}, radius, radius), brush.Get());
            }
        }
    }

    void drawFileSymbol(const FileShelf::Entry& file, float x) {
        constexpr float y = 103;
        const auto hasType = [&](const wchar_t* type) { return _wcsicmp(file.type.c_str(), type) == 0; };
        const bool picture = file.valid && (hasType(L"png") || hasType(L"jpg") || hasType(L"jpeg") ||
            hasType(L"webp") || hasType(L"gif") || hasType(L"bmp"));
        const bool movie = file.valid && (hasType(L"mp4") || hasType(L"mkv") || hasType(L"mov") ||
            hasType(L"webm") || hasType(L"avi"));
        const bool audio = file.valid && (hasType(L"mp3") || hasType(L"wav") || hasType(L"flac") ||
            hasType(L"m4a") || hasType(L"ogg"));
        if (audio) {
            brush->SetColor(D2D1::ColorF(palette::raised));
            target->FillEllipse(D2D1::Ellipse({x, y}, 28, 28), brush.Get());
            brush->SetColor(D2D1::ColorF(palette::border));
            for (float radius : {12.0f, 18.0f, 22.0f, 26.0f}) {
                target->DrawEllipse(D2D1::Ellipse({x, y}, radius, radius), brush.Get());
            }
            brush->SetColor(D2D1::ColorF(palette::foreground));
            target->FillEllipse(D2D1::Ellipse({x, y}, 8, 8), brush.Get());
            brush->SetColor(D2D1::ColorF(palette::background));
            target->FillEllipse(D2D1::Ellipse({x, y}, 2, 2), brush.Get());
            return;
        }
        brush->SetColor(D2D1::ColorF(picture ? palette::foreground : palette::selected));
        target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x - 28, y - 28, x + 28, y + 28),
                                     6, 6), brush.Get());
        if (picture || movie) {
            brush->SetColor(D2D1::ColorF(palette::track));
            target->FillRoundedRectangle(D2D1::RoundedRect(
                D2D1::RectF(x - 23, y - 21, x + 23, y + 19), 3, 3), brush.Get());
            brush->SetColor(D2D1::ColorF(palette::foreground));
            if (picture) {
                target->FillEllipse(D2D1::Ellipse({x + 10, y - 9}, 4, 4), brush.Get());
                ui_pixels::line(target.Get(), {x - 20, y + 14}, {x - 8, y + 1}, brush.Get(), 2);
                ui_pixels::line(target.Get(), {x - 8, y + 1}, {x + 2, y + 10}, brush.Get(), 2);
                ui_pixels::line(target.Get(), {x + 2, y + 10}, {x + 9, y + 4}, brush.Get(), 2);
                ui_pixels::line(target.Get(), {x + 9, y + 4}, {x + 19, y + 14}, brush.Get(), 2);
            } else {
                for (float offset : {-19.0f, -7.0f, 5.0f, 17.0f}) {
                    ui_pixels::fill(target.Get(), D2D1::RectF(x + offset, y - 25, x + offset + 5, y - 23), brush.Get());
                    ui_pixels::fill(target.Get(), D2D1::RectF(x + offset, y + 21, x + offset + 5, y + 23), brush.Get());
                }
                ui_pixels::line(target.Get(), {x - 4, y - 6}, {x + 6, y}, brush.Get(), 2);
                ui_pixels::line(target.Get(), {x + 6, y}, {x - 4, y + 6}, brush.Get(), 2);
                ui_pixels::line(target.Get(), {x - 4, y + 6}, {x - 4, y - 6}, brush.Get(), 2);
            }
            return;
        }
        brush->SetColor(D2D1::ColorF(palette::secondary));
        const bool archive = hasType(L"zip") || hasType(L"7z") || hasType(L"rar");
        if (archive && file.valid) {
            for (int tooth = 0; tooth < 5; ++tooth) {
                const float left = x + (tooth % 2 ? 0.0f : -4.0f);
                const float top = y - 20 + 4.0f * static_cast<float>(tooth);
                ui_pixels::fill(target.Get(), D2D1::RectF(left, top, left + 4, top + 2), brush.Get());
            }
        } else {
            for (float line : {y - 16, y - 10, y - 4}) {
                ui_pixels::line(target.Get(), {x - 17, line}, {x + 14, line}, brush.Get(), 1.5f);
            }
        }
        std::wstring_view type = file.type;
        if (!file.valid) type = L"Fehlt";
        else if (hasType(L"pdf")) type = L"PDF";
        else if (hasType(L"zip")) type = L"ZIP";
        label(D2D1::RectF(x - 23, y + 4, x + 23, y + 22), type, file.valid);
    }

    void drawMedia(const Media& media, double expansion, std::optional<double> scrub,
                   const std::array<float, 3>& hover, const Appearance& appearance) {
        const auto cover = media.cover();
        if (cover != bitmapSource) {
            coverBitmap.Reset();
            bitmapSource.reset();
            visualizerAccent = cover ? compactCoverAccent(*cover) : std::nullopt;
            if (cover) {
                const auto properties = D2D1::BitmapProperties(
                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                    96, 96);
                if (SUCCEEDED(target->CreateBitmap(D2D1::SizeU(cover->width, cover->height),
                    cover->pixels.data(), cover->width * 4, properties, coverBitmap.GetAddressOf())))
                    bitmapSource = cover;
            }
        }
        if (!media.available()) {
            if (expansion == 1.0) {
                text(L"Keine aktive Wiedergabe", titleFormat.Get(),
                     D2D1::RectF(28, 71, 430, 103), palette::secondary);
            }
            return;
        }
        if (expansion == 0.0) {
            drawCompactMedia(cover, appearance, media.playing());
        } else if (expansion == 1.0) {
            const auto artBox = D2D1::RectF(28, 47, 110, 129);
            brush->SetColor(D2D1::ColorF(palette::selected));
            target->FillRoundedRectangle(D2D1::RoundedRect(artBox, 10, 10), brush.Get());
            if (coverBitmap) {
                const float fit = 78.0f / static_cast<float>(std::max(cover->width, cover->height));
                const float halfW = static_cast<float>(cover->width) * fit / 2.0f;
                const float halfH = static_cast<float>(cover->height) * fit / 2.0f;
                ui_pixels::image(target.Get(), coverBitmap.Get(), D2D1::RectF(
                    69 - halfW, 88 - halfH, 69 + halfW, 88 + halfH));
            } else {
                drawCoverNote({69, 88}, 3.0f);
            }
            text(media.title(), trackFormat.Get(), D2D1::RectF(126, 49, 432, 75), palette::foreground);
            text(media.artist(), artistFormat.Get(), D2D1::RectF(126, 84, 298, 107), palette::secondary);
            using Action = Media::Action;
            skipButton(previousButton, previousIcon.Get(), -1, media.enabled(Action::Previous),
                       hover[0]);
            playButton(media.playing(), media.enabled(Action::Toggle), hover[1],
                       appearance.surface == Appearance::Surface::Glass);
            skipButton(nextButton, nextIcon.Get(), 1, media.enabled(Action::Next),
                       hover[2]);
            if (const auto value = media.progress()) {
                brush->SetColor(D2D1::ColorF(palette::track));
                constexpr float line = (seekArea.top + seekArea.bottom) / 2;
                target->FillRoundedRectangle(D2D1::RoundedRect(
                    D2D1::RectF(seekArea.left, line - 1.5f, seekArea.right, line + 1.5f), 1.5f, 1.5f),
                    brush.Get());
                const double fraction = scrub.value_or(*value);
                const auto right = std::lerp(seekArea.left, seekArea.right, static_cast<float>(fraction));
                brush->SetColor(D2D1::ColorF(palette::foreground));
                ui_pixels::fill(target.Get(), D2D1::RectF(seekArea.left, line - 1.5f, right, line + 1.5f),
                                      brush.Get());
                if (media.enabled(Action::Seek)) {
                    target->FillEllipse(D2D1::Ellipse({right, line}, 3.5f, 3.5f), brush.Get());
                }
                drawTimes(media.durationSeconds(), fraction);
            }
        }
    }

    static std::optional<unsigned> compactCoverAccent(const Media::Cover& cover) {
        std::array<unsigned, 3> totals{};
        unsigned weights{};
        for (size_t i = 0; i + 3 < cover.pixels.size(); i += 4) {
            const auto* pixel = cover.pixels.data() + i;
            const auto high = std::max({pixel[0], pixel[1], pixel[2]});
            const auto low = std::min({pixel[0], pixel[1], pixel[2]});
            if (pixel[3] < 192 || high < 96 || high - low < 32) continue;
            const unsigned weight = high - low;
            for (unsigned c = 0; c < 3; ++c) totals[c] += weight * pixel[c];
            weights += weight;
        }
        if (!weights) return std::nullopt;
        const unsigned color = (totals[2] / weights << 16) |
            (totals[1] / weights << 8) | (totals[0] / weights);
        return mixColor(color, 0xFFFFFF, 40);
    }

    void drawCoverNote(D2D1_POINT_2F center, float scale) {
        brush->SetColor(D2D1::ColorF(palette::foreground));
        const D2D1_POINT_2F stemTop{center.x + scale, center.y - 5 * scale};
        ui_pixels::line(target.Get(), {stemTop.x, center.y + 2 * scale}, stemTop,
                        brush.Get(), 1.4f * scale);
        ui_pixels::line(target.Get(), stemTop, {center.x + 4 * scale, center.y - 4 * scale},
                        brush.Get(), 1.4f * scale);
        target->FillEllipse(D2D1::Ellipse({center.x - scale, center.y + 3 * scale},
                                         2.7f * scale, 1.9f * scale), brush.Get());
    }

    void drawCompactMedia(const std::shared_ptr<const Media::Cover>& cover,
                          const Appearance& appearance, bool playing) {
        const auto frame = D2D1::RoundedRect(D2D1::RectF(12, 5, 34, 27), 5, 5);
        brush->SetColor(D2D1::ColorF(palette::selected));
        target->FillRoundedRectangle(frame, brush.Get());
        if (coverBitmap && cover) {
            const float fit = 20.0f / static_cast<float>(std::max(cover->width, cover->height));
            const float halfW = static_cast<float>(cover->width) * fit / 2;
            const float halfH = static_cast<float>(cover->height) * fit / 2;
            ui_pixels::image(target.Get(), coverBitmap.Get(), D2D1::RectF(23 - halfW, 16 - halfH,
                                                            23 + halfW, 16 + halfH));
        } else {
            drawCoverNote({23, 16}, 1.0f);
        }
        const auto elapsed = playing ?
            std::chrono::duration<double>(Clock::now().time_since_epoch()).count() : 0.0;
        const bool bars = appearance.visualizer == Appearance::Visualizer::Bars;
        brush->SetColor(D2D1::ColorF(visualizerAccent.value_or(appearance.accentColor())));
        constexpr float markWidth = 2.6f;
        constexpr float radius = markWidth / 2;
        for (int column = 0; column < 4; ++column) {
            const float x = 126.0f + 5.5f * static_cast<float>(column);
            if (!playing) {
                if (bars) {
                    target->FillEllipse(D2D1::Ellipse({x, 16}, radius, radius), brush.Get());
                } else {
                    ui_pixels::fill(target.Get(), {x - radius, 21 - markWidth, x + radius, 21}, brush.Get());
                }
                continue;
            }
            const auto wave = static_cast<float>(std::sin(elapsed * (7.0 + column * 0.8) + column * 1.7));
            if (bars) {
                const float halfHeight = 4.2f + 1.5f * wave;
                target->FillRoundedRectangle(D2D1::RoundedRect(
                    {x - radius, 16 - halfHeight, x + radius, 16 + halfHeight},
                    radius, radius), brush.Get());
                continue;
            }
            const int cells = 3 + static_cast<int>(std::round(2 * wave));
            for (int cell = 0; cell < cells; ++cell) {
                const float bottom = 21.0f - 3.2f * static_cast<float>(cell);
                ui_pixels::fill(target.Get(), {x - radius, bottom - markWidth, x + radius, bottom}, brush.Get());
            }
        }
    }

    void drawTimes(double duration, double fraction) {
        const auto durationText = [](double seconds, const wchar_t* prefix) {
            const auto whole = static_cast<long long>(std::floor(seconds));
            std::wstring value = prefix;
            value += std::to_wstring(whole / 60);
            value += whole % 60 < 10 ? L":0" : L":";
            value += std::to_wstring(whole % 60);
            return value;
        };
        text(durationText(duration * fraction, L""), detailFormat.Get(),
             D2D1::RectF(28, 150, 110, 166), palette::secondary);
        detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        text(durationText(duration * (1 - fraction), L"-"), detailFormat.Get(),
             D2D1::RectF(350, 150, 432, 166), palette::secondary);
        detailFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    void drawVolume(const Volume& volume) {
        constexpr float y = 160;
        constexpr float x = 169;
        brush->SetColor(D2D1::ColorF(palette::secondary));
        target->DrawRectangle(D2D1::RectF(x - 5, y - 2, x - 2, y + 2), brush.Get(), 1.2f);
        ui_pixels::line(target.Get(), {x - 2, y - 2}, {x + 2, y - 5}, brush.Get(), 1.2f);
        ui_pixels::line(target.Get(), {x + 2, y - 5}, {x + 2, y + 5}, brush.Get(), 1.2f);
        ui_pixels::line(target.Get(), {x + 2, y + 5}, {x - 2, y + 2}, brush.Get(), 1.2f);
        if (volume.muted()) {
            ui_pixels::line(target.Get(), {x + 5, y - 2}, {x + 9, y + 2}, brush.Get(), 1.2f);
            ui_pixels::line(target.Get(), {x + 5, y + 2}, {x + 9, y - 2}, brush.Get(), 1.2f);
        } else {
            ui_pixels::line(target.Get(), {x + 5, y - 2}, {x + 5, y + 2}, brush.Get(), 1.2f);
            ui_pixels::line(target.Get(), {x + 8, y - 3}, {x + 8, y + 3}, brush.Get(), 1.2f);
        }
        brush->SetColor(D2D1::ColorF(palette::track));
        target->FillRoundedRectangle(D2D1::RoundedRect(
            D2D1::RectF(volumeBar.left, y - 2, volumeBar.right, y + 2), 2, 2), brush.Get());
        if (!volume.muted() && volume.level() > 0) {
            brush->SetColor(D2D1::ColorF(palette::foreground));
            const float edge = std::lerp(volumeBar.left, volumeBar.right, volume.level());
            target->FillRoundedRectangle(D2D1::RoundedRect(
                D2D1::RectF(volumeBar.left, y - 2, edge, y + 2), 2, 2), brush.Get());
        }
    }

    bool allocate(SIZE size) {
        reset();
        width = size.cx;
        height = size.cy;
        if (FAILED(wic->CreateBitmap(static_cast<UINT>(width), static_cast<UINT>(height),
                                     GUID_WICPixelFormat32bppPBGRA,
                                     WICBitmapCacheOnLoad, bitmap.GetAddressOf()))) {
            return false;
        }

        const auto properties = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f, 96.0f);
        if (FAILED(factory->CreateWicBitmapRenderTarget(bitmap.Get(), properties,
                                                       target.GetAddressOf())) ||
            FAILED(target->CreateSolidColorBrush(D2D1::ColorF(palette::background),
                                                 brush.GetAddressOf())) ||
            FAILED(target->CreateSolidColorBrush(D2D1::ColorF(0xFFFFFF), lyricDimBrush.GetAddressOf())) ||
            FAILED(target->CreateSolidColorBrush(D2D1::ColorF(0xFFFFFF), lyricWordBrush.GetAddressOf()))) {
            return false;
        }

        target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        dc = CreateCompatibleDC(nullptr);
        if (!dc) return false;
        void* buffer = nullptr;
        dib = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &buffer, nullptr, 0);
        if (!dib || !buffer) return false;
        pixels = static_cast<BYTE*>(buffer);
        previousBitmap = SelectObject(dc, dib);
        if (previousBitmap && previousBitmap != HGDI_ERROR) return true;
        previousBitmap = nullptr;
        return false;
    }

    void reset() {
        liveGlassBrush.Reset();
        glassBrush.Reset();
        rimBrush.Reset();
        albumBrush.Reset();
        albumSource.reset();
        coverBitmap.Reset();
        bitmapSource.reset();
        cameraBitmap.Reset();
        cameraImage.reset();
        for (auto& icon : launcherIcons) icon.bitmap.Reset();
        for (auto& item : clipboardBitmaps) item = {};
        lyricWordBrush.Reset();
        lyricDimBrush.Reset();
        brush.Reset();
        contentLayer.Reset();
        target.Reset();
        bitmap.Reset();
        if (previousBitmap) SelectObject(dc, previousBitmap);
        if (dib) DeleteObject(dib);
        if (dc) DeleteDC(dc);
        previousBitmap = nullptr;
        dib = nullptr;
        dc = nullptr;
        pixels = nullptr;
        width = height = 0;
    }

    ComPtr<ID2D1Factory> factory;
    ComPtr<ID2D1PathGeometry> previousIcon;
    ComPtr<ID2D1PathGeometry> playIcon;
    ComPtr<ID2D1PathGeometry> nextIcon;
    ComPtr<ID2D1PathGeometry> expandedOutline;
    ComPtr<ID2D1PathGeometry> lyricsOutline;
    ComPtr<ID2D1PathGeometry> compactOutline;
    ComPtr<IDWriteFactory> textFactory;
    ComPtr<IDWriteTextFormat> titleFormat;
    ComPtr<IDWriteTextFormat> trackFormat;
    ComPtr<IDWriteTextFormat> artistFormat;
    ComPtr<IDWriteTextFormat> lyricFormat;
    ComPtr<IDWriteTextFormat> lyricSourceFormat;
    lyrics_view::State lyricView;
    ComPtr<ID2D1SolidColorBrush> lyricDimBrush;
    ComPtr<ID2D1SolidColorBrush> lyricWordBrush;
    ComPtr<IDWriteTextFormat> detailFormat;
    ComPtr<IDWriteTextFormat> phoneFormat;
    ComPtr<IDWriteTextFormat> phoneActionFormat;
    ComPtr<IDWriteTextFormat> phonePinFormat;
    struct ClipboardBitmap {
        std::weak_ptr<const ClipboardHistory::Entry> source;
        ComPtr<ID2D1Bitmap> bitmap;
    };
    ClipboardBitmap clipboardBitmaps[clipboardSlots];
    ComPtr<ID2D1Layer> contentLayer;
    ComPtr<ID2D1Bitmap> coverBitmap;
    ComPtr<ID2D1LinearGradientBrush> glassBrush;
    ComPtr<ID2D1BitmapBrush> liveGlassBrush;
    glass::AsyncBackdrop liveGlass;
    RECT glassBounds{};
    ComPtr<ID2D1LinearGradientBrush> rimBrush;
    bool glassBrushLive{}, glassRimLive{};
    unsigned glassColor{};
    std::optional<unsigned> visualizerAccent;
    ComPtr<ID2D1BitmapBrush> albumBrush;
    std::shared_ptr<const Media::Cover> albumSource;
    unsigned albumBase{};
    ComPtr<ID2D1Bitmap> cameraBitmap;
    std::shared_ptr<const CallDevices::Frame> cameraImage;
    struct LauncherIcon {
        std::wstring path;
        int size{};
        ComPtr<IWICBitmapSource> source;
        ComPtr<ID2D1Bitmap> bitmap;
    };
    LauncherIcon launcherIcons[Launcher::count]{};
    std::shared_ptr<const Media::Cover> bitmapSource;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<ID2D1RenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    HDC dc{};
    HBITMAP dib{};
    HGDIOBJ previousBitmap{};
    BYTE* pixels{};
    LONG width{};
    LONG height{};
    DWORD drawError{};
};

class Island {
    struct DesktopCard {
        Island* island{};
        HWND window{};
        size_t index{};
        POINT position{};
    };
    struct WidgetDrag {
        size_t index{};
        POINT origin{};
        POINT offset{};
        POINT previous{};
        bool fromNotch{};
        bool moved{};
        bool existed{};
    };

public:
    int run(HINSTANCE instance, bool showDock) {
        if (!surface.initialize()) return fail(L"Direct2D/WIC initialization failed.");

        WNDCLASSW definition{};
        definition.hInstance = instance;
        definition.lpfnWndProc = dispatch;
        definition.lpszClassName = windowClass;
        appIcon = LoadIconW(instance, MAKEINTRESOURCEW(appIconResource));
        definition.hIcon = appIcon;
        definition.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        if (!RegisterClassW(&definition)) return fail(L"Window registration failed.");
        WNDCLASSW widgetClass{};
        widgetClass.hInstance = instance;
        widgetClass.lpszClassName = L"IslandOverlay.DesktopWidget";
        widgetClass.lpfnWndProc = desktopDispatch;
        widgetClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        if (!RegisterClassW(&widgetClass)) return fail(L"Widget window registration failed.");
        appInstance = instance;
        launcher.load();
        settings.load();

        const RECT monitor = primaryMonitor();
        anchor = primaryWorkArea();
        const HWND window = CreateWindowExW(static_cast<DWORD>(passiveStyle), windowClass,
            L"NotchDock", WS_POPUP, monitor.left, monitor.top, 1, 1,
            nullptr, nullptr, instance, this);
        if (!window) return fail(L"Window creation failed.");

        dpi = GetDpiForWindow(window);
        if (!render()) {
            DestroyWindow(window);
            report(L"Could not render the overlay", surface.errorCode(), true);
            return 1;
        }
        settings.registerShortcuts(window);
        const auto dropResult = shelf.connect(window,
            [this](POINTL point) { return !draggingOut && overPill(point); },
            [this] { return fullyOpen(); },
            [this](bool over, bool added) { updateDrop(over, added); });
        if (FAILED(dropResult)) {
            DestroyWindow(window);
            report(L"RegisterDragDrop failed", static_cast<DWORD>(dropResult), true);
            return 1;
        }
        ShowWindow(window, SW_SHOWNOACTIVATE);
        taskbarCreatedMessage = RegisterWindowMessageW(L"TaskbarCreated");
        updateTrayIcon();
        foregroundTarget = window;
        foregroundHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
            foregroundChanged, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        raiseIsland();
        media.start(window, mediaMessage);
        clipboardListening = AddClipboardFormatListener(window) != FALSE;
        if (clipboardListening) PostMessageW(window, WM_CLIPBOARDUPDATE, 0, 0);
        if (showDock && !dock.open(instance, window, media)) {
            report(L"Could not open the optional taskbar", GetLastError(), true);
        }
        dock.setAppearance(settings.appearance());
        syncGlassTimer();
        syncGameStrip();
        windowSwitcher.configure(appInstance, settings.appearance().switcherStyle);
        syncDesktopClock();

        MSG message{};
        BOOL result{};
        while ((result = GetMessageW(&message, nullptr, 0, 0)) > 0) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (result == -1) {
            if (IsWindow(window)) DestroyWindow(window);
            return fail(L"The window message loop failed.");
        }
        return static_cast<int>(message.wParam);
    }

private:
    static int fail(const wchar_t* message) {
        MessageBoxW(nullptr, message, L"NotchDock", MB_OK | MB_ICONERROR);
        return 1;
    }

    static HMONITOR primaryDisplay() {
        return MonitorFromPoint(POINT{}, MONITOR_DEFAULTTOPRIMARY);
    }

    static RECT primaryMonitor() {
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(primaryDisplay(), &info)) return info.rcMonitor;
        return {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    }

    static RECT primaryWorkArea() {
        MONITORINFO info{sizeof(info)};
        if (GetMonitorInfoW(primaryDisplay(), &info) && !IsRectEmpty(&info.rcWork)) return info.rcWork;
        return primaryMonitor();
    }

    bool render() {
        const bool showPhone = phonePanel && shelfOpen && !incoming;
        const bool showLyrics = lyricsOpen && mediaExpanded;
        const bool showCamera = cameraOpen && callActive;
        const bool showControllerRail = controllerOpen && controller.active() && !incoming;
        const int railWidth = showPhone || showControllerRail ? phoneWidth : showLyrics ? lyricsWidth : showCamera ? cameraWidth : 0;
        const int targetHeight = showControllerRail ? phoneHeight :
            showPhone ? (phoneShare.active() ? phoneHeight : phoneInactiveHeight) : showLyrics ? lyricsHeight :
            showCamera ? cameraHeight : expandedHeight;
        const auto now = Clock::now();
        railMotion.moveTo(railWidth, now, std::chrono::milliseconds(160));
        heightMotion.moveTo(targetHeight, now, std::chrono::milliseconds(160));
        const double drawnRail = railMotion.value(now);
        const double drawnHeight = heightMotion.value(now);
        const double deviceScale = (dpi ? dpi : 96) / 96.0;
        const LONG margin = work_area_layout::pixels(8, deviceScale);
        const bool floating = settings.appearance().shape == Appearance::Shape::Island;
        const RECT available = work_area_layout::inset(anchor, margin, floating ? margin : 0);
        const double width = std::lerp(156.0, expandedWidth + drawnRail, progress);
        const double height = std::lerp(32.0, drawnHeight, progress);
        const auto scale = work_area_layout::fitScale(available, width, height, deviceScale);
        const auto targetScale = work_area_layout::fitScale(available, expandedWidth + railWidth, targetHeight, deviceScale);
        const SIZE size{work_area_layout::pixels(width, scale), work_area_layout::pixels(height, scale)};
        const SIZE capacity{
            std::max(work_area_layout::pixels(expandedWidth + railWidth, targetScale), size.cx),
            std::max(work_area_layout::pixels(targetHeight, targetScale), size.cy)};
        const RECT panel = work_area_layout::place(available, size,
            work_area_layout::pixels(drawnRail * progress, scale), false);
        using notch_tabs::Tab;
        const auto tab = incoming || shelfOpen ? Tab::Shelf : clipboardOpen ? Tab::Clipboard :
                         widgetsOpen ? Tab::Widgets : controlsOpen ? Tab::Controls :
                         launcherOpen ? Tab::Launcher : callOpen ? Tab::Call :
                         controllerOpen ? Tab::Controller : Tab::Media;
        const auto contentOpacity = tabTransition.update(progress == 1.0, tab, now);
        constexpr Media::Action actions[]{Media::Action::Previous, Media::Action::Toggle, Media::Action::Next};
        std::array<float, 3> hover{};
        for (size_t i = 0; i < hover.size(); ++i) {
            hoverMotion[i].moveTo(hovered == actions[i] ? 1.0 : 0.0, now, std::chrono::milliseconds(85));
            hover[i] = static_cast<float>(hoverMotion[i].value(now));
        }
        auto appearance = settings.appearance();
        if (solidRenderFallback) appearance.surface = Appearance::Surface::Solid;
        const bool drawn = surface.draw(hwnd, {panel.left, panel.top}, size, capacity,
                            manual && GetForegroundWindow() == hwnd, media, progress,
                            static_cast<float>(scale), scrub, hover, contentOpacity,
                            shelf, firstFile, shelfOpen, incoming, volume, clipboard,
                            clipboardOpen, clipFilter, firstClip, clipStatus, widgetsOpen, widgets,
                            phoneShare, showPhone || showControllerRail, phoneFocus, phoneCopy, phoneReceipt,
                            controllerOpen, controller, controlsOpen, controls, brightnessPreview,
                            showLyrics, lyrics, launcherOpen, launcher, recorder.status(), callOpen,
                            call, deviceChooser, firstDevice, showCamera, appearance);
        if (drawn) paintedScale = static_cast<float>(scale);
        return drawn;
    }

    static void CALLBACK foregroundChanged(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
        if (foregroundTarget) PostMessageW(foregroundTarget, raiseIslandMessage, 0, 0);
    }

    void raiseIsland() {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        queueClockOrder();
        const HWND foreground = GetForegroundWindow();
        if (!foreground || foreground == GetShellWindow() || foreground == hwnd || foreground == desktopClock ||
            (GetWindowLongPtrW(foreground, GWL_EXSTYLE) & WS_EX_TOPMOST)) return;
        for (const auto& card : desktopCards) {
            if (card.window && (!widgetDrag || widgetDrag->index != card.index)) {
                SetWindowPos(card.window, foreground, 0, 0, 0, 0,
                    SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
            }
        }
    }

    void syncGameStrip() {
        if (settings.appearance().gameStrip) {
            if (!gameStripRunning) gameStripRunning = SetTimer(hwnd, gameStripTimer, 1000, nullptr) != 0;
            gameStrip.update(appInstance, hwnd);
        } else {
            if (gameStripRunning) KillTimer(hwnd, gameStripTimer);
            gameStripRunning = false;
            gameStrip.close();
        }
    }

    void syncGlassTimer() {
        if (!solidRenderFallback && settings.appearance().surface == Appearance::Surface::Glass) {
            if (!glassTimerRunning && SetWindowDisplayAffinity(hwnd, WDA_EXCLUDEFROMCAPTURE)) {
                glassTimerRunning = SetTimer(hwnd, glassTimer, 33, nullptr) != 0;
                if (!glassTimerRunning) SetWindowDisplayAffinity(hwnd, WDA_NONE);
            }
        } else if (glassTimerRunning) {
            KillTimer(hwnd, glassTimer);
            glassTimerRunning = false;
            SetWindowDisplayAffinity(hwnd, WDA_NONE);
            surface.stopGlass();
        }
    }

    void closeDesktopClock() {
        KillTimer(hwnd, desktopClockTimer);
        KillTimer(hwnd, clockOrderTimer);
        KillTimer(hwnd, clockOrderFallbackTimer);
        clockOrderPending = false;
        if (const auto hook = std::exchange(clockOrderHook, nullptr)) UnhookWinEvent(hook);
        if (const auto window = std::exchange(desktopClock, nullptr)) DestroyWindow(window);
    }

    static HWND desktopClockAnchor(HWND clock) {
        const HWND shell = GetShellWindow();
        DWORD shellProcess{};
        if (!shell || !GetWindowThreadProcessId(shell, &shellProcess)) return nullptr;
        HWND desktop = shell;
        if (!IsWindowVisible(desktop) || !FindWindowExW(desktop, nullptr, L"SHELLDLL_DefView", nullptr)) {
            desktop = nullptr;
            for (HWND worker = nullptr; (worker = FindWindowExW(nullptr, worker, L"WorkerW", nullptr));) {
                DWORD process{};
                GetWindowThreadProcessId(worker, &process);
                if (process == shellProcess && IsWindowVisible(worker) &&
                    FindWindowExW(worker, nullptr, L"SHELLDLL_DefView", nullptr)) {
                    desktop = worker;
                    break;
                }
            }
        }
        if (!desktop || (GetWindowLongPtrW(desktop, GWL_EXSTYLE) & WS_EX_TOPMOST)) return nullptr;
        // Only use the shell edge if every visible application is already above it.
        for (HWND window = GetWindow(desktop, GW_HWNDNEXT); window; window = GetWindow(window, GW_HWNDNEXT)) {
            if (window == clock || window == shell || !IsWindowVisible(window) || IsIconic(window)) continue;
            DWORD cloaked{};
            if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) continue;
            DWORD process{};
            wchar_t name[16]{};
            GetWindowThreadProcessId(window, &process);
            if (process == shellProcess && GetClassNameW(window, name, ARRAYSIZE(name)) &&
                std::wstring_view(name) == L"WorkerW") continue;
            return nullptr;
        }
        HWND above = GetWindow(desktop, GW_HWNDPREV);
        if (above == clock) above = GetWindow(clock, GW_HWNDPREV);
        return above && !(GetWindowLongPtrW(above, GWL_EXSTYLE) & WS_EX_TOPMOST) ? above : HWND_NOTOPMOST;
    }

    static LRESULT CALLBACK desktopClockProcedure(HWND clock, UINT message, WPARAM wp, LPARAM lp) {
        if (message == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(clock, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        switch (message) {
        case WM_WINDOWPOSCHANGING: {
            auto& position = *reinterpret_cast<WINDOWPOS*>(lp);
            position.flags |= SWP_NOACTIVATE | SWP_NOOWNERZORDER;
            const auto self = reinterpret_cast<Island*>(GetWindowLongPtrW(clock, GWLP_USERDATA));
            if (self && !self->clockOrderRepairing && !(position.flags & SWP_NOZORDER)) {
                position.flags |= SWP_NOZORDER;
                self->queueClockOrder();
            }
            break;
        }
        case WM_NCHITTEST: return HTTRANSPARENT;
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        }
        return DefWindowProcW(clock, message, wp, lp);
    }

    static void CALLBACK desktopOrderChanged(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG child, DWORD, DWORD) {
        if (foregroundTarget && window && object == OBJID_WINDOW && child == CHILDID_SELF &&
            GetAncestor(window, GA_ROOT) == window) {
            const auto self = reinterpret_cast<Island*>(GetWindowLongPtrW(foregroundTarget, GWLP_USERDATA));
            if (self) self->queueClockOrder();
        }
    }

    void queueClockOrder() {
        if (!desktopClock || closing || clockOrderPending) return;
        clockOrderPending = SetTimer(hwnd, clockOrderTimer, 40, nullptr) != 0 ||
            PostMessageW(hwnd, clockOrderMessage, 0, 0) != FALSE;
    }

    void repairClockOrder() {
        clockOrderPending = false;
        if (!desktopClock || closing) return;
        const auto insertAfter = desktopClockAnchor(desktopClock);
        if (!insertAfter) {
            if (IsWindowVisible(desktopClock)) ShowWindow(desktopClock, SW_HIDE);
            return;
        }
        const bool topmost = (GetWindowLongPtrW(desktopClock, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        const auto previous = GetWindow(desktopClock, GW_HWNDPREV);
        const bool atAnchor = insertAfter == HWND_NOTOPMOST ?
            !previous || (GetWindowLongPtrW(previous, GWL_EXSTYLE) & WS_EX_TOPMOST) :
            previous == insertAfter;
        if (!topmost && atAnchor && IsWindowVisible(desktopClock)) return;
        clockOrderRepairing = true;
        const bool placed = SetWindowPos(desktopClock, insertAfter, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW) != FALSE;
        clockOrderRepairing = false;
        if (!placed) {
            report(L"Could not position the desktop clock", GetLastError());
            ShowWindow(desktopClock, SW_HIDE);
        }
    }

    void refreshDesktopClock() {
        if (!desktopClock) return;
        const auto monitor = primaryMonitor();
        const UINT clockDpi = dpi;
        const POINT position{monitor.left + (monitor.right - monitor.left -
            MulDiv(desktop_clock::width, clockDpi, 96)) / 2,
            monitor.top + (monitor.bottom - monitor.top) / 5};
        SYSTEMTIME now{};
        GetLocalTime(&now);
        if (!desktopSurface.drawDesktopClock(desktopClock, position, clockDpi, now)) {
            closeDesktopClock();
            return;
        }
        queueClockOrder();
        SetTimer(hwnd, desktopClockTimer, 60000 - now.wSecond * 1000 - now.wMilliseconds, nullptr);
    }

    void syncDesktopClock() {
        if (!settings.showClock()) {
            closeDesktopClock();
            return;
        }
        if (desktopClock) return;
        if (!desktopReady) desktopReady = desktopSurface.initialize();
        if (!desktopReady) return;
        WNDCLASSW definition{};
        definition.hInstance = appInstance;
        definition.lpfnWndProc = desktopClockProcedure;
        definition.lpszClassName = desktopClockClass;
        if (!RegisterClassW(&definition) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return;
        const auto monitor = primaryMonitor();
        desktopClock = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
            desktopClockClass, L"NotchDock Desktop-Uhr", WS_POPUP, monitor.left, monitor.top, 1, 1,
            nullptr, nullptr, appInstance, this);
        refreshDesktopClock();
        if (desktopClock) {
            clockOrderHook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_REORDER, nullptr,
                desktopOrderChanged, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
            if (!clockOrderHook) {
                report(L"Could not register the desktop clock order hook", GetLastError());
                if (!SetTimer(hwnd, clockOrderFallbackTimer, 1000, nullptr))
                    report(L"Could not start the desktop clock order fallback", GetLastError());
            }
        }
    }

    bool hasDesktopCards() const {
        return std::ranges::any_of(desktopCards, [](const auto& card) { return card.window != nullptr; });
    }

    void syncWidgetTimer() {
        const bool sample = (goal == 1.0 && widgetsOpen && !incoming) || hasDesktopCards();
        if (sample && !widgetTimerRunning) {
            widgets.sample(true);
            widgetTimerRunning = SetTimer(hwnd, widgetsTimer, 1000, nullptr) != 0;
        } else if (!sample && widgetTimerRunning) {
            KillTimer(hwnd, widgetsTimer);
            widgetTimerRunning = false;
        }
    }

    void redrawDesktop() {
        for (auto& card : desktopCards) {
            if (card.window) desktopSurface.drawDesktopWidget(card.window, card.position,
                GetDpiForWindow(card.window), card.index, widgets);
        }
    }

    bool openDesktopCard(size_t index, POINT point) {
        if (!desktopReady) {
            desktopReady = desktopSurface.initialize();
            if (!desktopReady) return false;
        }
        auto& card = desktopCards[index];
        card = {this, nullptr, index, point};
        const auto window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            L"IslandOverlay.DesktopWidget", L"NotchDock Widget", WS_POPUP,
            point.x, point.y, 196, 57, nullptr, nullptr, appInstance, &card);
        if (!window) return false;
        syncWidgetTimer();
        if (!desktopSurface.drawDesktopWidget(window, point, GetDpiForWindow(window), index, widgets)) {
            DestroyWindow(window);
            return false;
        }
        ShowWindow(window, SW_SHOWNOACTIVATE);
        return true;
    }

    bool beginWidgetDrag(size_t index, POINT cursor, POINT offset, bool fromNotch) {
        if (widgetDrag) return false;
        const auto& card = desktopCards[index];
        widgetDrag = WidgetDrag{index, cursor, offset, card.position, fromNotch, false, card.window != nullptr};
        if (!SetTimer(hwnd, widgetDragTimer, 16, nullptr)) {
            widgetDrag.reset();
            return false;
        }
        return true;
    }

    bool startNotchDrag(LPARAM lp) {
        if (!fullyOpen() || !widgetsOpen || incoming) return false;
        const auto point = mousePoint(lp);
        if (contains(focusToggle, point.x, point.y) || contains(focusReset, point.x, point.y)) return false;
        for (size_t i = 0; i < ARRAYSIZE(widgetCards); ++i) {
            const auto card = widgetCards[i];
            if (!contains(card, point.x, point.y)) continue;
            POINT cursor{};
            if (!GetCursorPos(&cursor)) return false;
            const float scale = paintedScale;
            return beginWidgetDrag(i, cursor, {std::lround((point.x - card.left) * scale),
                std::lround((point.y - card.top) * scale)}, true);
        }
        return false;
    }

    void trackDesktopDrag() {
        if (!widgetDrag) return;
        POINT cursor{};
        if (!GetCursorPos(&cursor)) return;
        auto& drag = *widgetDrag;
        const bool held = (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON)
                           & 0x8000) != 0;
        auto& card = desktopCards[drag.index];
        if (!drag.moved && (std::abs(cursor.x - drag.origin.x) > GetSystemMetrics(SM_CXDRAG) ||
                           std::abs(cursor.y - drag.origin.y) > GetSystemMetrics(SM_CYDRAG))) {
            drag.moved = true;
            const POINT position{cursor.x - drag.offset.x, cursor.y - drag.offset.y};
            if (!card.window && !openDesktopCard(drag.index, position)) {
                KillTimer(hwnd, widgetDragTimer);
                widgetDrag.reset();
                return;
            }
            if (card.window) SetWindowPos(card.window, HWND_TOPMOST, 0, 0, 0, 0,
                                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        if (drag.moved && card.window) {
            card.position = {cursor.x - drag.offset.x, cursor.y - drag.offset.y};
            if (!held) {
                MONITORINFO monitor{sizeof(monitor)};
                RECT bounds{};
                if (GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &monitor) &&
                    GetWindowRect(card.window, &bounds)) {
                    const auto& work = monitor.rcWork;
                    card.position.x = std::clamp(card.position.x, work.left,
                        std::max(work.left, work.right - (bounds.right - bounds.left)));
                    card.position.y = std::clamp(card.position.y, work.top,
                        std::max(work.top, work.bottom - (bounds.bottom - bounds.top)));
                }
            }
            SetWindowPos(card.window, nullptr, card.position.x, card.position.y, 0, 0,
                         SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
        }
        if (held) return;
        const auto completed = *widgetDrag;
        widgetDrag.reset();
        KillTimer(hwnd, widgetDragTimer);
        const bool overNotch = overPill({cursor.x, cursor.y});
        if (card.window && completed.moved) {
            if (completed.fromNotch && overNotch && !completed.existed) {
                DestroyWindow(card.window);
            } else {
                if (completed.fromNotch && overNotch) card.position = completed.previous;
                SetWindowPos(card.window, HWND_NOTOPMOST, card.position.x, card.position.y, 0, 0,
                             SWP_NOSIZE | SWP_NOACTIVATE);
                redrawDesktop();
                raiseIsland();
            }
        }
        if (completed.fromNotch && !overNotch && !manual && !incoming) animateTo(0.0);
    }

    static LRESULT CALLBACK desktopDispatch(HWND window, UINT message, WPARAM wp, LPARAM lp) {
        if (message == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
            auto* card = static_cast<DesktopCard*>(create->lpCreateParams);
            card->window = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(card));
        }
        auto* card = reinterpret_cast<DesktopCard*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (card) {
            auto& island = *card->island;
            switch (message) {
            case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
            case WM_LBUTTONDOWN: {
                const float scale = static_cast<float>(GetDpiForWindow(window)) / 96.0f;
                const float x = GET_X_LPARAM(lp) / scale;
                const float y = GET_Y_LPARAM(lp) / scale;
                if (contains(closeWidget, x, y)) return 0;
                const auto box = widgetCards[card->index];
                if (card->index == 1 && (contains(focusToggle, x + box.left, y + box.top) ||
                    contains(focusReset, x + box.left, y + box.top))) return 0;
                POINT cursor{};
                if (GetCursorPos(&cursor)) island.beginWidgetDrag(card->index, cursor,
                    {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}, false);
                return 0;
            }
            case WM_LBUTTONUP: {
                if (island.widgetDrag && island.widgetDrag->index == card->index) return 0;
                const float scale = static_cast<float>(GetDpiForWindow(window)) / 96.0f;
                const float x = GET_X_LPARAM(lp) / scale;
                const float y = GET_Y_LPARAM(lp) / scale;
                if (contains(closeWidget, x, y)) {
                    DestroyWindow(window);
                } else if (card->index == 1) {
                    const auto box = widgetCards[card->index];
                    if (contains(focusToggle, x + box.left, y + box.top)) island.widgets.toggleFocus();
                    else if (contains(focusReset, x + box.left, y + box.top)) island.widgets.resetFocus();
                    island.scheduleFocus();
                    island.redrawDesktop();
                    if (island.fullyOpen() && island.widgetsOpen) island.redraw();
                }
                return 0;
            }
            case WM_DPICHANGED:
                PostMessageW(island.hwnd, redrawDesktopMessage, 0, 0);
                return 0;
            case WM_DESTROY:
                card->window = nullptr;
                island.syncWidgetTimer();
                return 0;
            }
        }
        return DefWindowProcW(window, message, wp, lp);
    }

    void redraw() {
        if (!closing && !retryRender) InvalidateRect(hwnd, nullptr, FALSE);
    }

    void paintNotch() {
        PAINTSTRUCT paint{};
        BeginPaint(hwnd, &paint);
        EndPaint(hwnd, &paint);
        if (layoutPending || retryRender || closing) return;
        if (render()) {
            syncMotionTimer();
            if (openViewPending && fullyOpen()) {
                openViewPending = !PostMessageW(hwnd, openViewMessage, 0, 0);
            }
            renderFailures = 0;
            return;
        }
        if (renderFailures == 0) report(L"Notch rendering will retry", surface.errorCode(), false, diagnostics::Event::RenderRetry);
        renderFailures = std::min(renderFailures + 1, 6u);
        if (renderFailures >= 2 && !solidRenderFallback) {
            solidRenderFallback = true;
            syncGlassTimer();
        }
        surface.discardRenderResources();
        if (animationRunning) KillTimer(hwnd, animationTimer);
        animationRunning = false;
        // Keep the last composed frame visible while the render target is rebuilt.
        retryRender = SetTimer(hwnd, renderRetryTimer, 50u << renderFailures, nullptr) != 0;
    }

    void queueLayout() {
        if (!layoutPending) {
            layoutPending = PostMessageW(hwnd, layoutMessage, 0, 0) != FALSE;
            if (!layoutPending) report(L"Could not queue display layout", GetLastError());
        }
    }

    void refreshLayout() {
        solidRenderFallback = false;
        // Keep painting deferred while SetWindowPos can deliver WM_DPICHANGED.
        const RECT target = primaryMonitor();
        if (MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST) != primaryDisplay()) {
            if (!SetWindowPos(hwnd, nullptr, target.left, target.top, 0, 0,
                              SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE)) {
                report(L"Could not move the overlay to the primary display", GetLastError());
                layoutPending = false;
                return;
            }
        }
        const UINT currentDpi = GetDpiForWindow(hwnd);
        if (currentDpi) {
            dpi = currentDpi;
        }
        anchor = primaryWorkArea();
        layoutPending = false;
        syncGlassTimer();
        redraw();
        refreshDesktopClock();
    }

    bool layoutMoving(Clock::time_point now) const {
        return progress != goal || railMotion.active(now) || heightMotion.active(now);
    }

    bool motionActive() const {
        const auto now = Clock::now();
        return layoutMoving(now) ||
            (lyricsOpen && mediaExpanded && fullyOpen() && surface.lyricsAnimating(now)) ||
            tabTransition.active(now) || std::ranges::any_of(hoverMotion, [now](const auto& motion) {
                return motion.active(now);
            });
    }

    void syncMotionTimer() {
        if (!motionActive()) {
            if (animationRunning) KillTimer(hwnd, animationTimer);
            animationRunning = false;
            return;
        }
        if (animationRunning) return;
        animationRunning = SetTimer(hwnd, animationTimer, 15, nullptr) != 0;
        if (!animationRunning) {
            opening.finish();
            railMotion.finish();
            heightMotion.finish();
            tabTransition.finish();
            surface.finishLyricsAnimation();
            for (auto& motion : hoverMotion) motion.finish();
            tick();
        }
    }

    void animateTo(double destination) {
        if (goal == destination) return;
        goal = destination;
        opening.moveTo(goal, Clock::now(), std::chrono::milliseconds(goal == 1.0 ? 185 : 155));
        openViewPending = goal == 1.0;
        updateCompactMediaTimer();
        if (goal == 0.0) {
            syncMediaView();
            scrub.reset();
            pressed.reset();
            hovered.reset();
            shelfDown.reset();
            stopProgressTimer();
        }
        syncMotionTimer();
        redraw();
    }

    void tick() {
        const double before = progress;
        progress = opening.value(Clock::now());
        if (before != progress && progress == goal) {
            updateProgressTimer();
            updateCompactMediaTimer();
        }
        redraw();
    }

    void stopProgressTimer() {
        if (!progressRunning) return;
        KillTimer(hwnd, progressTimer);
        progressRunning = false;
    }

    bool fullyOpen() const { return goal == 1.0 && progress == 1.0; }
    bool mediaVisible() const { return fullyOpen() && mediaExpanded && media.available(); }

    static float verticalValue(D2D1_RECT_F box, float y) {
        return std::clamp((box.bottom - y) / (box.bottom - box.top), 0.0f, 1.0f);
    }

    void previewBrightness(float y) {
        const float value = verticalValue(brightnessControl, y);
        if (brightnessPreview == value) return;
        brightnessPreview = value;
        pendingBrightness = value;
        redraw();
    }

    void applyBrightness() {
        if (const auto value = std::exchange(pendingBrightness, std::nullopt)) {
            controls.setBrightness(*value);
        }
    }

    void finishBrightnessDrag() {
        if (!brightnessPreview) return;
        KillTimer(hwnd, brightnessTimer);
        applyBrightness();
        brightnessPreview.reset();
        redraw();
    }

    bool brightnessClick(UINT message, LPARAM lp) {
        if (!fullyOpen() || !controlsActive || !controls.brightness()) return false;
        const auto point = mousePoint(lp);
        if (message == WM_LBUTTONDOWN) {
            if (!contains(brightnessControl, point.x, point.y)) return false;
            previewBrightness(point.y);
            applyBrightness();
            SetTimer(hwnd, brightnessTimer, 65, nullptr);
            return true;
        }
        if (!brightnessPreview) return false;
        previewBrightness(point.y);
        finishBrightnessDrag();
        return true;
    }

    void setVolumeAt(D2D1_POINT_2F point) {
        volume.set(controlsOpen ? verticalValue(soundControl, point.y) :
            std::clamp((point.x - volumeBar.left) / (volumeBar.right - volumeBar.left), 0.0f, 1.0f));
        redraw();
    }

    bool volumeClick(UINT message, LPARAM lp) {
        if (!fullyOpen() || !audioOpen || !volume.available() || incoming) return false;
        const auto point = mousePoint(lp);
        if (message == WM_LBUTTONDOWN) {
            volumeDrag = contains(controlsOpen ? soundControl : volumeBar, point.x, point.y);
            muteDown = !controlsOpen && contains(muteButton, point.x, point.y);
            if (volumeDrag) setVolumeAt(point);
            return volumeDrag || muteDown;
        }
        if (std::exchange(volumeDrag, false)) {
            setVolumeAt(point);
            return true;
        }
        if (std::exchange(muteDown, false)) {
            if (contains(muteButton, point.x, point.y)) {
                volume.toggleMute();
                redraw();
            }
            return true;
        }
        return false;
    }

    void syncMediaView() {
        syncWidgetTimer();
        const bool showCall = goal == 1.0 && callOpen && !incoming;
        if (showCall != callActive) {
            callActive = showCall;
            if (showCall) {
                call.open();
                SetTimer(hwnd, meterTimer, 70, nullptr);
            } else {
                KillTimer(hwnd, meterTimer);
                call.close();
                cameraOpen = false;
                deviceChooser.reset();
            }
        }
        const bool showControls = goal == 1.0 && controlsOpen && !incoming;
        if (showControls != controlsActive) {
            controlsActive = showControls;
            if (showControls) controls.open(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY),
                                           hwnd, controlsMessage);
            else {
                finishBrightnessDrag();
                controls.close();
            }
        }
        const bool show = goal == 1.0 && !shelfOpen && !clipboardOpen && !widgetsOpen &&
            !controlsOpen && !launcherOpen && !callOpen && !controllerOpen && !incoming;
        const bool needAudio = show || showControls;
        if (needAudio != audioOpen) {
            audioOpen = needAudio;
            if (needAudio) volume.open(hwnd, volumeMessage);
            else volume.close();
        }
        if (show == mediaExpanded) return;
        mediaExpanded = show;
        media.setExpanded(show);
        if (show) lookupLyrics();
        else lyrics.pause();
        volumeDrag = muteDown = false;
        pressed.reset();
        hovered.reset();
        scrub.reset();
        updateProgressTimer();
    }

    bool overPill(POINTL point) const {
        RECT bounds{};
        if (!GetWindowRect(hwnd, &bounds)) return false;
        const float width = static_cast<float>(bounds.right - bounds.left);
        const float height = static_cast<float>(bounds.bottom - bounds.top);
        const float x = static_cast<float>(point.x - bounds.left);
        const float y = static_cast<float>(point.y - bounds.top);
        const float scale = paintedScale;
        if (settings.appearance().shape == Appearance::Shape::Notch && (progress == 0.0 || progress == 1.0))
            return surface.containsNotch(x / scale, y / scale, progress == 1.0);
        const float radius = panelRadius(height, scale, progress);
        if (radius <= 0 || width < height) return false;
        const float edgeX = x - std::clamp(x, 1 + radius, width - 1 - radius);
        const float edgeY = y - std::clamp(y, 1 + radius, height - 1 - radius);
        return edgeX * edgeX + edgeY * edgeY <= radius * radius;
    }

    void updateDrop(bool over, bool added) {
        if (draggingOut) return;
        if (!added && incoming == over) return;
        incoming = over;
        if (added) {
            endPhoneShare();
            shelfOpen = true;
            clipboardOpen = false;
            widgetsOpen = false;
            controlsOpen = false;
            launcherOpen = false;
            callOpen = false;
            controllerOpen = false;
            shelf.validate();
            firstFile = shelf.entries().size() > shelfSlots ? shelf.entries().size() - shelfSlots : 0;
        }
        if (over && goal == 0.0) {
            if (!SetTimer(hwnd, dropHoverTimer, 350, nullptr)) animateTo(1.0);
        } else {
            KillTimer(hwnd, dropHoverTimer);
        }
        syncMediaView();
        if (!over && !added && !manual) animateTo(0.0);
        if (added) {
            track(TME_CANCEL | TME_HOVER | TME_LEAVE);
            tracking = track(TME_LEAVE);
        }
        redraw();
    }

    void pageShelf(bool forward) {
        shelf.validate();
        if (forward && firstFile + shelfSlots < shelf.entries().size()) ++firstFile;
        if (!forward && firstFile > 0) --firstFile;
        redraw();
    }

    std::optional<size_t> shelfSlot(D2D1_POINT_2F point) const {
        for (size_t row = 0; row < shelfSlots && firstFile + row < shelf.entries().size(); ++row) {
            if (contains(fileCard(row), point.x, point.y)) return row;
        }
        return std::nullopt;
    }

    D2D1_POINT_2F mousePoint(LPARAM lp) const {
        const float scale = 1.0f / paintedScale;
        return {static_cast<float>(GET_X_LPARAM(lp)) * scale,
                static_cast<float>(GET_Y_LPARAM(lp)) * scale};
    }

    bool shelfClick(UINT message, LPARAM lp) {
        const auto point = mousePoint(lp);
        if (message == WM_LBUTTONDOWN) {
            const bool lyricsHit = mediaExpanded &&
                (((media.available() || lyricsOpen) && contains(lyricsButton, point.x, point.y)) ||
                 (lyricsOpen && lyrics.status() == Lyrics::Status::Unavailable && contains(retryLyrics, point.x, point.y)));
            if (!fullyOpen() || incoming ||
                (!shelfOpen && !clipboardOpen && !widgetsOpen && !controlsOpen && !launcherOpen && !callOpen && !controllerOpen &&
                 !contains(shelfTab, point.x, point.y) &&
                 !contains(controlsTab, point.x, point.y) &&
                 !contains(launcherTab, point.x, point.y) &&
                 !contains(callTab, point.x, point.y) &&
                 !contains(controllerTab, point.x, point.y) &&
                 !contains(settingsButton, point.x, point.y) &&
                 !lyricsHit &&
                 !contains(clipboardTab, point.x, point.y) &&
                 !contains(widgetsTab, point.x, point.y) &&
                 !contains(mediaTab, point.x, point.y))) return false;
            shelfDown = point;
            return true;
        }
        if (!shelfDown) return false;
        const auto origin = *std::exchange(shelfDown, std::nullopt);
        if (!fullyOpen() || incoming) return true;
        const auto clicked = [&](D2D1_RECT_F box) {
            return contains(box, origin.x, origin.y) && contains(box, point.x, point.y);
        };
        if (clicked(settingsButton)) {
            if (manual) toggleByKey();
            else animateTo(0.0);
            settings.open(appInstance, hwnd, appearanceMessage);
            return true;
        }
        if (mediaExpanded && lyricsOpen && lyrics.status() == Lyrics::Status::Unavailable && clicked(retryLyrics)) {
            lyrics.allowRetry();
            lookupLyrics();
        } else if (mediaExpanded && (media.available() || lyricsOpen) && clicked(lyricsButton)) {
            lyricsOpen = !lyricsOpen;
            if (lyricsOpen) lookupLyrics();
            else lyrics.pause();
        } else if (clicked(shelfTab) || clicked(mediaTab) || clicked(clipboardTab) || clicked(widgetsTab) ||
            clicked(controlsTab) || clicked(launcherTab) || clicked(callTab) || clicked(controllerTab)) {
            shelfOpen = clicked(shelfTab);
            clipboardOpen = clicked(clipboardTab);
            widgetsOpen = clicked(widgetsTab);
            controlsOpen = clicked(controlsTab);
            launcherOpen = clicked(launcherTab);
            callOpen = clicked(callTab);
            controllerOpen = clicked(controllerTab);
            phoneFocus = -1;
            phoneCopy = PhoneCopy::None;
            clipStatus = {};
            if (shelfOpen) shelf.validate();
            syncMediaView();
        } else if (clipboardOpen) {
            clipboardClick(clicked);
        } else if (callOpen) {
            callClick(clicked);
        } else if (launcherOpen) {
            if (launcherClick(clicked)) return true;
        } else if (controlsOpen) {
            controlsClick(clicked);
        } else if (widgetsOpen) {
            if (clicked(focusToggle)) widgets.toggleFocus();
            else if (clicked(focusReset)) widgets.resetFocus();
            scheduleFocus();
            redrawDesktop();
        } else if (controllerOpen) {
            if (clicked(startControllerButton)) {
                if (controller.active()) endController();
                else beginController();
            } else if (controller.active()) {
                if (clicked(closePhone)) endController();
                else for (int i = 0; i < ARRAYSIZE(phoneButtons); ++i) {
                    if (clicked(phoneButton(controller, i)) && phoneActionAvailable(controller, static_cast<PhoneAction>(i))) {
                        runPhoneAction(static_cast<PhoneAction>(i));
                        break;
                    }
                }
            }
        } else if (shelfOpen) {
            if (phonePanel) {
                if (clicked(closePhone)) endPhoneShare();
                else for (int i = 0; i < ARRAYSIZE(phoneButtons); ++i) {
                    if (clicked(phoneButton(phoneShare, i)) && phoneActionAvailable(phoneShare, static_cast<PhoneAction>(i))) {
                        runPhoneAction(static_cast<PhoneAction>(i));
                        break;
                    }
                }
                redraw();
                return true;
            }
            if (clicked(sendPhone)) {
                phonePanel = true;
                raiseIsland();
                beginPhoneShare(false);
                redraw();
                return true;
            }
            if (clicked(olderFiles)) { pageShelf(false); return true; }
            if (clicked(newerFiles)) { pageShelf(true); return true; }
            if (clicked(clearShelf)) {
                shelf.clear();
                firstFile = 0;
            } else if (const auto row = shelfSlot(origin); row && clicked(removeFile(*row))) {
                shelf.remove(firstFile + *row);
                const auto count = shelf.entries().size();
                firstFile = std::min(firstFile, count > shelfSlots ? count - shelfSlots : 0);
            }
        }
        redraw();
        return true;
    }

    template <typename Hit>
    void callClick(Hit clicked) {
        using Kind = CallDevices::Kind;
        if (cameraOpen && clicked(cameraClose)) {
            call.stopPreview();
            cameraOpen = false;
            return;
        }
        if (deviceChooser) {
            const auto kind = *deviceChooser;
            const auto count = call.list(kind).size();
            if (clicked(chooserBack)) deviceChooser.reset();
            else if (clicked(chooserPrevious) && firstDevice > 0) --firstDevice;
            else if (clicked(chooserNext) && firstDevice + chooserSlots < count) ++firstDevice;
            else {
                for (size_t i = 0; i < chooserSlots && firstDevice + i < count; ++i) {
                    if (!clicked(deviceChoice(i))) continue;
                    call.select(kind, firstDevice + i);
                    if (kind == Kind::Camera && cameraOpen) call.preview(hwnd, cameraMessage);
                    deviceChooser.reset();
                    return;
                }
            }
            return;
        }
        if (clicked(microphoneMute)) {
            call.toggleMute();
        } else if (clicked(cameraToggle) && call.selected(Kind::Camera)) {
            cameraOpen = !cameraOpen;
            if (cameraOpen) call.preview(hwnd, cameraMessage);
            else call.stopPreview();
        } else {
            if (clicked(outputPick)) deviceChooser = Kind::Output;
            else if (clicked(inputPick)) deviceChooser = Kind::Input;
            else if (clicked(cameraPick)) deviceChooser = Kind::Camera;
            firstDevice = 0;
        }
    }

    void editLauncher(size_t index) {
        if (launcherModal) return;
        const HWND foreground = GetForegroundWindow();
        launcherModal = true;
        launcher.edit(hwnd, index);
        launcherModal = false;
        if (!IsWindow(hwnd)) return;
        if (!manual && foreground && foreground != hwnd && GetForegroundWindow() == hwnd &&
            IsWindow(foreground)) requestForeground(foreground, L"Launcher focus restore failed");
        POINT cursor{};
        if (!manual && GetCursorPos(&cursor) && !overPill({cursor.x, cursor.y})) animateTo(0.0);
        redraw();
    }

    void runCapture() {
        KillTimer(hwnd, captureTimer);
        if (std::exchange(startRecording, false)) {
            recorder.start(hwnd, recorderMessage, primaryMonitor());
            redraw();
            return;
        }
        if (const auto action = std::exchange(pendingCapture, std::nullopt)) {
            if (!Launcher::capture(*action)) report(L"Capture shortcut was not sent", GetLastError(), false, diagnostics::Event::LauncherCommand);
        }
    }

    template <typename Hit>
    bool launcherClick(Hit clicked) {
        using Status = ScreenRecorder::Status;
        if (clicked(recordingFile) && (recorder.status() == Status::Saved || recorder.status() == Status::Incomplete)) {
            const auto& path = recorder.path();
            const auto folder = path.substr(0, path.rfind(L'\\'));
            ShellExecuteW(hwnd, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return true;
        }
        for (size_t i = 0; i < ARRAYSIZE(captureButtons); ++i) {
            if (!clicked(captureButtons[i])) continue;
            if (i == 2) {
                const auto status = recorder.status();
                if (status == Status::Starting || status == Status::Recording) {
                    recorder.stop();
                    syncRecorderSaveTimer();
                    redraw();
                } else if (status != Status::Saving && status != Status::SlowSaving) {
                    if (manual) toggleByKey();
                    else animateTo(0.0);
                    startRecording = true;
                    if (!SetTimer(hwnd, captureTimer, 230, nullptr)) runCapture();
                }
                return true;
            }
            pendingCapture = static_cast<Launcher::Capture>(i);
            if (manual) toggleByKey();
            else animateTo(0.0);
            if (!SetTimer(hwnd, captureTimer, 230, nullptr)) runCapture();
            return true;
        }
        for (size_t i = 0; i < Launcher::count; ++i) {
            if (!clicked(launcherSlot(i))) continue;
            if (launcher.at(i).target.empty()) {
                editLauncher(i);
            } else if (launcher.launch(hwnd, i)) {
                if (manual) toggleByKey();
                else animateTo(0.0);
            } else {
                report(L"Launcher shortcut could not be started", GetLastError(), false, diagnostics::Event::LauncherCommand);
            }
            return true;
        }
        return false;
    }

    void lookupLyrics() {
        if (!lyricsOpen || !mediaExpanded) return;
        lyrics.lookup(hwnd, lyricsMessage, media.revision(), media.title(), media.artist(),
                      media.progress() ? media.durationSeconds() : 0);
    }

    template <typename Hit>
    void controlsClick(Hit clicked) {
        if (clicked(wifiControl)) controls.toggleRadio(false);
        else if (clicked(bluetoothControl)) controls.toggleRadio(true);
        else if (clicked(muteControl)) volume.toggleMute();
        else {
            for (int index = 0; index < ARRAYSIZE(planTiles); ++index) {
                if (clicked(planTiles[index].box)) { controls.selectPlan(index); return; }
            }
        }
    }

    void beginController() {
        phoneCopy = PhoneCopy::None;
        phoneFocus = -1;
        if (controller.start(shelf, hwnd, {}, false, true) &&
            !SetTimer(hwnd, controllerPairTimer, PhoneShare::controllerMinutes * 60 * 1000, nullptr))
            endController();
    }

    void endController() {
        KillTimer(hwnd, controllerPairTimer);
        phoneCopy = PhoneCopy::None;
        phoneFocus = -1;
        controller.stop();
        controllerState.observe(false);
    }

    void beginPhoneShare(bool allowPublic) {
        KillTimer(hwnd, phoneCopyTimer);
        phoneCopy = PhoneCopy::None;
        phoneFocus = -1;
        const auto startedAt = Clock::now();
        const bool started = phoneShare.start(shelf, hwnd, settings.receiveFolder(), allowPublic);
        diagnostics::elapsed(diagnostics::Event::TransferStart, diagnostics::Domain::Internal,
            started ? 0u : phoneShare.publicBlocked() ? 1u : 2u, startedAt, std::chrono::milliseconds(250));
        if (started &&
            !SetTimer(hwnd, phoneShareTimer, phoneShare.strict() ? 2 * 60 * 1000 : phoneShareLifetime, nullptr)) {
            phoneShare.stop();
            drainPhoneReceived();
        }
    }

    void syncRecorderSaveTimer() {
        if (recorder.status() == ScreenRecorder::Status::Saving) {
            if (!recorderSaveTimerRunning) {
                constexpr auto timeout = std::chrono::milliseconds(device_lifecycle::shutdownWarning);
                recorderSaveTimerRunning = SetTimer(hwnd, recorderSaveTimer, static_cast<UINT>(timeout.count()), nullptr) != 0;
            }
        } else if (std::exchange(recorderSaveTimerRunning, false)) {
            KillTimer(hwnd, recorderSaveTimer);
        }
    }

    void runPhoneAction(PhoneAction action) {
        auto& share = controllerOpen ? controller : phoneShare;
        switch (action) {
        case PhoneAction::Finish:
            if (controllerOpen) endController();
            else endPhoneShare();
            break;
        case PhoneAction::Copy:
            phoneCopy = share.copyLink(hwnd) ? PhoneCopy::Copied : PhoneCopy::Failed;
            SetTimer(hwnd, phoneCopyTimer, 2200, nullptr);
            break;
        case PhoneAction::Approve: share.decide(true); break;
        case PhoneAction::Decline: share.decide(false); break;
        case PhoneAction::NetworkSettings:
            ShellExecuteW(hwnd, L"open", L"ms-settings:network", nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case PhoneAction::AllowPublic: beginPhoneShare(true); break;
        case PhoneAction::OpenFolder:
            if (!PhoneShare::openReceiveFolder(hwnd, settings.receiveFolder())) {
                phoneCopy = PhoneCopy::FolderFailed;
                SetTimer(hwnd, phoneCopyTimer, 2200, nullptr);
            }
            break;
        }
    }

    void endPhoneShare() {
        KillTimer(hwnd, phoneShareTimer);
        KillTimer(hwnd, phoneCopyTimer);
        phoneCopy = PhoneCopy::None;
        phoneShare.stop();
        drainPhoneReceived();
        phonePanel = false;
        phoneFocus = -1;
    }

    void drainPhoneReceived() {
        if (!phoneShare.addReceived(shelf)) return;
        if (shelfOpen && shelf.entries().size() > shelfSlots)
            firstFile = shelf.entries().size() - shelfSlots;
        phoneReceipt = SetTimer(hwnd, phoneReceiptTimer, 3000, nullptr) != 0;
        redraw();
    }

    void scheduleFocus() {
        KillTimer(hwnd, focusTimer);
        if (!widgets.running()) return;
        const auto delay = std::chrono::ceil<std::chrono::milliseconds>(widgets.remaining()).count();
        SetTimer(hwnd, focusTimer, static_cast<UINT>(std::max<int64_t>(1, delay)), nullptr);
    }

    template <typename Hit>
    void clipboardClick(Hit clicked) {
        clipStatus = {};
        for (const auto& filter : clipboardFilters) {
            if (clicked(filter.box)) {
                clipFilter = filter.kind;
                firstClip = 0;
                return;
            }
        }
        if (clicked(clipboardClear)) {
            clipboard.clear();
            firstClip = 0;
            return;
        }
        if (clicked(clipboardBack)) {
            if (firstClip > 0) --firstClip;
            return;
        }
        if (clicked(clipboardForward)) {
            if (firstClip + clipboardSlots < clipboard.count(clipFilter)) ++firstClip;
            return;
        }
        for (size_t slot = 0; slot < clipboardSlots; ++slot) {
            if (!clicked(clipboardCard(slot))) continue;
            if (const auto index = clipboard.index(clipFilter, firstClip + slot)) {
                clipStatus = clipboard.restore(hwnd, *index) ? L"Kopiert" : L"Kopieren fehlgeschlagen";
            }
            return;
        }
    }

    bool beginShelfDrag(D2D1_POINT_2F point) {
        if (!shelfDown || !shelfOpen || phonePanel || !fullyOpen() || incoming || draggingOut) return false;
        const auto origin = *shelfDown;
        if (std::abs(point.x - origin.x) < 4 && std::abs(point.y - origin.y) < 4) return false;
        const auto row = shelfSlot(origin);
        if (!row || contains(removeFile(*row), origin.x, origin.y)) return false;
        shelfDown.reset();
        draggingOut = true;
        const auto result = shelf.drag(firstFile + *row);
        draggingOut = false;
        if (!IsWindow(hwnd)) return true;
        if (FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)) {
            report(L"File Shelf drag failed", static_cast<DWORD>(result));
        }
        if (POINT cursor{}; !manual && GetCursorPos(&cursor)) {
            if (overPill({cursor.x, cursor.y})) tracking = track(TME_LEAVE);
            else animateTo(0.0);
        }
        redraw();
        return true;
    }

    void updateProgressTimer() {
        if (mediaVisible() && !scrub && media.advancing()) {
            if (!progressRunning) progressRunning = SetTimer(hwnd, progressTimer, 250, nullptr) != 0;
        } else {
            stopProgressTimer();
        }
    }

    void updateCompactMediaTimer() {
        const bool animate = goal == 0.0 && progress == 0.0 && media.playing();
        if (animate && !compactMediaRunning) {
            compactMediaRunning = SetTimer(hwnd, compactMediaTimer, 50, nullptr) != 0;
        } else if (!animate && compactMediaRunning) {
            KillTimer(hwnd, compactMediaTimer);
            compactMediaRunning = false;
        }
    }

    void refreshMedia() {
        const bool available = media.available();
        const bool playing = media.playing();
        const auto cover = media.cover();
        media.receive();
        lookupLyrics();
        if (pressed && (pressedTrack != media.revision() || !mediaVisible() ||
                        !media.enabled(*pressed))) {
            pressed.reset();
            scrub.reset();
        }
        updateProgressTimer();
        updateCompactMediaTimer();
        if ((fullyOpen() && mediaExpanded) || (progress == 0.0 &&
            (available != media.available() || playing != media.playing() ||
             cover != media.cover()))) redraw();
    }

    std::optional<Media::Action> buttonAt(float x, float y) const {
        using Action = Media::Action;
        if (!mediaVisible()) return std::nullopt;
        if (contains(previousButton, x, y)) return Action::Previous;
        if (contains(toggleButton, x, y)) return Action::Toggle;
        if (contains(nextButton, x, y)) return Action::Next;
        return std::nullopt;
    }

    std::optional<Media::Action> mediaHit(float x, float y) const {
        using Action = Media::Action;
        if (const auto button = buttonAt(x, y)) {
            return media.enabled(*button) ? button : std::nullopt;
        }
        if (!mediaVisible()) return std::nullopt;
        if (contains(seekArea, x, y) && media.progress() && media.enabled(Action::Seek)) return Action::Seek;
        return std::nullopt;
    }

    static double seekFraction(float x) {
        return std::clamp(static_cast<double>((x - seekArea.left) /
            (seekArea.right - seekArea.left)), 0.0, 1.0);
    }

    void mediaClick(UINT message, LPARAM lp) {
        const auto [x, y] = mousePoint(lp);
        const auto hit = mediaHit(x, y);
        if (message == WM_LBUTTONDOWN) {
            pressed = hit;
            pressedTrack = media.revision();
            if (pressed == Media::Action::Seek) {
                scrub = seekFraction(x);
                updateProgressTimer();
                redraw();
            }
        } else if (pressed) {
            if (pressedTrack == media.revision() && mediaVisible()) {
                if (scrub) {
                    media.command(Media::Action::Seek, seekFraction(x));
                } else if (hit == pressed) {
                    media.command(*pressed);
                }
            }
            pressed.reset();
            if (scrub) {
                scrub.reset();
                updateProgressTimer();
                redraw();
            }
        }
    }

    bool track(DWORD flags) const {
        TRACKMOUSEEVENT event{sizeof(TRACKMOUSEEVENT), flags, hwnd, 350};
        return TrackMouseEvent(&event) != FALSE;
    }

    bool setPassive(bool passive) {
        return writeWindowLong(hwnd, GWL_EXSTYLE,
            passive ? passiveStyle : passiveStyle & ~static_cast<LONG_PTR>(WS_EX_NOACTIVATE),
            L"SetWindowLongPtrW (GWL_EXSTYLE) failed");
    }

    void updateTrayIcon() {
        KillTimer(hwnd, trayIconRetryTimer);
        if (trayIcon.add(hwnd, appIcon, trayIconMessage)) {
            trayIconRetries = 0;
        } else if (trayIconRetries++ < 5) {
            SetTimer(hwnd, trayIconRetryTimer, 1000, nullptr);
        }
    }

    void focusNotch(HWND restore) {
        if (restore != hwnd) previousForeground = restore;
        manual = true;
        if (setPassive(false) &&
            !requestForeground(hwnd, L"SetForegroundWindow (open) not confirmed")) {
            setPassive(true);
        }
        animateTo(1.0);
        redraw();
    }

    void trayContextMenu(POINT point) {
        if (trayMenuOpen) return;
        const auto menu = CreatePopupMenu();
        if (!menu) return;
        constexpr UINT preferences = 1, toggle = 2, quit = 3;
        const bool built = AppendMenuW(menu, MF_STRING, preferences, L"Einstellungen") &&
            AppendMenuW(menu, MF_STRING, toggle, goal == 1.0 ? L"Notch ausblenden" : L"Notch einblenden") &&
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr) &&
            AppendMenuW(menu, MF_STRING, quit, L"Beenden");
        if (!built) {
            DestroyMenu(menu);
            return;
        }
        const HWND restore = GetForegroundWindow();
        const bool wasPassive = (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_NOACTIVATE) != 0;
        setPassive(false);
        SetForegroundWindow(hwnd);
        trayMenuOpen = true;
        const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                           point.x, point.y, 0, hwnd, nullptr);
        trayMenuOpen = false;
        DestroyMenu(menu);
        if (closing || !IsWindow(hwnd)) return;
        PostMessageW(hwnd, WM_NULL, 0, 0);
        setPassive(wasPassive);
        if (command == quit) {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
            return;
        }
        if (restore != hwnd && IsWindow(restore) && GetForegroundWindow() == hwnd)
            SetForegroundWindow(restore);
        if (command == preferences) {
            if (manual) toggleByKey();
            else animateTo(0.0);
            settings.open(appInstance, hwnd, appearanceMessage);
        } else if (command == toggle) {
            toggleByKey();
        }
    }

    void handleTrayIcon(WPARAM wp, LPARAM lp) {
        if (closing || trayMenuOpen || !trayIcon.accepts(wp, lp)) return;
        const auto event = LOWORD(lp);
        if (event == WM_LBUTTONUP || event == WM_LBUTTONDBLCLK || event == NIN_SELECT || event == NIN_KEYSELECT) {
            focusNotch(GetForegroundWindow());
        } else if (event == WM_CONTEXTMENU || (!trayIcon.usesModernEvents() && event == WM_RBUTTONUP)) {
            POINT point{GET_X_LPARAM(wp), GET_Y_LPARAM(wp)};
            if (!trayIcon.usesModernEvents() || (point.x == -1 && point.y == -1)) GetCursorPos(&point);
            trayContextMenu(point);
        }
    }

    void toggleByKey() {
        if (goal == 1.0) {
            const bool hadFocus = GetForegroundWindow() == hwnd;
            manual = false;
            track(TME_CANCEL | TME_HOVER);
            setPassive(true);
            if (hadFocus && IsWindow(previousForeground)) {
                requestForeground(previousForeground, L"SetForegroundWindow (restore) not confirmed");
            }
            if (GetForegroundWindow() == hwnd) {
                track(TME_CANCEL | TME_HOVER | TME_LEAVE);
                tracking = false;
                ShowWindow(hwnd, SW_HIDE);
                ShowWindow(hwnd, SW_SHOWNOACTIVATE);
                if (GetForegroundWindow() == hwnd) {
                    report(L"Overlay still has foreground after hide/show fallback", 0);
                }
            }
            previousForeground = nullptr;
            animateTo(0.0);
        } else {
            focusNotch(GetForegroundWindow());
        }
        if (IsWindow(hwnd)) redraw();
    }

    static LRESULT CALLBACK dispatch(HWND window, UINT message, WPARAM wp, LPARAM lp) {
        if (message == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
            auto* self = static_cast<Island*>(create->lpCreateParams);
            self->hwnd = window;
            if (!writeWindowLong(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self),
                                 L"SetWindowLongPtrW (GWLP_USERDATA) failed")) return FALSE;
        }
        auto* self = reinterpret_cast<Island*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        return self ? self->handle(message, wp, lp) : DefWindowProcW(window, message, wp, lp);
    }

    LRESULT handle(UINT message, WPARAM wp, LPARAM lp) {
        if (taskbarCreatedMessage && message == taskbarCreatedMessage && !closing) {
            trayIcon.shellRecreated();
            trayIconRetries = 0;
            updateTrayIcon();
            return 0;
        }
        switch (message) {
        case trayIconMessage:
            handleTrayIcon(wp, lp);
            return 0;
        case WM_PAINT:
            paintNotch();
            return 0;
        case WM_NCHITTEST:
            if (renderFailures) return HTTRANSPARENT;
            break;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_MOUSEWHEEL: {
            RECT bounds{};
            const POINT pointer{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            if (!fullyOpen() || incoming || phonePanel || !GetWindowRect(hwnd, &bounds) ||
                !PtInRect(&bounds, pointer) || !(shelfOpen || clipboardOpen || deviceChooser)) break;
            wheelRemainder += GET_WHEEL_DELTA_WPARAM(wp);
            const int steps = wheelRemainder / WHEEL_DELTA;
            wheelRemainder %= WHEEL_DELTA;
            if (!steps) return 0;
            const auto page = [steps](size_t& first, size_t count, size_t visible) {
                const auto last = count > visible ? count - visible : 0;
                first = std::min(first, last);
                if (steps > 0) first -= std::min(first, static_cast<size_t>(steps));
                else first += std::min(last - first, static_cast<size_t>(-steps));
            };
            if (shelfOpen) {
                shelf.validate();
                page(firstFile, shelf.entries().size(), shelfSlots);
            } else if (clipboardOpen) {
                page(firstClip, clipboard.count(clipFilter), clipboardSlots);
            } else {
                page(firstDevice, call.list(*deviceChooser).size(), chooserSlots);
            }
            redraw();
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!tracking) {
                tracking = track(TME_HOVER | TME_LEAVE);
            }
            const auto point = mousePoint(lp);
            if (brightnessPreview && (wp & MK_LBUTTON)) {
                previewBrightness(point.y);
                return 0;
            }
            if (volumeDrag && (wp & MK_LBUTTON)) {
                setVolumeAt(point);
                return 0;
            }
            if ((wp & MK_LBUTTON) && beginShelfDrag(point)) return 0;
            const auto hit = buttonAt(point.x, point.y);
            const bool hoverChanged = hovered != hit;
            hovered = hit;
            if (scrub && (wp & MK_LBUTTON)) {
                scrub = seekFraction(point.x);
                redraw();
            } else if (hoverChanged) {
                redraw();
            }
            return 0;
        }
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
            if (message == WM_LBUTTONDOWN && startNotchDrag(lp)) return 0;
            if (message == WM_LBUTTONUP && widgetDrag) {
                trackDesktopDrag();
                return 0;
            }
            if (!brightnessClick(message, lp) && !volumeClick(message, lp) &&
                !shelfClick(message, lp)) mediaClick(message, lp);
            return 0;
        case WM_RBUTTONUP:
            if (fullyOpen() && launcherOpen && !incoming) {
                const auto point = mousePoint(lp);
                for (size_t i = 0; i < Launcher::count; ++i) {
                    if (contains(launcherSlot(i), point.x, point.y)) {
                        editLauncher(i);
                        break;
                    }
                }
            }
            return 0;
        case WM_MOUSEHOVER: {
            POINT cursor{};
            if (tracking && !manual && GetCursorPos(&cursor) &&
                WindowFromPoint(cursor) == hwnd) {
                animateTo(1.0);
            }
            return 0;
        }
        case WM_MOUSELEAVE: {
            wheelRemainder = 0;
            tracking = false;
            finishBrightnessDrag();
            pressed.reset();
            shelfDown.reset();
            volumeDrag = muteDown = false;
            const bool clearHover = hovered.has_value();
            hovered.reset();
            bool refresh = clearHover;
            if (scrub) {
                scrub.reset();
                updateProgressTimer();
                refresh = true;
            }
            if (!manual && !incoming && !draggingOut && !widgetDrag && !launcherModal &&
                !(shelfOpen && phonePanel) && !(controllerOpen && controller.active() && !controllerState.connected()) &&
                !trayMenuOpen)
                animateTo(0.0);
            else if (refresh) redraw();
            return 0;
        }
        case WM_HOTKEY:
            if (settings.matchesShortcut(0, wp)) toggleByKey();
            if (settings.matchesShortcut(1, wp)) {
                const auto changed = call.toggleMute();
                if (!changed) diagnostics::log(diagnostics::Event::MicMute, diagnostics::Domain::Internal, 1);
                if (fullyOpen() && callActive) redraw();
            }
            return 0;
        case WM_KEYDOWN: {
            const auto& share = controllerOpen ? controller : phoneShare;
            const bool actionsVisible = fullyOpen() && !incoming &&
                (controllerOpen ? controller.active() : shelfOpen && phonePanel);
            if (actionsVisible && wp == VK_TAB) {
                constexpr int count = ARRAYSIZE(phoneButtons);
                const int step = GetKeyState(VK_SHIFT) < 0 ? count - 1 : 1;
                int next = phoneFocus < 0 ? (step == 1 ? 0 : count - 1) : (phoneFocus + step) % count;
                while (!phoneActionAvailable(share, static_cast<PhoneAction>(next))) next = (next + step) % count;
                phoneFocus = next;
                redraw();
                return 0;
            }
            if (actionsVisible && (wp == VK_RETURN || wp == VK_SPACE) && phoneFocus >= 0 &&
                phoneActionAvailable(share, static_cast<PhoneAction>(phoneFocus))) {
                if (!(lp & (1L << 30))) runPhoneAction(static_cast<PhoneAction>(phoneFocus));
                redraw();
                return 0;
            }
            if (wp == VK_ESCAPE && manual) {
                toggleByKey();
                return 0;
            }
            break;
        }
        case WM_TIMER:
            if (wp == controllerPairTimer) {
                KillTimer(hwnd, controllerPairTimer);
                if (controller.expireControllerPairing()) {
                    endController();
                    if (controllerOpen) redraw();
                }
                return 0;
            }
            if (wp == trayIconRetryTimer) { updateTrayIcon(); return 0; }
            if (wp == renderRetryTimer) {
                KillTimer(hwnd, renderRetryTimer);
                retryRender = false;
                tick();
                return 0;
            }
            if (wp == gameStripTimer && gameStripRunning) gameStrip.update(appInstance, hwnd);
            if (wp == glassTimer && glassTimerRunning && !layoutMoving(Clock::now()) &&
                IsWindowVisible(hwnd) && surface.refreshGlass(dpi)) redraw();
            if (wp == desktopClockTimer) refreshDesktopClock();
            if (wp == clockOrderTimer) {
                KillTimer(hwnd, clockOrderTimer);
                repairClockOrder();
            }
            if (wp == clockOrderFallbackTimer) queueClockOrder();
            if (wp == meterTimer && callActive) {
                call.sample();
                if (fullyOpen()) redraw();
            }
            if (wp == captureTimer) runCapture();
            if (wp == recorderSaveTimer && std::exchange(recorderSaveTimerRunning, false)) {
                KillTimer(hwnd, recorderSaveTimer);
                recorder.noteSlowSave();
                redraw();
            }
            if (wp == brightnessTimer && brightnessPreview) applyBrightness();
            if (wp == phoneCopyTimer) {
                KillTimer(hwnd, phoneCopyTimer);
                phoneCopy = PhoneCopy::None;
                if (phonePanel || controllerOpen) redraw();
            }
            if (wp == phoneReceiptTimer) {
                KillTimer(hwnd, phoneReceiptTimer);
                phoneReceipt = false;
                redraw();
            }
            if (wp == widgetDragTimer) trackDesktopDrag();
            if (wp == phoneShareTimer) {
                KillTimer(hwnd, phoneShareTimer);
                phoneShare.stop();
                drainPhoneReceived();
                if (fullyOpen() && shelfOpen) redraw();
            }
            if (wp == widgetsTimer && widgetTimerRunning) {
                widgets.sample(false);
                redrawDesktop();
                if (fullyOpen() && widgetsOpen && !incoming) redraw();
            }
            if (wp == focusTimer) {
                if (widgets.finishFocus()) {
                    redrawDesktop();
                    if (fullyOpen() && widgetsOpen && !incoming) redraw();
                }
                scheduleFocus();
            }
            if (wp == dropHoverTimer) {
                KillTimer(hwnd, dropHoverTimer);
                if (incoming && goal == 0.0) animateTo(1.0);
            }
            if (wp == animationTimer) tick();
            if (wp == compactMediaTimer && compactMediaRunning) redraw();
            if (wp == progressTimer && progressRunning && mediaVisible()) {
                updateProgressTimer();
                redraw();
            }
            return 0;
        case mediaMessage:
            refreshMedia();
            return 0;
        case lyricsMessage:
            lyrics.receive();
            if (fullyOpen() && mediaExpanded && lyricsOpen) redraw();
            return 0;
        case recorderMessage:
            syncRecorderSaveTimer();
            redraw();
            return 0;
        case cameraMessage:
            call.receiveFrame();
            if (fullyOpen() && callActive && cameraOpen) redraw();
            return 0;
        case appearanceMessage:
            solidRenderFallback = false;
            dock.setAppearance(settings.appearance());
            syncGameStrip();
            windowSwitcher.configure(appInstance, settings.appearance().switcherStyle);
            syncGlassTimer();
            syncDesktopClock();
            redraw();
            return 0;
        case PhoneShare::controllerMessage: {
            controller.addReceived(shelf);
            const bool connected = controller.controllerOnline();
            const bool minimize = controllerState.observe(connected);
            if (connected || !controller.active()) KillTimer(hwnd, controllerPairTimer);
            if (minimize && goal == 1.0) {
                if (manual) toggleByKey();
                else {
                    track(TME_CANCEL | TME_HOVER);
                    animateTo(0.0);
                }
            }
            if (controllerOpen || minimize) redraw();
            return 0;
        }
        case PhoneShare::receivedMessage: {
            drainPhoneReceived();
            if (!phoneShare.active()) KillTimer(hwnd, phoneShareTimer);
            settings.refreshPhoneDevices();
            if (shelfOpen) {
                redraw();
            }
            return 0;
        }
        case WM_CLIPBOARDUPDATE:
            clipboard.capture(hwnd);
            return 0;
        case ClipboardHistory::changed:
            if (clipboard.receive()) {
                firstClip = 0;
                clipStatus = {};
                if (fullyOpen() && clipboardOpen && !incoming) redraw();
            }
            return 0;
        case volumeMessage:
            if (audioOpen) {
                volume.refresh(wp != 0);
                if (fullyOpen()) redraw();
            }
            return 0;
        case controlsMessage:
            controls.receiveBrightness();
            if (controlsActive && fullyOpen()) redraw();
            return 0;
        case WM_POWERBROADCAST:
            if (wp == PBT_APMPOWERSTATUSCHANGE && controlsActive) {
                controls.refreshPower();
                controls.refreshPlans();
                if (fullyOpen()) redraw();
            }
            return TRUE;
        case WM_ACTIVATE:
            // Render after activation has finished, and never during window creation.
            if (manual) PostMessageW(hwnd, redrawMessage, 0, 0);
            break;
        case openViewMessage:
            if (fullyOpen() && !closing) {
                syncMediaView();
                if (shelfOpen && !incoming) shelf.validate();
                redraw();
            }
            return 0;
        case redrawMessage:
            redraw();
            return 0;
        case raiseIslandMessage:
            raiseIsland();
            if (gameStripRunning) gameStrip.update(appInstance, hwnd);
            return 0;
        case clockOrderMessage:
            repairClockOrder();
            return 0;
        case WM_DWMCOMPOSITIONCHANGED:
            queueClockOrder();
            return 0;
        case redrawDesktopMessage:
            redrawDesktop();
            return 0;
        case WM_DPICHANGED:
        case WM_DISPLAYCHANGE:
            queueLayout();
            return 0;
        case WM_FONTCHANGE:
            settings.refreshClockFont();
            refreshDesktopClock();
            return 0;
        case WM_SETTINGCHANGE:
            if (wp == SPI_SETWORKAREA) queueLayout();
            [[fallthrough]];
        case WM_TIMECHANGE:
            refreshDesktopClock();
            break;
        case layoutMessage:
            refreshLayout();
            return 0;
        case WM_DESTROY:
            closing = true;
            if (trayMenuOpen) EndMenu();
            KillTimer(hwnd, trayIconRetryTimer);
            KillTimer(hwnd, renderRetryTimer);
            KillTimer(hwnd, recorderSaveTimer);
            dock.close();
            trayIcon.remove();
            recorder.stop();
            call.stopPreview();
            phoneShare.stop();
            KillTimer(hwnd, controllerPairTimer);
            controller.stop();
            clipboard.cancel();
            lyrics.cancel();
            windowSwitcher.configure(nullptr, WindowSwitcher::Style::Standard);
            KillTimer(hwnd, gameStripTimer);
            KillTimer(hwnd, glassTimer);
            settings.close();
            closeDesktopClock();
            KillTimer(hwnd, meterTimer);
            call.close();
            KillTimer(hwnd, captureTimer);
            KillTimer(hwnd, brightnessTimer);
            widgetDrag.reset();
            KillTimer(hwnd, widgetDragTimer);
            for (auto& card : desktopCards) if (card.window) DestroyWindow(card.window);
            if (foregroundHook) UnhookWinEvent(foregroundHook);
            if (foregroundTarget == hwnd) foregroundTarget = nullptr;
            KillTimer(hwnd, phoneShareTimer);
            KillTimer(hwnd, dropHoverTimer);
            KillTimer(hwnd, compactMediaTimer);
            KillTimer(hwnd, widgetsTimer);
            KillTimer(hwnd, focusTimer);
            if (clipboardListening) RemoveClipboardFormatListener(hwnd);
            shelf.disconnect();
            volume.close();
            controls.close();
            media.stop();
            stopProgressTimer();
            KillTimer(hwnd, animationTimer);
            settings.unregisterShortcuts();
            PostQuitMessage(0);
            return 0;
        default:
            break;
        }
        return DefWindowProcW(hwnd, message, wp, lp);
    }

    Surface surface;
    TrayIcon trayIcon;
    HICON appIcon{};
    UINT taskbarCreatedMessage{};
    unsigned trayIconRetries{};
    bool trayMenuOpen{};
    Settings settings;
    Dock dock;
    GameStrip gameStrip;
    WindowSwitcher windowSwitcher;
    Surface desktopSurface;
    HWND desktopClock{};
    bool desktopReady{};
    HINSTANCE appInstance{};
    DesktopCard desktopCards[ARRAYSIZE(widgetCards)]{};
    std::optional<WidgetDrag> widgetDrag;
    static inline HWND foregroundTarget{};
    HWINEVENTHOOK foregroundHook{};
    HWINEVENTHOOK clockOrderHook{};
    bool clockOrderPending{}, clockOrderRepairing{};
    Media media;
    CallDevices call;
    bool callOpen{};
    bool controllerOpen{};
    bool callActive{};
    bool cameraOpen{};
    std::optional<CallDevices::Kind> deviceChooser;
    size_t firstDevice{};
    ScreenRecorder recorder;
    bool recorderSaveTimerRunning{};
    bool startRecording{};
    Launcher launcher;
    std::optional<Launcher::Capture> pendingCapture;
    bool launcherOpen{};
    bool launcherModal{};
    Lyrics lyrics;
    bool lyricsOpen{};
    Volume volume;
    Controls controls;
    std::optional<float> brightnessPreview;
    std::optional<float> pendingBrightness;
    bool controlsOpen{};
    bool controlsActive{};
    bool audioOpen{};
    bool volumeDrag{};
    bool muteDown{};
    FileShelf shelf;
    PhoneShare phoneShare;
    PhoneShare controller;
    controller_session::State controllerState;
    bool phonePanel{};
    int phoneFocus{-1};
    PhoneCopy phoneCopy{PhoneCopy::None};
    bool phoneReceipt{};
    int wheelRemainder{};
    ClipboardHistory clipboard;
    Widgets widgets;
    bool widgetsOpen{};
    bool widgetTimerRunning{};
    ClipKind clipFilter{ClipKind::All};
    size_t firstClip{};
    std::wstring_view clipStatus;
    bool clipboardListening{};
    bool clipboardOpen{};
    size_t firstFile{};
    std::optional<D2D1_POINT_2F> shelfDown;
    bool shelfOpen{};
    bool incoming{};
    bool draggingOut{};
    bool mediaExpanded{};
    std::optional<Media::Action> pressed;
    std::optional<Media::Action> hovered;
    std::optional<double> scrub;
    uint64_t pressedTrack{};
    HWND hwnd{};
    HWND previousForeground{};
    RECT anchor{};
    UINT dpi = 96;
    float paintedScale = 1.0f;
    bool tracking{};
    bool manual{};
    bool layoutPending{};
    bool closing{}, retryRender{}, solidRenderFallback{};
    unsigned renderFailures{};
    bool progressRunning{};
    bool compactMediaRunning{};
    bool glassTimerRunning{};
    bool gameStripRunning{};
    double progress{};
    double goal{};
    bool animationRunning{}, openViewPending{};
    ui_motion::Tween opening;
    ui_motion::Tween railMotion;
    ui_motion::Tween heightMotion{expandedHeight};
    notch_tabs::Transition tabTransition;
    ui_motion::Tween hoverMotion[3];
};
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLine, int) {
    if (Dock::runRecovery(commandLine)) return 0;
    const HANDLE mutex = CreateMutexW(nullptr, FALSE, Dock::instanceMutex);
    const DWORD mutexError = GetLastError();
    const std::unique_ptr<void, decltype(&CloseHandle)> instanceGuard(mutex, CloseHandle);
    if (!mutex) {
        report(L"Could not secure the NotchDock instance", mutexError, true);
        return 1;
    }
    if (mutexError == ERROR_ALREADY_EXISTS) return 0;
    PhoneShare::cleanStaleKeys();
    ComApartment com;
    if (FAILED(com.result)) {
        MessageBoxW(nullptr, L"OLE initialization failed.", L"NotchDock",
                    MB_OK | MB_ICONERROR);
        return 1;
    }
    return Island{}.run(instance, std::wstring_view(commandLine) != L"--no-taskbar");
}

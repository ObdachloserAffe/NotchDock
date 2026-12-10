#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "clipboard_budget.h"
#include "controller_input.h"
#include "controller_session.h"
#include "clock_glyphs.h"
#include "dock_recovery.h"
#include "tray_flyout.h"
#include "tray_icon.h"
#include "device_lifecycle.h"
#include "lyrics.h"
#include "lyrics_cache.h"
#include "lyrics_view.h"
#include "notch_tabs.h"
#include "phone_devices.h"
#include "phone_security.h"
#include "transfer_address.h"
#include "phone_share.h"
#include "transfer_filenames.h"
#include "transfer_request.h"
#include "work_area_layout.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <numbers>
#include <random>

TEST_CASE("Controller decodes pen metadata and maps normalized positions") {
    using namespace controller_input;
    const auto event = parse("pointer down pen 0.5 1 0.8 -42 12");
    REQUIRE(event);
    CHECK(event->type == Type::Pointer);
    CHECK(event->device == Device::Pen);
    CHECK(event->phase == Phase::Down);
    CHECK(event->pressure == doctest::Approx(0.8));
    CHECK(event->tiltX == -42);
    CHECK(event->tiltY == 12);
    CHECK(absolute(event->x) == 32768);
    CHECK(absolute(event->y) == 65535);
    CHECK(absolute(0) == 0);
    CHECK_FALSE(parse("pointer move pen 0 0 NaN 0 0"));
    CHECK_FALSE(parse("pointer move touch 0 0 0 91 0"));
    CHECK_FALSE(parse("move_abs -0.1 0.25"));
    CHECK_FALSE(parse("move_rel 121 0"));
    CHECK_FALSE(parse("button middle up"));
    CHECK_FALSE(parse("hello ipad unwanted"));
    CHECK(parse("scroll 0 -120").has_value());
    CHECK(parse("hello ipad")->client == Client::IPad);
}

TEST_CASE("Controller collapses once and remains connected across view changes") {
    using notch_tabs::Tab;
    controller_session::State connection;
    notch_tabs::Transition views;
    const ui_motion::Clock::time_point now{};
    CHECK_FALSE(connection.observe(false));
    CHECK(views.update(true, Tab::Controller, now) == 1.0f);
    REQUIRE(connection.observe(true));
    CHECK(views.update(false, Tab::Controller, now) == 1.0f);
    CHECK(views.update(true, Tab::Controller, now) == 1.0f);
    CHECK(views.update(true, Tab::Shelf, now) == doctest::Approx(0.55));
    CHECK(connection.connected());
    CHECK_FALSE(connection.observe(true));
    CHECK_FALSE(connection.observe(false));
    CHECK_FALSE(connection.connected());
    CHECK(connection.observe(true));
}

TEST_CASE("Controller pairing timeout cannot terminate an authenticated connection") {
    controller_session::Pairing authenticated;
    CHECK(authenticated.connect());
    CHECK_FALSE(authenticated.expire());
    CHECK_FALSE(authenticated.connect());
    controller_session::Pairing timedOut;
    CHECK(timedOut.expire());
    CHECK_FALSE(timedOut.connect());
}

TEST_CASE("Controller HTTP upgrade recognizes a token list and keeps fixed asset routes") {
    CHECK(transfer_request::headerContains("keep-alive, Upgrade", "upgrade"));
    CHECK_FALSE(transfer_request::headerContains("not-upgrade", "upgrade"));
    const auto request = transfer_request::parse(
        "GET /abc/controller-socket HTTP/1.1\r\nHost: 192.168.1.1\r\n"
        "Origin: https://192.168.1.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n");
    REQUIRE(request);
    CHECK(request->socketVersion == "13");
    CHECK(request->socketKey == "dGhlIHNhbXBsZSBub25jZQ==");
    CHECK(transfer_request::parse("GET /abc/manifest.webmanifest HTTP/1.1\r\nHost: local\r\n\r\n").has_value());
    CHECK_FALSE(transfer_request::parse("GET /abc/../manifest.webmanifest HTTP/1.1\r\nHost: local\r\n\r\n"));
}

TEST_CASE("Lyrics cache retains results and misses but not retryable errors") {
    using Status = Lyrics::Status;
    lyrics_cache::Cache cache;
    cache.remember(L"Track", L"Artist", 180, Status::Ready, {{1, L"Line", {}}});
    cache.remember(L"Missing", L"Artist", 0, Status::Missing, {});
    cache.remember(L"Offline", L"Artist", 180, Status::Unavailable, {});
    const auto* hit = cache.find(L"Track", L"Artist", 180.25);
    REQUIRE(hit);
    CHECK(hit->status == Status::Ready);
    REQUIRE(hit->lines.size() == 1);
    CHECK(hit->lines.front().text == L"Line");
    const auto* miss = cache.find(L"Missing", L"Artist", 0);
    REQUIRE(miss);
    CHECK(miss->status == Status::Missing);
    CHECK_FALSE(cache.find(L"Track", L"Artist", 200));
    CHECK_FALSE(cache.find(L"Track", L"Different artist", 180));
    CHECK_FALSE(cache.find(L"Offline", L"Artist", 180));
    for (unsigned i = 0; i < 32; ++i)
        cache.remember(std::to_wstring(i), L"Artist", 0, Status::Missing, {});
    CHECK_FALSE(cache.find(L"Missing", L"Artist", 0));
}

TEST_CASE("LRCLIB identifies NotchDock with the build version and repository") {
    const std::wstring_view agent = lyrics_cache::userAgent;
    CHECK(agent.starts_with(L"NotchDock/" NOTCHDOCK_VERSION));
    CHECK(agent.find(L"https://github.com/ObdachloserAffe/NotchDock") != std::wstring_view::npos);
}

TEST_CASE("Every Notch tab first opens fully opaque and only an open-tab change fades") {
    using namespace std::chrono_literals;
    using notch_tabs::Tab;
    const ui_motion::Clock::time_point start{};
    for (const auto first : {Tab::Media, Tab::Shelf, Tab::Clipboard, Tab::Widgets, Tab::Controls, Tab::Launcher, Tab::Call, Tab::Controller}) {
        notch_tabs::Transition state;
        const auto second = first == Tab::Launcher ? Tab::Media : Tab::Launcher;
        CHECK(state.update(false, Tab::Media, start) == 1.0f);
        CHECK(state.update(false, first, start + 40ms) == 1.0f);
        CHECK(state.update(true, first, start + 185ms) == 1.0f);
        CHECK_FALSE(state.active(start + 185ms));
        CHECK(state.update(true, second, start + 200ms) == doctest::Approx(0.55));
        const auto part = state.update(true, second, start + 250ms);
        CHECK(part > 0.55f);
        CHECK(part < 1.0f);
        CHECK(state.update(true, second, start + 305ms) == 1.0f);
        CHECK_FALSE(state.active(start + 305ms));
        CHECK(state.update(true, first, start + 310ms) == doctest::Approx(0.55));
        CHECK(state.update(false, first, start + 320ms) == 1.0f);
        CHECK_FALSE(state.active(start + 320ms));
        CHECK(state.update(true, second, start + 500ms) == 1.0f);
    }
}

TEST_CASE("Karaoke selects text ranges from playback time and respects reduced motion") {
    constexpr Lyrics::Word words[]{{0, 1.0}, {4, 2.0}};
    const auto before = lyrics_view::highlightWords(words, 8, 0.5, true);
    CHECK_FALSE(before.current.has_value());
    CHECK(before.upcoming == 0);
    const auto during = lyrics_view::highlightWords(words, 8, 1.06, true);
    REQUIRE(during.current.has_value());
    CHECK(*during.current == 0);
    CHECK(during.upcoming == 4);
    CHECK(during.emphasis == doctest::Approx(0.5));
    const auto reduced = lyrics_view::highlightWords(words, 8, 2.0, false);
    REQUIRE(reduced.current.has_value());
    CHECK(*reduced.current == 4);
    CHECK(reduced.upcoming == 8);
    CHECK(reduced.emphasis == 1.0f);
}

TEST_CASE("Lyrics wrap the focus without ellipsis and skip a partly visible neighbor") {
    using Microsoft::WRL::ComPtr;
    ComPtr<IDWriteFactory> factory;
    REQUIRE(SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(factory.GetAddressOf()))));
    ComPtr<IDWriteTextFormat> format;
    REQUIRE(SUCCEEDED(factory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_MEDIUM,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13.0f, L"", format.GetAddressOf())));
    const Lyrics::Line lines[]{{0, L"one two three four five six", {}}, {10, std::wstring(400, L'A'), {}}};
    constexpr lyrics_view::Viewport view{0, 0, 95, 160};
    lyrics_view::State state;
    const auto frame = state.prepare(lines, {2, 20, 1, false, false, false}, view, *factory.Get(), *format.Get(), {});
    REQUIRE(frame.rows.size() == 1);
    const auto& row = frame.rows.front();
    CHECK(row.focused);
    CHECK(view.includes(row.y, row.height));
    DWRITE_TEXT_METRICS metrics{};
    REQUIRE(SUCCEEDED(row.layout->GetMetrics(&metrics)));
    CHECK(metrics.lineCount > 1);
    DWRITE_TRIMMING trimming{};
    ComPtr<IDWriteInlineObject> sign;
    REQUIRE(SUCCEEDED(row.layout->GetTrimming(&trimming, sign.GetAddressOf())));
    CHECK(trimming.granularity == DWRITE_TRIMMING_GRANULARITY_NONE);
    CHECK_FALSE(sign);
}

TEST_CASE("Camera frame waits separate a delivered sample, timeout and stop request") {
    using namespace device_lifecycle;
    std::mutex mutex;
    std::unique_lock lock(mutex);
    std::condition_variable_any signal;
    std::stop_source stop;
    const auto expired = std::chrono::steady_clock::now();
    CHECK(waitFor(signal, lock, stop.get_token(), expired, [] { return true; }) == Wait::Ready);
    CHECK(waitFor(signal, lock, stop.get_token(), expired, [] { return false; }) == Wait::TimedOut);
    stop.request_stop();
    CHECK(waitFor(signal, lock, stop.get_token(), expired, [] { return false; }) == Wait::Cancelled);
    CHECK(waitFor(signal, lock, stop.get_token(), expired, [] { return true; }) == Wait::Cancelled);
}

TEST_CASE("Recorder keeps partial frames after device loss or failed finalization") {
    using namespace device_lifecycle;
    CHECK(recordingResult(true, false, false) == Recording::Incomplete);
    CHECK(recordingResult(true, false, true) == Recording::Incomplete);
    CHECK(recordingResult(true, true, true) == Recording::Saved);
    CHECK(recordingResult(false, false, true) == Recording::Cancelled);
    CHECK(recordingResult(false, false, false) == Recording::Failed);
}

TEST_CASE("Expanded Notch and QR completion action fit a small monitor at 100 to 200 percent") {
    using namespace work_area_layout;
    for (double dpiScale : {1.0, 1.5, 2.0}) {
        const RECT work{-1366, 24, 0, 728};
        const LONG margin = pixels(8, dpiScale);
        for (const LONG top : {0L, margin}) {
            const auto available = inset(work, margin, top);
            const double scale = fitScale(available, 688, 466, dpiScale);
            const auto bounds = place(available, {pixels(688, scale), pixels(466, scale)},
                                      pixels(228, scale), false);
            CHECK(bounds.left >= work.left + margin);
            CHECK(bounds.top == work.top + top);
            CHECK(bounds.right <= work.right - margin);
            CHECK(bounds.bottom <= work.bottom - margin);
            CHECK(pixels(448, scale) < bounds.bottom - bounds.top);
            CHECK(pixels(671, scale) < bounds.right - bounds.left);
            if (dpiScale == 1.0) CHECK(scale == dpiScale);
            else CHECK(scale < dpiScale);
        }
    }
}

TEST_CASE("Settings stay centered with controls and glass shadow inside the work area") {
    using namespace work_area_layout;
    for (const RECT work : {RECT{0, 0, 1366, 728}, RECT{100, -500, 900, 0}}) {
        for (double dpiScale : {1.0, 1.5, 2.0}) {
            const LONG margin = pixels(8, dpiScale) + 1;
            const auto available = inset(work, margin, margin);
            const double scale = fitScale(available, 662 + 16, 439 + 16, dpiScale);
            const LONG shadow = pixels(8, scale);
            const auto bounds = place(available, {pixels(662, scale) + 2 * shadow,
                                                  pixels(439, scale) + 2 * shadow});
            CHECK(bounds.left >= work.left + margin - 1);
            CHECK(bounds.right <= work.right - margin + 1);
            CHECK(bounds.top >= work.top + margin - 1);
            CHECK(bounds.bottom <= work.bottom - margin + 1);
            CHECK(std::abs((bounds.left + bounds.right) - (work.left + work.right)) <= 1);
            CHECK(std::abs((bounds.top + bounds.bottom) - (work.top + work.bottom)) <= 1);
        }
    }
}

TEST_CASE("Tray icon registers once, retries failures, and returns after Explorer recreation") {
    static std::vector<DWORD> calls;
    static bool permitAdd, permitVersion;
    calls.clear();
    permitAdd = permitVersion = false;
    TrayIcon icon(+[](DWORD command, NOTIFYICONDATAW* data) -> BOOL {
        calls.push_back(command);
        CHECK(data->uID == TrayIcon::id);
        CHECK(std::wstring_view(data->szTip) == L"NotchDock");
        if (command == NIM_ADD || command == NIM_MODIFY) return permitAdd;
        if (command == NIM_SETVERSION) return permitVersion;
        return TRUE;
    });
    const auto window = reinterpret_cast<HWND>(static_cast<UINT_PTR>(10));
    const auto image = reinterpret_cast<HICON>(static_cast<UINT_PTR>(20));
    CHECK_FALSE(icon.add(window, image, WM_APP));
    CHECK_FALSE(icon.accepts(1, WM_LBUTTONUP));
    permitAdd = true;
    CHECK(icon.add(window, image, WM_APP));
    CHECK(icon.add(window, image, WM_APP));
    CHECK_FALSE(icon.usesModernEvents());
    CHECK(icon.accepts(1, WM_LBUTTONUP));
    icon.shellRecreated();
    permitVersion = true;
    CHECK(icon.add(window, image, WM_APP));
    CHECK(icon.usesModernEvents());
    CHECK(icon.accepts(0, MAKELPARAM(WM_CONTEXTMENU, 1)));
    CHECK_FALSE(icon.accepts(0, MAKELPARAM(WM_CONTEXTMENU, 2)));
    icon.remove();
    icon.remove();
    const std::vector<DWORD> expected{NIM_ADD, NIM_MODIFY, NIM_ADD, NIM_SETVERSION, NIM_ADD, NIM_SETVERSION, NIM_DELETE};
    CHECK(calls == expected);
}

TEST_CASE("Tray flyout anchors above the button and stays within the monitor work area") {
    const RECT work{-1280, 0, 0, 760};
    const auto centered = tray_flyout::above(work, {-260, 730, -230, 760}, {200, 150}, 4);
    CHECK(centered.x == -345);
    CHECK(centered.y == 576);
    const auto right = tray_flyout::above(work, {-30, 730, 0, 760}, {200, 150}, 4);
    CHECK(right.x == -200);
    const auto left = tray_flyout::above(work, {-1280, 100, -1250, 120}, {200, 150}, 4);
    CHECK(left.x == -1280);
    CHECK(left.y == 0);
}

TEST_CASE("Taskbar recovery uses the current Explorer window independently from prior settings") {
    const auto replacement = reinterpret_cast<HWND>(static_cast<UINT_PTR>(2));
    CHECK(dock_recovery::taskbarToShow(true, replacement) == replacement);
    CHECK(dock_recovery::taskbarToShow(false, replacement) == nullptr);
    CHECK(dock_recovery::taskbarToShow(true, nullptr) == nullptr);
    CHECK(dock_recovery::restoreAutoHide(true, 0, ABS_AUTOHIDE));
    CHECK_FALSE(dock_recovery::restoreAutoHide(false, 0, ABS_AUTOHIDE));
    CHECK_FALSE(dock_recovery::restoreAutoHide(true, ABS_AUTOHIDE, ABS_AUTOHIDE));
    CHECK_FALSE(dock_recovery::restoreAutoHide(true, 0, 0));
}

TEST_CASE("Work-area recovery requires the same primary display and a still-owned work area") {
    const dock_recovery::WorkArea saved{
        {0, 0, 1920, 1080}, {0, 0, 1920, 1040}, {0, 0, 1920, 1080}, L"DISPLAY1"};
    MONITORINFOEXW current{};
    current.rcMonitor = saved.monitor;
    current.rcWork = saved.extended;
    current.dwFlags = MONITORINFOF_PRIMARY;
    wcscpy_s(current.szDevice, L"DISPLAY1");
    CHECK(dock_recovery::restoreWorkArea(saved, current));
    current.rcWork.bottom = 1060;
    CHECK_FALSE(dock_recovery::restoreWorkArea(saved, current));
    current.rcWork = saved.extended;
    current.rcMonitor.right = 2560;
    CHECK_FALSE(dock_recovery::restoreWorkArea(saved, current));
    current.rcMonitor = saved.monitor;
    wcscpy_s(current.szDevice, L"DISPLAY2");
    CHECK_FALSE(dock_recovery::restoreWorkArea(saved, current));
    wcscpy_s(current.szDevice, L"DISPLAY1");
    current.dwFlags = 0;
    CHECK_FALSE(dock_recovery::restoreWorkArea(saved, current));
}

TEST_CASE("Phone policy requires one-session consent on unknown and public networks") {
    using namespace phone_security;
    Settings prefs{};
    constexpr Action untrusted[][2]{{Action::Ask, Action::Strict}, {Action::Block, Action::Block},
                                    {Action::Strict, Action::Strict}};
    for (const auto network : {Network::Unknown, Network::Public, Network::Private, Network::Domain}) {
        for (const auto mode : {PublicMode::Ask, PublicMode::Block, PublicMode::AllowStrict}) {
            for (const bool permitted : {false, true}) {
                CAPTURE(static_cast<int>(network));
                CAPTURE(static_cast<int>(mode));
                CAPTURE(permitted);
                prefs.publicMode = mode;
                const bool local = network == Network::Private || network == Network::Domain;
                CHECK(decide(network, prefs, permitted) ==
                      (local ? Action::Normal : untrusted[static_cast<int>(mode)][permitted]));
            }
        }
    }
    CHECK(decide(Network::Private, {PublicMode::Block, StrictMode::On}) == Action::Strict);
    CHECK(decide(Network::Unknown, {PublicMode::AllowStrict, StrictMode::Off}) == Action::Strict);
    CHECK(changed(Network::Private, Network::Public));
    CHECK(changed(Network::Private, Network::Unknown));
    CHECK_FALSE(changed(Network::Private, Network::Private));
}

TEST_CASE("Strict transfers require confirmation, limit peers and end their budget after one file") {
    using namespace phone_security;
    CHECK(mayAuthorize(true, true, true));
    CHECK_FALSE(mayAuthorize(true, true, false));
    CHECK_FALSE(mayAuthorize(true, false, true));
    CHECK(mayAuthorize(false, true, false));
    CHECK(peerAllowed(true, false, 1, 2));
    CHECK(peerAllowed(true, true, 1, 1));
    CHECK_FALSE(peerAllowed(true, true, 1, 2));
    constexpr auto strict = limits(true);
    CHECK(strict.minutes == 2);
    CHECK(strict.digits == 8);
    CHECK(strict.failures == 3);
    CHECK(withinBudget(strict, 0, 0, strict.bytes));
    CHECK_FALSE(withinBudget(strict, 0, 1, 1));
    CHECK_FALSE(withinBudget(strict, 0, 0, strict.bytes + 1));
    CHECK_FALSE(withinBudget(limits(false), UINT64_MAX, 0, 10));
}

TEST_CASE("Phone uploads reject executable extensions and stream names") {
    using phone_security::allowedFile;
    for (auto file : {L"tool.EXE", L"foto.jpg.exe", L"report.docm . ", L"package.MSIX",
                      L"test.cmd.", L"image.iso ", L"datei.txt:evil.exe"})
        CHECK_FALSE(allowedFile(file, false));
    CHECK(allowedFile(L"photo.jpeg", false));
    CHECK(allowedFile(L"tool.exe", true));
    CHECK_FALSE(allowedFile(L"datei.txt:evil.exe", true));
    CHECK(transfer_filenames::uploadName("datei.txt%3Aevil.exe", true).empty());
}

TEST_CASE("Additional active Windows and Office file extensions are blocked") {
    for (const std::wstring_view extension : {L"pif", L"scf", L"chm", L"wsc", L"wsh", L"xll", L"xlam",
        L"dotm", L"potm", L"ppam", L"ppsm", L"sldm", L"msp", L"mst", L"inf", L"gadget",
        L"application", L"appref-ms", L"diagcab", L"library-ms", L"search-ms",
        L"searchconnector-ms", L"settingcontent-ms"}) {
        const auto lower = std::wstring(L"file.") + std::wstring(extension);
        auto upper = lower;
        std::ranges::transform(upper, upper.begin(), [](wchar_t ch) {
            return ch >= L'a' && ch <= L'z' ? static_cast<wchar_t>(ch - (L'a' - L'A')) : ch;
        });
        CHECK_FALSE(phone_security::allowedFile(lower, false));
        CHECK_FALSE(phone_security::allowedFile(upper + L" . ", false));
        CHECK(phone_security::allowedFile(upper + L" . ", true));
    }
}

TEST_CASE("Deterministic phone HTTP mutations preserve parser and basename invariants") {
    constexpr std::string_view seeds[]{
        "POST /token/upload HTTP/1.1\r\nHost: local\r\nOrigin: https://local\r\n"
        "X-NotchDock-Filename: photo.jpg\r\nContent-Length: 4\r\n\r\nFILE",
        "GET /token/../upload HTTP/1.1\r\nHost: local\r\nHost: other\r\n\r\n",
        "POST /token/upload HTTP/1.1\r\nHost: local\r\n"
        "Content-Type: multipart/form-data; boundary=a\r\nContent-Length: 26\r\n\r\n--a\r\n",
        "POST /token/upload HTTP/1.1\r\nHost: local\r\nContent-Length: 1\r\n\r\nTOOLONG"
    };
    std::mt19937 random(0x4e6f7463);
    for (unsigned i = 0; i < 4096; ++i) {
        std::string request(seeds[random() % std::size(seeds)]);
        switch (random() % 3) {
        case 0: request.resize(random() % request.size()); break;
        case 1: request[random() % request.size()] = static_cast<char>(random() & 255); break;
        case 2: request.insert(random() % request.size(), random() % 8400, 'x'); break;
        }
        const auto parsed = transfer_request::parse(request);
        if (!parsed) continue;
        CHECK(parsed->target.find("..") == parsed->target.npos);
        CHECK(parsed->body.size() <= parsed->contentLength.value_or(0));
        if (!parsed->filename.empty()) {
            const auto name = transfer_filenames::uploadName(parsed->filename, true);
            CHECK(name.find_first_of(L"/\\:") == name.npos);
            CHECK(name != L".");
            CHECK(name != L"..");
        }
    }
}

TEST_CASE("Phone server selects private networks and accepts only on-link private peers") {
    using namespace transfer_address;
    constexpr auto ip = [](uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
        return (a << 24) | (b << 16) | (c << 8) | d;
    };
    for (auto address : {ip(10,1,2,3), ip(172,16,0,1), ip(172,20,10,2), ip(172,31,255,255),
                         ip(192,168,1,5), ip(169,254,1,1)}) CHECK(local(address));
    for (auto address : {ip(172,15,0,1), ip(172,32,0,1), ip(8,8,8,8)}) CHECK_FALSE(local(address));
    CHECK(peerAllowed(ip(172,20,10,2), ip(172,20,10,1), 28));
    CHECK_FALSE(peerAllowed(ip(172,20,10,2), ip(172,20,10,17), 28));
    CHECK_FALSE(peerAllowed(ip(172,20,10,2), ip(172,15,0,1), 7));
    CHECK_FALSE(peerAllowed(ip(10,1,2,3), ip(10,1,2,4), 0));
    CHECK_FALSE(peerAllowed(ip(10,1,2,3), ip(10,1,2,4), 33));
    CHECK(adapterPriority(true, true, true, false) > adapterPriority(true, false, true, false));
    CHECK(adapterPriority(true, false, false, false) > adapterPriority(false, true, false, false));
    CHECK(adapterPriority(true, false, true, false) > adapterPriority(true, false, true, true));
}

TEST_CASE("HTTPS link and plaintext hint use the selected authority without leaking a session path") {
    using namespace transfer_address;
    constexpr std::string_view authority = "172.20.10.2:53001", token = "sessionToken";
    constexpr std::string_view origin = "https://172.20.10.2:53001";
    CHECK(httpsLink(authority, token) == "https://172.20.10.2:53001/sessionToken/");
    CHECK(matchesOrigin(authority, origin, true, authority, origin));
    CHECK(matchesOrigin(authority, "", false, authority, origin));
    CHECK_FALSE(matchesOrigin("172.20.10.2", origin, true, authority, origin));
    CHECK_FALSE(matchesOrigin(authority, "http://172.20.10.2:53001", true, authority, origin));
    CHECK_FALSE(matchesOrigin(authority, "", true, authority, origin));
    const auto response = httpsRequired(authority);
    CHECK(response.starts_with("HTTP/1.1 400 Bad Request\r\n"));
    CHECK(response.ends_with("\r\n\r\nBitte https://172.20.10.2:53001/ verwenden"));
    CHECK(response.find(token) == response.npos);
    CHECK(response.find("Set-Cookie") == response.npos);
    CHECK(response.find("Location:") == response.npos);
}

TEST_CASE("Phone device tokens use 256 random bits and SHA-256") {
    using namespace phone_devices;
    const auto first = randomToken(), second = randomToken();
    REQUIRE(first.size() == 64);
    REQUIRE(second.size() == 64);
    CHECK(first != second);
    const auto hash = tokenHash(first), other = tokenHash(second);
    REQUIRE(hash);
    REQUIRE(other);
    CHECK(equal(*hash, *tokenHash(first)));
    CHECK_FALSE(equal(*hash, *other));
    CHECK_FALSE(tokenHash("too short"));
    CHECK_FALSE(tokenHash(std::string(64, 'g')));
}

TEST_CASE("Known devices rotate, can be forgotten, expire and have a fixed budget") {
    using namespace phone_devices;
    std::vector<Device> entries;
    constexpr uint64_t time = 2 * lifetime;
    for (unsigned i = 0; i <= maxDevices; ++i) {
        Device entry{time + i, time + i};
        entry.id[0] = entry.hash[0] = static_cast<unsigned char>(i);
        add(entries, entry);
    }
    REQUIRE(entries.size() == maxDevices);
    CHECK(entries.front().created == time + 1);
    const auto id = entries.front().id, old = entries.front().hash;
    Bytes next{};
    next.back() = 0xFF;
    CHECK(rotate(entries, old, next, time + 20));
    CHECK_FALSE(rotate(entries, old, next, time + 20));
    CHECK_FALSE(find(entries, old));
    REQUIRE(find(entries, next));
    CHECK(entries[*find(entries, next)].used == time + 20);
    CHECK(remove(entries, id));
    CHECK_FALSE(find(entries, next));
    purge(entries, time + lifetime + 2);
    CHECK(entries.size() == maxDevices - 2);
    CHECK(remove(entries, std::nullopt));
    CHECK(entries.empty());
}

TEST_CASE("Remembering requires both approvals and authentication failures share one limit") {
    using namespace phone_devices;
    for (bool enabled : {false, true})
        for (bool optedIn : {false, true})
            for (bool approved : {false, true})
                CHECK(canRemember(enabled, optedIn, approved) == (enabled && optedIn && approved));
    Attempts attempts;
    for (unsigned i = 0; i < maxAttempts; ++i) {
        CHECK_FALSE(attempts.locked());
        attempts.fail();
    }
    CHECK(attempts.locked());
    attempts.fail();
    CHECK(attempts.failures == maxAttempts);
}

TEST_CASE("Phone pairing parser limits the device header and rejects duplicate credentials") {
    const auto parse = [](std::string_view fields) {
        return transfer_request::parse("POST /secret/device HTTP/1.1\r\nHost: local\r\n" +
                                       std::string(fields) + "\r\n");
    };
    const auto missing = parse("");
    REQUIRE(missing);
    CHECK(missing->device.empty());
    CHECK_FALSE(parse("X-NotchDock-Device: \r\n"));
    CHECK_FALSE(parse("X-NotchDock-Device: aa\r\nx-notchdock-device: bb\r\n"));
    CHECK_FALSE(parse("X-NotchDock-Device: " + std::string(65, 'f') + "\r\n"));
    const std::string header = "X-NotchDock-Device: " + std::string(64, 'f') + "\r\n";
    REQUIRE(parse(header));
    CHECK(parse(header)->device.size() == 64);
    CHECK_FALSE(parse("X-NotchDock-Remember: 0\r\n"));
}

TEST_CASE("Desktop clock always formats weekdays, dates and times in English") {
    using namespace desktop_clock;
    CHECK(weekdayName(0) == L"SUNDAY");
    CHECK(weekdayName(4) == L"THURSDAY");
    CHECK(weekdayName(7).empty());
    CHECK(formatDate(4, 12, 2026) == L"4 DECEMBER, 2026.");
    CHECK(formatDate(14, 9, 2018) == L"14 SEPTEMBER, 2018.");
    CHECK(formatDate(1, 0, 2026).empty());
    CHECK(formatDate(1, 13, 2026).empty());
    CHECK(formatTime(11, 14) == L"- 11:14 AM -");
    CHECK(formatTime(21, 5) == L"- 9:05 PM -");
    CHECK(formatTime(0, 0) == L"- 12:00 AM -");
    CHECK(formatTime(12, 0) == L"- 12:00 PM -");
}

TEST_CASE("Desktop clock covers exactly the letters of all seven weekdays") {
    using namespace desktop_clock;
    constexpr std::wstring_view required = L"ADEFHIMNORSTUWY";
    for (const auto style : {clockStyle, boldStyle}) {
        const auto table = makeGlyphs(style);
        for (const auto word : weekdays) {
            CHECK(std::ranges::all_of(word, [&table](wchar_t letter) { return findGlyph(letter, table) != nullptr; }));
            float advance{};
            for (size_t i = 0; i < word.size(); ++i) {
                if (const auto* glyph = findGlyph(word[i], table)) advance += glyph->advance * style.widthScale;
                if (i) {
                    const float gap = letterGap(word[i-1], word[i], style);
                    CHECK(gap > style.stroke / dayHeight);
                    advance += gap;
                }
            }
            CHECK(advance * dayHeight <= width - 24);
        }
        for (const auto letter : required) CHECK(findGlyph(letter, table) != nullptr);
        for (const auto& glyph : table)
            CHECK(required.find(glyph.letter) != required.npos);
    }
    CHECK(glyphs.size() == required.size());
    CHECK(findGlyph(L'C') == nullptr);
}

namespace {

constexpr float geometryTolerance = 0.0001f;

desktop_clock::Point sampleStroke(const desktop_clock::Segment& segment, float fraction) {
    using namespace desktop_clock;
    if (fraction == 0) return segment.from;
    if (fraction == 1) return segment.to;
    if (segment.kind == SegmentKind::Line)
        return {std::lerp(segment.from.x, segment.to.x, fraction), std::lerp(segment.from.y, segment.to.y, fraction)};
    const Point center{(segment.from.x + segment.to.x) / 2, (segment.from.y + segment.to.y) / 2};
    const float sweep = segment.kind == SegmentKind::Clockwise ? 1 : -1;
    const auto angle = std::atan2(segment.from.y - center.y, segment.from.x - center.x) +
        sweep * std::numbers::pi_v<float> * fraction;
    return {center.x + segment.radius * std::cos(angle), center.y + segment.radius * std::sin(angle)};
}

float orientation(desktop_clock::Point a, desktop_clock::Point b, desktop_clock::Point c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

bool unintendedIntersection(desktop_clock::Point a, desktop_clock::Point b,
                            desktop_clock::Point c, desktop_clock::Point d) {
    const float ac = orientation(a, b, c), ad = orientation(a, b, d);
    const float ca = orientation(c, d, a), cb = orientation(c, d, b);
    const auto opposite = [](float x, float y) {
        return (x < -geometryTolerance && y > geometryTolerance) || (y < -geometryTolerance && x > geometryTolerance);
    };
    if (opposite(ac, ad) && opposite(ca, cb)) return true;
    if (std::max({std::abs(ac), std::abs(ad), std::abs(ca), std::abs(cb)}) > geometryTolerance) return false;
    const auto overlap = [](float p, float q, float r, float s) {
        return std::min(std::max(p, q), std::max(r, s)) - std::max(std::min(p, q), std::min(r, s));
    };
    return overlap(a.x,b.x,c.x,d.x) > geometryTolerance || overlap(a.y,b.y,c.y,d.y) > geometryTolerance;
}

}

TEST_CASE("Clock stencil gaps stay open at the target width and stroke") {
    using namespace desktop_clock;
    for (const auto style : {clockStyle, boldStyle}) {
        const auto table = makeGlyphs(style);
        const auto expected = doctest::Approx(style.stroke * style.gapInStrokes);
        const auto& d = findGlyph(L'D', table)->segments;
        const auto& s = findGlyph(L'S', table)->segments;
        const auto& u = findGlyph(L'U', table)->segments;
        CHECK((d[2].from.x - d[1].to.x) * dayHeight * style.widthScale == expected);
        CHECK((s[0].from.x - s[1].from.x) * dayHeight * style.widthScale == expected);
        CHECK((u[1].from.y - u[0].to.y) * dayHeight == expected);
    }
}

TEST_CASE("Clock strokes stay on their grid and meet only at intentional joins") {
    using namespace desktop_clock;
    for (const auto style : {clockStyle, boldStyle, LetterStyle{clockStyle.stroke, clockStyle.gapInStrokes,
                                                               clockStyle.tracking, clockStyle.widthScale, EndCap::Round}}) {
        const auto table = makeGlyphs(style);
        for (const auto& glyph : table) {
            CAPTURE(glyph.letter);
            for (size_t i = 0; i < glyph.count; ++i) {
                const auto& segment = glyph.segments[i];
                const int samples = segment.kind == SegmentKind::Line ? 1 : 24;
                CHECK(segment.from != segment.to);
                if (samples > 1)
                    CHECK(std::hypot(segment.to.x - segment.from.x, segment.to.y - segment.from.y)
                          == doctest::Approx(2 * segment.radius));
                else
                    CHECK((segment.from.x == segment.to.x || segment.from.y == segment.to.y ||
                           std::abs(segment.to.x - segment.from.x) == doctest::Approx(std::abs(segment.to.y - segment.from.y))));
                for (int step = 0; step <= samples; ++step) {
                    const auto p = sampleStroke(segment, step / static_cast<float>(samples));
                    CHECK((p.x >= -geometryTolerance && p.x <= glyph.advance + geometryTolerance &&
                           p.y >= -geometryTolerance && p.y <= 1 + geometryTolerance));
                }
                for (size_t j = i + 1; j < glyph.count; ++j) {
                    const auto& other = glyph.segments[j];
                    const int steps = other.kind == SegmentKind::Line ? 1 : 24;
                    bool overlap = false;
                    for (int k = 0; k < samples && !overlap; ++k)
                        for (int l = 0; l < steps && !overlap; ++l)
                            overlap = unintendedIntersection(sampleStroke(segment, k / static_cast<float>(samples)),
                                sampleStroke(segment, (k + 1) / static_cast<float>(samples)),
                                sampleStroke(other, l / static_cast<float>(steps)),
                                sampleStroke(other, (l + 1) / static_cast<float>(steps)));
                    CHECK_FALSE(overlap);
                }
            }
        }
    }
}

TEST_CASE("Upload names decode UTF-8 and replace forbidden characters") {
    using transfer_filenames::uploadName;
    CHECK(uploadName("Gr%C3%BCn%20%2F%20Plan.txt") == L"Gr\u00FCn _ Plan.txt");
    CHECK(uploadName("device%3Astream.txt") == L"device_stream.txt");
    CHECK(uploadName("notes.txt.%20") == L"notes.txt");
    CHECK(uploadName("con.txt") == L"_con.txt");
    CHECK(uploadName("LPT%C2%B2.txt") == L"_LPT\u00B2.txt");
}

TEST_CASE("Upload names reject invalid encoding and enforce size limits") {
    using transfer_filenames::uploadName;
    for (const auto name : {"", "%", "%ZZ", "%FF", ".."}) CHECK(uploadName(name).empty());
    CHECK(uploadName(std::string(180, 'x')).size() == 180);
    CHECK(uploadName(std::string(181, 'x')).empty());
    CHECK(uploadName(std::string(4097, 'x')).empty());
}

TEST_CASE("Download filenames use uppercase byte-wise percent encoding") {
    CHECK(transfer_filenames::encodeFilename("A-z_0.txt") == "A-z_0.txt");
    CHECK(transfer_filenames::encodeFilename("a+b \xC3\xBC;") == "a%2Bb%20%C3%BC%3B");
}

TEST_CASE("LRC parser sorts timestamps and preserves equal-timestamp order") {
    const auto lines = Lyrics::parse(L"[ar:artist]\r\n[00:02.5][00:01.25]First\r\n"
                                     L"[00:01:25]Second\n[01:00]Last");
    REQUIRE(lines.size() == 4);
    CHECK(lines[0].at == doctest::Approx(1.25));
    CHECK(lines[0].text == L"First");
    CHECK(lines[1].at == doctest::Approx(1.25));
    CHECK(lines[1].text == L"Second");
    CHECK(lines[2].at == doctest::Approx(2.5));
    CHECK(lines[3].at == doctest::Approx(60));
}

TEST_CASE("LRC parser skips invalid timestamps and retains an empty timed line") {
    const auto lines = Lyrics::parse(L"[00:60]bad\n[00:01.bad]bad\n[broken\n[00:00]");
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().at == 0);
    CHECK(lines.front().text.empty());
}

TEST_CASE("Enhanced LRC preserves explicit word timing and visible text") {
    const auto lines = Lyrics::parse(
        L"[00:10][00:30]<00:10.20>One two <00:11.20>three<00:12.00>\n"
        L"[00:40]Keep <literal> text");
    REQUIRE(lines.size() == 3);
    CHECK(lines[0].text == L"One two three");
    CHECK(lines[2].text == L"Keep <literal> text");
    for (size_t i = 0; i < 2; ++i) {
        const auto words = Lyrics::timeWords(lines[i], lines[i].at + 8.0);
        REQUIRE(words.size() == 3);
        CHECK(words[0].at == doctest::Approx(lines[i].at + 0.20));
        CHECK(words[1].at == doctest::Approx(lines[i].at + 0.70));
        CHECK(words[2].at == doctest::Approx(lines[i].at + 1.20));
        CHECK(words[2].offset == 8);
    }
}

TEST_CASE("Plain LRC estimates words without stretching across an instrumental gap") {
    const auto lines = Lyrics::parse(L"[00:10] One  two three\n[00:30]");
    REQUIRE(lines.size() == 2);
    const auto words = Lyrics::timeWords(lines[0], lines[1].at);
    REQUIRE(words.size() == 3);
    CHECK(words[0].offset == 1);
    CHECK(words[1].offset == 6);
    CHECK(words[0].at == doctest::Approx(10));
    CHECK(words[2].at == doctest::Approx(10 + 2.0 * 5.65 / 3.0));
    CHECK(Lyrics::timeWords(lines[1], 40).empty());
}

TEST_CASE("QR byte encoding is deterministic and respects version 3-L capacity") {
    const auto matrix = PhoneShare::encode("http://192.168.1.1/test");
    CHECK(matrix == PhoneShare::encode("http://192.168.1.1/test"));
    CHECK(matrix != PhoneShare::encode("http://192.168.1.1/rest"));
    const auto module = [&](int x, int y) { return matrix[y * PhoneShare::qrSize + x]; };
    for (const int x : {3, 25}) {
        CHECK(module(x, 3));
        CHECK_FALSE(module(x - 2, 3));
        CHECK(module(x - 3, 3));
    }
    CHECK(module(3, 25));
    CHECK(module(22, 22));
    CHECK(std::ranges::any_of(PhoneShare::encode(std::string(53, 'x')), [](bool dark) { return dark; }));
    CHECK(std::ranges::none_of(PhoneShare::encode(std::string(54, 'x')), [](bool dark) { return dark; }));
}

TEST_CASE("Clipboard budget counts payload, preview and title bytes") {
    ClipboardHistory::Entry entry{};
    entry.data.resize(3);
    entry.preview.resize(4);
    entry.title = L"Title";
    entry.detail = L"Info";
    CHECK(clipboard_budget::bytesUsed(entry) == 7 + 9 * sizeof(wchar_t));
}

TEST_CASE("Clipboard budget keeps the newest prefix within count and byte limits") {
    using namespace clipboard_budget;
    const auto bytes = [](size_t value) { return value; };
    CHECK(retainedCount(std::array<size_t, 0>{}, bytes) == 0);
    CHECK(retainedCount(std::array<size_t, maxCount + 1>{}, bytes) == maxCount);
    CHECK(retainedCount(std::array{maxHistory - 1, size_t{1}, size_t{1}}, bytes) == 2);
    CHECK(retainedCount(std::array{maxHistory + 1, size_t{1}}, bytes) == 0);
}

TEST_CASE("Transfer requests accept browser routes and a partially received upload") {
    using transfer_request::parse;
    const auto download = parse("GET /session/0 HTTP/1.1\r\nHost: local\r\nCookie: nd_session=example\r\n\r\n");
    REQUIRE(download);
    CHECK_FALSE(download->post);
    CHECK(download->target == "/session/0");
    const auto pair = parse("POST /session/pair HTTP/1.1\r\nHost: local\r\n"
                            "Origin: http://local\r\nX-NotchDock-Code: 123456\r\nContent-Length: 0\r\n\r\n");
    REQUIRE(pair);
    CHECK(pair->pin == "123456");
    const auto upload = parse("POST /session/upload HTTP/1.1\r\nHost: local\r\n"
                              "Content-Length: \t3 \r\nX-NotchDock-Filename: a.txt\r\n\r\nab");
    REQUIRE(upload);
    CHECK(upload->post);
    CHECK(upload->contentLength == 3);
    CHECK(upload->filename == "a.txt");
    CHECK(upload->body == "ab");
}

TEST_CASE("Transfer requests reject missing, malformed and ambiguous headers") {
    using transfer_request::parse;
    for (const auto fields : {"Host local", "Host : local", ": local", "Host: ",
                             "Host: local\r\n continued", "Host: lo\ncal",
                             "Host: local\r\nhOsT: other",
                             "Host: local\r\nX-NotchDock-Filename: a\r\nx-notchdock-filename: b",
                             "Host: local\r\nContent-Length: 0\r\ncontent-length: 0",
                             "Host: local\r\nContent-Length: +0",
                             "Host: local\r\nContent-Length: 18446744073709551616",
                             "Host: local\r\nTransfer-Encoding: chunked"}) {
        CAPTURE(fields);
        CHECK_FALSE(parse(std::string("POST /session/upload HTTP/1.1\r\n") + fields + "\r\n\r\n"));
    }
    CHECK_FALSE(parse("GET /session HTTP/1.1\r\n\r\n"));
    CHECK_FALSE(parse("GET /session HTTP/1.1\r\nHost: local\r\n"));
    CHECK_FALSE(parse("POST /session/upload HTTP/1.1\r\nHost: local\r\nContent-Length: 1\r\n\r\nab"));
}

TEST_CASE("Transfer requests reject headers beyond the receive limit") {
    const std::string prefix = "GET /session HTTP/1.1\r\nHost: local\r\nX-Padding: ";
    const std::string end = "\r\n\r\n";
    const auto room = transfer_request::maxHeaderBytes - prefix.size() - end.size();
    CHECK(transfer_request::parse(prefix + std::string(room, 'x') + end));
    CHECK_FALSE(transfer_request::parse(prefix + std::string(room + 1, 'x') + end));
}

TEST_CASE("Transfer requests accept only plain transfer paths") {
    for (const auto path : {"/session/../upload", "/session/%2e%2e/upload", "/session/..\\upload",
                           "http://local/session", "/session?q=1"}) {
        CAPTURE(path);
        CHECK_FALSE(transfer_request::parse(std::string("GET ") + path + " HTTP/1.1\r\nHost: local\r\n\r\n"));
    }
}

TEST_CASE("Transfer PIN matching requires all six digits to agree") {
    CHECK(transfer_request::pinMatches("012345", "012345"));
    CHECK_FALSE(transfer_request::pinMatches("112345", "012345"));
    CHECK_FALSE(transfer_request::pinMatches("012344", "012345"));
    CHECK_FALSE(transfer_request::pinMatches("01234", "012345"));
    CHECK_FALSE(transfer_request::pinMatches("0123450", "012345"));
}

#include "lyrics.h"
#include "diagnostics.h"

#include <objbase.h>
#include <winhttp.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace {
using namespace winrt::Windows::Data::Json;
using Status = Lyrics::Status;
using Clock = std::chrono::steady_clock;

struct HttpHandle {
    HINTERNET value{};
    ~HttpHandle() { if (value) WinHttpCloseHandle(value); }
};
struct Request {
    uint64_t track;
    std::wstring title;
    std::wstring artist;
    double duration;
    uint64_t generation;
    unsigned retries{};
};
struct Result {
    uint64_t track;
    Status status{Status::Unavailable};
    std::vector<Lyrics::Line> lines;
    bool transient{};
};

std::wstring percentEncode(std::wstring_view value) {
    if (value.empty() || value.size() > 1024) return {};
    const auto length = static_cast<int>(value.size());
    const int count = WideCharToMultiByte(CP_UTF8, 0, value.data(), length, nullptr, 0, nullptr, nullptr);
    if (!count) return {};
    std::string bytes(static_cast<size_t>(count), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.data(), length, bytes.data(), count, nullptr, nullptr);
    constexpr wchar_t hex[] = L"0123456789ABCDEF";
    std::wstring encoded;
    for (const unsigned char byte : bytes) {
        if ((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
            (byte >= '0' && byte <= '9') || byte == '-' || byte == '_' || byte == '.') {
            encoded += static_cast<wchar_t>(byte);
        } else {
            encoded += L'%';
            encoded += hex[byte >> 4];
            encoded += hex[byte & 15];
        }
    }
    return encoded;
}

bool same(std::wstring_view first, std::wstring_view second) {
    return CompareStringOrdinal(first.data(), static_cast<int>(first.size()), second.data(),
        static_cast<int>(second.size()), TRUE) == CSTR_EQUAL;
}

std::optional<double> timestamp(std::wstring_view s) {
    size_t i{};
    const auto number = [&]() {
        int value{};
        const size_t start = i;
        while (i < s.size() && s[i] >= L'0' && s[i] <= L'9' && i - start < 4) {
            value = value * 10 + (s[i++] - L'0');
        }
        return i == start ? -1 : value;
    };
    const int minutes = number();
    if (minutes < 0 || i == s.size() || s[i++] != L':') return std::nullopt;
    const int seconds = number();
    if (seconds < 0 || seconds > 59) return std::nullopt;
    double result = 60.0 * minutes + seconds;
    if (i == s.size()) return result;
    if (s[i] != L'.' && s[i] != L':') return std::nullopt;
    const auto start = ++i;
    const int fraction = number();
    if (fraction < 0 || i != s.size()) return std::nullopt;
    result += fraction / std::pow(10.0, static_cast<double>(i - start));
    return result;
}

std::chrono::seconds retryAfter(HINTERNET request, std::chrono::seconds fallback) {
    wchar_t header[96]{};
    DWORD length = sizeof(header);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_RETRY_AFTER, WINHTTP_HEADER_NAME_BY_INDEX,
        header, &length, WINHTTP_NO_HEADER_INDEX)) return fallback;
    wchar_t* end{};
    if (*header >= L'0' && *header <= L'9') {
        const auto number = std::wcstoul(header, &end, 10);
        while (std::iswspace(*end)) ++end;
        if (!*end) return std::chrono::seconds(static_cast<long long>(number));
    }
    SYSTEMTIME date{};
    FILETIME due{}, now{};
    if (!WinHttpTimeToSystemTime(header, &date) || !SystemTimeToFileTime(&date, &due)) return fallback;
    GetSystemTimeAsFileTime(&now);
    const auto ticks = [](FILETIME t) { return (uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
    if (ticks(due) <= ticks(now)) return std::chrono::seconds::zero();
    return std::chrono::seconds(std::min<uint64_t>(
        (ticks(due) - ticks(now) + 9999999) / 10000000, MAXDWORD));
}

Result fetch(const Request& request, Clock::time_point& next) {
    Result result{request.track, Status::Unavailable, {}};
    const auto transportFailure = [&] {
        const DWORD code = GetLastError();
        diagnostics::log(diagnostics::Event::LyricsTransport, diagnostics::Domain::Win32, code);
        result.transient = code == ERROR_WINHTTP_TIMEOUT || code == ERROR_WINHTTP_NAME_NOT_RESOLVED ||
            code == ERROR_WINHTTP_CANNOT_CONNECT || code == ERROR_WINHTTP_CONNECTION_ERROR ||
            code == ERROR_WINHTTP_RESEND_REQUEST;
        return result;
    };
    const auto title = percentEncode(request.title);
    const auto artist = percentEncode(request.artist);
    if (title.empty() || artist.empty()) return result;
    // When the lyrics panel is open, LRCLIB receives title and artist via HTTPS.
    const std::wstring path = L"/api/search?track_name=" + title + L"&artist_name=" + artist;
    const HttpHandle session{WinHttpOpen(L"IslandOverlay/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.value) return transportFailure();
    if (!WinHttpSetTimeouts(session.value, 3000, 3500, 3500, 3500)) return transportFailure();
    const HttpHandle connection{WinHttpConnect(session.value, L"lrclib.net", INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!connection.value) return transportFailure();
    const HttpHandle http{WinHttpOpenRequest(connection.value, L"GET", path.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    if (!http.value) return transportFailure();
    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!WinHttpSetOption(http.value, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects))) return transportFailure();
    if (!WinHttpSendRequest(http.value, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(http.value, nullptr)) return transportFailure();
    DWORD status{}, size = sizeof(status);
    if (!WinHttpQueryHeaders(http.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) return transportFailure();
    if (status != 200) {
        diagnostics::log(diagnostics::Event::LyricsHttp, diagnostics::Domain::Http, status);
        result.transient = status == 408 || status == 429 || (status >= 500 && status <= 599);
        if (status == 429 || status == 503) {
            const auto fallback = std::chrono::seconds(status == 429 ? 60 : 0);
            next = Clock::now() + retryAfter(http.value, fallback);
        }
        return result;
    }
    std::string body;
    char buffer[8192];
    for (;;) {
        DWORD count{};
        if (!WinHttpReadData(http.value, buffer, sizeof(buffer), &count)) return transportFailure();
        if (!count) break;
        if (body.size() + count > 1024 * 1024) {
            diagnostics::log(diagnostics::Event::LyricsResponse, diagnostics::Domain::Win32, ERROR_BUFFER_OVERFLOW);
            return result;
        }
        body.append(buffer, count);
    }
    const auto records = JsonArray::Parse(winrt::to_hstring(body));
    double best = 6;
    result.status = Status::Missing;
    for (const auto& record : records) {
        if (record.ValueType() != JsonValueType::Object) continue;
        const auto object = record.GetObject();
        if (!same(object.GetNamedString(L"trackName", L""), request.title) ||
            !same(object.GetNamedString(L"artistName", L""), request.artist)) continue;
        const auto lyrics = object.GetNamedValue(L"syncedLyrics", nullptr);
        if (!lyrics || lyrics.ValueType() != JsonValueType::String) continue;
        const double difference = request.duration > 0
            ? std::abs(object.GetNamedNumber(L"duration", 0) - request.duration) : 0;
        if (difference >= best) continue;
        auto lines = Lyrics::parse(lyrics.GetString());
        if (lines.empty()) continue;
        best = difference;
        result.status = Status::Ready;
        result.lines = std::move(lines);
    }
    return result;
}
}

struct Lyrics::State {
    std::mutex mutex;
    std::condition_variable_any ready;
    std::optional<Request> job;
    std::optional<Result> answer;
    uint64_t generation{};
    HWND window{};
    UINT message{};
    std::jthread worker;

    void run(std::stop_token token) {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        auto availableAt = Clock::now();
        while (!token.stop_requested()) {
            std::unique_lock lock(mutex);
            if (!ready.wait(lock, token, [&] { return job.has_value(); })) break;
            if (Clock::now() < availableAt) {
                ready.wait_until(lock, token, availableAt, [] { return false; });
                if (token.stop_requested() || !job) continue;
            }
            auto request = std::exchange(job, std::nullopt);
            lock.unlock();
            Result result{request->track, Status::Unavailable, {}};
            try {
                if (SUCCEEDED(com)) result = fetch(*request, availableAt);
                else diagnostics::log(diagnostics::Event::LyricsWorker, diagnostics::Domain::HResult, com);
            } catch (const winrt::hresult_error& error) {
                diagnostics::log(diagnostics::Event::LyricsResponse, diagnostics::Domain::HResult, error.code());
                result = {request->track, Status::Unavailable, {}};
            } catch (...) {
                diagnostics::log(diagnostics::Event::LyricsResponse, diagnostics::Domain::Internal, 1);
                result = {request->track, Status::Unavailable, {}};
            }
            availableAt = std::max(availableAt, Clock::now() + std::chrono::milliseconds(400));
            lock.lock();
            if (window && !token.stop_requested() && request->generation == generation) {
                constexpr unsigned maxRetries = 3;
                if (result.transient && request->retries < maxRetries) {
                    availableAt = std::max(availableAt,
                        Clock::now() + std::chrono::seconds(2u << request->retries));
                    ++request->retries;
                    job = std::move(request);
                    result.status = Status::Retrying;
                }
                answer = std::move(result);
                PostMessageW(window, message, 0, 0);
            }
        }
        if (SUCCEEDED(com)) CoUninitialize();
    }
};

Lyrics::Lyrics() = default;
Lyrics::~Lyrics() { stop(); }

void Lyrics::lookup(HWND window, UINT message, uint64_t track, std::wstring_view title,
                    std::wstring_view artist, double duration) {
    if (title.empty() || artist.empty()) {
        currentStatus = Status::Idle;
        currentLines.clear();
        hasRequest = false;
        if (state) {
            const std::lock_guard lock(state->mutex);
            ++state->generation;
            state->job.reset();
            state->answer.reset();
        }
        return;
    }
    if (hasRequest && requested == track) return;
    requested = track;
    hasRequest = true;
    currentLines.clear();
    currentStatus = Status::Loading;
    if (!state) {
        state = std::make_unique<State>();
        state->window = window;
        state->message = message;
        try {
            state->worker = std::jthread([worker = state.get()](auto token) { worker->run(token); });
        } catch (...) {
            state.reset();
            diagnostics::log(diagnostics::Event::LyricsWorker, diagnostics::Domain::Internal, 1);
            currentStatus = Status::Unavailable;
            return;
        }
    }
    {
        const std::lock_guard lock(state->mutex);
        state->answer.reset();
        state->job = Request{track, std::wstring(title), std::wstring(artist), duration, ++state->generation};
    }
    state->ready.notify_one();
}

void Lyrics::receive() {
    if (!state) return;
    const std::lock_guard lock(state->mutex);
    auto answer = std::exchange(state->answer, std::nullopt);
    if (!answer || !hasRequest || answer->track != requested) return;
    currentStatus = answer->status;
    currentLines = std::move(answer->lines);
}

void Lyrics::allowRetry() {
    if (currentStatus == Status::Unavailable) hasRequest = false;
}

void Lyrics::pause() {
    if (currentStatus == Status::Ready || currentStatus == Status::Missing) return;
    hasRequest = false;
    currentStatus = Status::Idle;
    if (!state) return;
    const std::lock_guard lock(state->mutex);
    ++state->generation;
    state->job.reset();
    state->answer.reset();
}

void Lyrics::cancel() {
    if (!state) return;
    {
        const std::lock_guard lock(state->mutex);
        state->window = nullptr;
        state->job.reset();
    }
    state->worker.request_stop();
}

void Lyrics::stop() {
    cancel();
    state.reset();
}

std::vector<Lyrics::Line> Lyrics::parse(std::wstring_view text) {
    std::vector<Line> result;
    while (!text.empty()) {
        const auto newline = text.find(L'\n');
        auto line = text.substr(0, newline);
        text.remove_prefix(newline == std::wstring_view::npos ? text.size() : newline + 1);
        if (line.ends_with(L'\r')) line.remove_suffix(1);
        std::vector<double> times;
        while (line.starts_with(L'[')) {
            const auto end = line.find(L']');
            if (end == std::wstring_view::npos) break;
            const auto time = timestamp(line.substr(1, end - 1));
            if (!time) break;
            times.push_back(*time);
            line.remove_prefix(end + 1);
        }
        for (const auto time : times) result.push_back({time, std::wstring(line)});
    }
    std::ranges::stable_sort(result, {}, &Line::at);
    return result;
}

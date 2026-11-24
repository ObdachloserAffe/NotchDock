#include "lyrics.h"

#include <objbase.h>
#include <winhttp.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <chrono>
#include <cmath>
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
};
struct Result {
    uint64_t track;
    Status status{Status::Unavailable};
    std::vector<Lyrics::Line> lines;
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

Result fetch(const Request& request, Clock::time_point& next) {
    Result result{request.track, Status::Unavailable, {}};
    const auto title = percentEncode(request.title);
    const auto artist = percentEncode(request.artist);
    if (title.empty() || artist.empty()) return result;
    const std::wstring path = L"/api/search?track_name=" + title + L"&artist_name=" + artist;
    const HttpHandle session{WinHttpOpen(L"IslandOverlay/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.value) return result;
    WinHttpSetTimeouts(session.value, 3000, 3500, 3500, 3500);
    const HttpHandle connection{WinHttpConnect(session.value, L"lrclib.net", INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!connection.value) return result;
    const HttpHandle http{WinHttpOpenRequest(connection.value, L"GET", path.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    if (!http.value) return result;
    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(http.value, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects));
    if (!WinHttpSendRequest(http.value, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(http.value, nullptr)) return result;
    DWORD status{}, size = sizeof(status);
    if (!WinHttpQueryHeaders(http.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) return result;
    if (status == 429) {
        DWORD delay = 60;
        size = sizeof(delay);
        WinHttpQueryHeaders(http.value, WINHTTP_QUERY_RETRY_AFTER | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &delay, &size, WINHTTP_NO_HEADER_INDEX);
        next = Clock::now() + std::chrono::seconds(std::max(1ul, delay));
    }
    if (status != 200) return result;
    std::string body;
    char buffer[8192];
    for (;;) {
        DWORD count{};
        if (!WinHttpReadData(http.value, buffer, sizeof(buffer), &count)) return result;
        if (!count) break;
        if (body.size() + count > 1024 * 1024) return result;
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
            const auto request = std::exchange(job, std::nullopt);
            lock.unlock();
            Result result{request->track, Status::Unavailable, {}};
            try {
                if (SUCCEEDED(com)) result = fetch(*request, availableAt);
            } catch (...) {}
            availableAt = std::max(availableAt, Clock::now() + std::chrono::milliseconds(400));
            lock.lock();
            if (window && !token.stop_requested()) {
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
            state->job.reset();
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
            currentStatus = Status::Unavailable;
            return;
        }
    }
    {
        const std::lock_guard lock(state->mutex);
        state->job = Request{track, std::wstring(title), std::wstring(artist), duration};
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

void Lyrics::pause() {
    if (!state) return;
    const std::lock_guard lock(state->mutex);
    if (state->job) {
        state->job.reset();
        hasRequest = false;
        currentStatus = Status::Idle;
    }
}

void Lyrics::stop() {
    if (!state) return;
    {
        const std::lock_guard lock(state->mutex);
        state->window = nullptr;
        state->job.reset();
    }
    state->worker.request_stop();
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

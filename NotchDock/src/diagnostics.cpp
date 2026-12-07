#include "diagnostics.h"

#include <windows.h>
#include <shlobj.h>
#include <array>
#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>

namespace diagnostics {
namespace {
constexpr size_t maxRecords = 128;
constexpr LONGLONG maxFileSize = 512 * 1024;
struct Context { const char* module; const char* event; };
constexpr Context contexts[]{
    {"window", "operation"}, {"render", "rebuild-target"}, {"dock", "recovery-start"},
    {"dock", "shell-shortcut"}, {"launcher", "invoke-command"}, {"media", "transport-controls"},
    {"lyrics", "https-request"}, {"lyrics", "http-response"}, {"lyrics", "decode-response"},
    {"lyrics", "worker-start"}, {"clipboard", "capture-busy"}, {"clipboard", "decode-preview"},
    {"clipboard", "capture-worker"}, {"clipboard", "restore"}, {"controls", "enumerate-radios"},
    {"controls", "brightness-worker"}, {"camera", "capture"}, {"audio", "toggle-microphone"},
    {"recorder", "recording-failed"}, {"transfer", "http-request"}, {"transfer", "worker"},
    {"transfer", "write-origin-marker"}, {"transfer", "key-cleanup"},
    {"recorder", "finalize-start"}, {"recorder", "finalize"}, {"recorder", "save-delay"}, {"recorder", "shutdown-wait"},
    {"camera", "frame-wait"}, {"camera", "source-shutdown"}, {"camera", "shutdown-wait"},
    {"transfer", "start"}, {"controls", "ddc-enumerate"}, {"controls", "ddc-read"},
    {"controls", "ddc-write"}, {"controls", "ddc-release"}, {"controls", "ddc-shutdown-wait"}
};
static_assert(std::size(contexts) == static_cast<size_t>(Event::DdcShutdownWait) + 1);
constexpr const char* domains[]{"win32", "hresult", "http", "internal"};

struct Record {
    SYSTEMTIME time{};
    Event event{};
    Domain domain{};
    std::uint32_t code{};
    std::int64_t elapsedMs{-1};
    bool slow{};
};

std::filesystem::path directory() {
    PWSTR local{};
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) return {};
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> owner(local, CoTaskMemFree);
    auto folder = std::filesystem::path(local) / L"NotchDock" / L"Diagnostics";
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    return error ? std::filesystem::path{} : folder;
}

class Writer {
public:
    Writer() : worker([this](std::stop_token stop) { run(stop); }) {}

    void enqueue(Record record) {
        const std::lock_guard lock(mutex);
        if (count == maxRecords) {
            first = (first + 1) % maxRecords;
            --count;
        }
        queue[(first + count++) % maxRecords] = record;
        wake.notify_one();
    }

private:
    void run(std::stop_token stop) noexcept {
        try {
            const auto folder = directory();
            if (folder.empty()) return;
            const auto path = folder / L"notchdock.log";
            const auto archive = folder / L"notchdock.previous.log";
            for (;;) {
                std::unique_lock lock(mutex);
                if (!wake.wait(lock, stop, [&] { return count != 0; })) break;
                const auto record = queue[first];
                first = (first + 1) % maxRecords;
                --count;
                lock.unlock();
                const auto& context = contexts[static_cast<size_t>(record.event)];
                const auto& t = record.time;
                char line[256]{};
                char timing[64]{};
                if (record.elapsedMs >= 0)
                    std::snprintf(timing, sizeof(timing), ",\"elapsed_ms\":%lld,\"slow\":%s",
                        static_cast<long long>(record.elapsedMs), record.slow ? "true" : "false");
                const int length = std::snprintf(line, sizeof(line),
                    "{\"utc\":\"%04u-%02u-%02uT%02u:%02u:%02u.%03uZ\",\"module\":\"%s\","
                    "\"event\":\"%s\",\"domain\":\"%s\",\"code\":%u,\"hex\":\"0x%08X\"%s}\r\n",
                    unsigned(t.wYear), unsigned(t.wMonth), unsigned(t.wDay), unsigned(t.wHour),
                    unsigned(t.wMinute), unsigned(t.wSecond), unsigned(t.wMilliseconds), context.module,
                    context.event, domains[static_cast<size_t>(record.domain)], record.code, record.code, timing);
                if (length <= 0 || length >= sizeof(line)) continue;
                append(path, archive, line, static_cast<DWORD>(length));
            }
        } catch (...) {
            OutputDebugStringW(L"NotchDock: local diagnostic writer unavailable.\n");
        }
    }

    static void append(const std::filesystem::path& path, const std::filesystem::path& archive,
                       const char* bytes, DWORD length) {
        const auto open = [&] {
            return CreateFileW(path.c_str(), FILE_APPEND_DATA | FILE_READ_ATTRIBUTES,
                FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        };
        HANDLE file = open();
        if (file == INVALID_HANDLE_VALUE) return;
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file, &size)) {
            CloseHandle(file);
            return;
        }
        if (size.QuadPart + length > maxFileSize) {
            CloseHandle(file);
            if (!MoveFileExW(path.c_str(), archive.c_str(), MOVEFILE_REPLACE_EXISTING)) return;
            file = open();
            if (file == INVALID_HANDLE_VALUE) return;
        }
        DWORD written{};
        WriteFile(file, bytes, length, &written, nullptr);
        CloseHandle(file);
    }

    std::mutex mutex;
    std::condition_variable_any wake;
    std::array<Record, maxRecords> queue{};
    size_t first{}, count{};
    std::jthread worker;
};
}

static void enqueue(Record record) noexcept {
    try {
        static Writer writer;
        GetSystemTime(&record.time);
        writer.enqueue(record);
    } catch (...) {
        OutputDebugStringW(L"NotchDock: diagnostic event could not be queued.\n");
    }
}

void log(Event event, Domain domain, std::uint32_t code) noexcept {
    enqueue({{}, event, domain, code});
}

void elapsed(Event event, Domain domain, std::uint32_t code,
             std::chrono::steady_clock::time_point start, std::chrono::milliseconds threshold) noexcept {
    const auto duration = std::chrono::steady_clock::now() - start;
    enqueue({{}, event, domain, code, std::chrono::duration_cast<std::chrono::milliseconds>(duration).count(),
             duration >= threshold});
}
}

#include "clipboard.h"
#include "diagnostics.h"

#include <shellapi.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstring>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>
#include <string_view>

namespace {
constexpr size_t maxEntry = 12 * 1024 * 1024;
constexpr size_t maxImage = 40 * 1024 * 1024;
constexpr size_t maxHistory = 64 * 1024 * 1024;
constexpr size_t maxCount = 24;
constexpr double previewEdge = 256.0;

struct OpenedClipboard {
    explicit OpenedClipboard(HWND window) : open(OpenClipboard(window) != FALSE) {}
    ~OpenedClipboard() { close(); }
    void close() {
        if (open) CloseClipboard();
        open = false;
    }
    bool open;
};

bool excludesHistory() {
    const auto excluded = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    if (excluded && IsClipboardFormatAvailable(excluded)) return true;
    const auto allowed = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
    const auto data = allowed ? GetClipboardData(allowed) : nullptr;
    if (!data || GlobalSize(data) < sizeof(DWORD)) return false;
    const auto* flag = static_cast<const DWORD*>(GlobalLock(data));
    if (!flag) return false;
    const bool blocked = *flag == 0;
    GlobalUnlock(data);
    return blocked;
}

void markLocal() {
    const UINT format = RegisterClipboardFormatW(L"CanUploadToCloudClipboard");
    if (!format) return;
    const HGLOBAL disabled = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DWORD));
    if (disabled && !SetClipboardData(format, disabled)) GlobalFree(disabled);
}

bool makePreview(ClipboardHistory::Entry& entry, std::vector<uint8_t>& bytes) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(factory.GetAddressOf()))) ||
        FAILED(factory->CreateStream(stream.GetAddressOf())) ||
        FAILED(stream->InitializeFromMemory(bytes.data(), static_cast<DWORD>(bytes.size()))) ||
        FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand,
            decoder.GetAddressOf())) ||
        FAILED(decoder->GetFrame(0, frame.GetAddressOf()))) return false;
    UINT width{}, height{};
    if (FAILED(frame->GetSize(&width, &height)) || !width || !height ||
        static_cast<uint64_t>(width) * height > 64000000) return false;
    entry.detail = std::to_wstring(width) + L" \u00D7 " + std::to_wstring(height);
    const double ratio = std::min(1.0, previewEdge / std::max(width, height));
    const UINT smallW = std::max(1u, static_cast<UINT>(width * ratio));
    const UINT smallH = std::max(1u, static_cast<UINT>(height * ratio));
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(factory->CreateBitmapScaler(scaler.GetAddressOf())) ||
        FAILED(scaler->Initialize(frame.Get(), smallW, smallH, WICBitmapInterpolationModeFant)) ||
        FAILED(factory->CreateFormatConverter(converter.GetAddressOf())) ||
        FAILED(converter->Initialize(scaler.Get(), GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return false;
    std::vector<uint8_t> preview(static_cast<size_t>(smallW) * smallH * 4);
    if (FAILED(converter->CopyPixels(nullptr, smallW * 4, static_cast<UINT>(preview.size()),
                                     preview.data()))) return false;
    entry.width = smallW;
    entry.height = smallH;
    entry.preview = std::move(preview);
    return true;
}

void describeImage(ClipboardHistory::Entry& entry, UINT png) {
    if (png && entry.format == png) {
        makePreview(entry, entry.data);
        return;
    }
    if (entry.data.size() < sizeof(BITMAPINFOHEADER)) return;
    BITMAPINFOHEADER header{};
    std::memcpy(&header, entry.data.data(), sizeof(header));
    if (header.biSize < sizeof(header) || header.biSize > entry.data.size() ||
        header.biWidth <= 0 || header.biHeight == 0 || header.biHeight == LONG_MIN) return;
    const auto width = static_cast<UINT>(header.biWidth);
    const auto height = static_cast<UINT>(header.biHeight < 0 ? -header.biHeight : header.biHeight);
    entry.detail = std::to_wstring(width) + L" \u00D7 " + std::to_wstring(height);
    if (header.biCompression != BI_RGB || header.biClrUsed ||
        (header.biBitCount != 24 && header.biBitCount != 32)) {
        const size_t masks = header.biSize == sizeof(header) && header.biCompression == BI_BITFIELDS ? 12 : 0;
        const size_t colors = header.biClrUsed ? header.biClrUsed :
            header.biBitCount <= 8 ? (size_t{1} << header.biBitCount) : 0;
        const size_t pixels = header.biSize + masks + colors * sizeof(RGBQUAD);
        if (pixels >= entry.data.size()) return;
        BITMAPFILEHEADER file{};
        file.bfType = 0x4D42;
        file.bfOffBits = static_cast<DWORD>(sizeof(file) + pixels);
        file.bfSize = static_cast<DWORD>(sizeof(file) + entry.data.size());
        std::vector<uint8_t> bmp(file.bfSize);
        std::memcpy(bmp.data(), &file, sizeof(file));
        std::memcpy(bmp.data() + sizeof(file), entry.data.data(), entry.data.size());
        makePreview(entry, bmp);
        return;
    }
    if (header.biSize == sizeof(BITMAPV5HEADER)) {
        BITMAPV5HEADER extended{};
        std::memcpy(&extended, entry.data.data(), sizeof(extended));
        if (extended.bV5ProfileData) return;
    }
    const size_t bytes = header.biBitCount / 8;
    const size_t stride = (static_cast<size_t>(width) * bytes + 3) & ~size_t{3};
    if (height > (entry.data.size() - header.biSize) / stride) return;
    const double scale = std::min(1.0, previewEdge / std::max(width, height));
    entry.width = std::max(1u, static_cast<UINT>(width * scale));
    entry.height = std::max(1u, static_cast<UINT>(height * scale));
    entry.preview.resize(static_cast<size_t>(entry.width) * entry.height * 4);
    for (UINT y = 0; y < entry.height; ++y) {
        const UINT sourceY = static_cast<UINT>(static_cast<uint64_t>(y) * height / entry.height);
        const UINT row = header.biHeight < 0 ? sourceY : height - 1 - sourceY;
        const auto* source = entry.data.data() + header.biSize + row * stride;
        for (UINT x = 0; x < entry.width; ++x) {
            const auto column = static_cast<size_t>(static_cast<uint64_t>(x) * width / entry.width);
            auto* pixel = entry.preview.data() + (static_cast<size_t>(y) * entry.width + x) * 4;
            std::memcpy(pixel, source + column * bytes, 3);
            pixel[3] = 255;
        }
    }
}
}

namespace {
using Entry = ClipboardHistory::Entry;
using Kind = ClipboardHistory::Kind;

struct Snapshot {
    std::optional<Entry> entry;
    DWORD clipboardError{};
};

Snapshot readClipboard(HWND window, DWORD& sequence) {
    OpenedClipboard clipboard(window);
    if (!clipboard.open) {
        const auto error = GetLastError();
        return {{}, error ? error : ERROR_BUSY};
    }
    const DWORD current = GetClipboardSequenceNumber();
    if (current == sequence) return {};
    sequence = current;
    if (GetClipboardOwner() == window || excludesHistory()) return {};
    UINT format{};
    HANDLE handle{};
    const UINT png = RegisterClipboardFormatW(L"PNG");
    for (const UINT candidate : {static_cast<UINT>(CF_HDROP), static_cast<UINT>(CF_DIBV5),
                                 static_cast<UINT>(CF_DIB), png, static_cast<UINT>(CF_UNICODETEXT)}) {
        if (!candidate) continue;
        const auto limit = candidate == CF_HDROP || candidate == CF_UNICODETEXT ? maxEntry : maxImage;
        const auto data = GetClipboardData(candidate);
        const auto bytes = data ? GlobalSize(data) : 0;
        if (bytes && bytes <= limit) {
            format = candidate;
            handle = data;
            break;
        }
    }
    if (!handle) return {};
    const size_t size = GlobalSize(handle);
    const auto* memory = static_cast<const uint8_t*>(GlobalLock(handle));
    if (!memory || !size) return {};
    struct Locked {
        HANDLE handle;
        ~Locked() { release(); }
        void release() {
            if (handle) GlobalUnlock(handle);
            handle = nullptr;
        }
    } locked{handle};
    Entry entry{};
    entry.format = format;
    if (format == CF_UNICODETEXT) {
        const auto* begin = reinterpret_cast<const wchar_t*>(memory);
        const auto* limit = begin + size / sizeof(wchar_t);
        const auto* end = std::find(begin, limit, L'\0');
        if (end == begin || end == limit) return {};
        entry.title.assign(begin, std::min(end, begin + std::min<size_t>(1024, end - begin)));
        const std::wstring_view title(entry.title);
        const auto start = title.find_first_not_of(L" \t\r\n");
        const auto trimmed = start == std::wstring_view::npos ? title : title.substr(start);
        entry.kind = trimmed.starts_with(L"https://") || trimmed.starts_with(L"http://")
            ? Kind::Link : Kind::Text;
        for (auto& ch : entry.title) if (ch == L'\n' || ch == L'\r' || ch == L'\t') ch = L' ';
        entry.data.assign(memory, reinterpret_cast<const uint8_t*>(end + 1));
    } else {
        entry.data.assign(memory, memory + size);
        if (format == CF_HDROP) {
            entry.kind = Kind::Files;
            const auto drop = reinterpret_cast<HDROP>(handle);
            const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            if (!count) return {};
            const UINT length = DragQueryFileW(drop, 0, nullptr, 0);
            if (length > 0 && length <= 32767) {
                std::wstring path(static_cast<size_t>(length) + 1, L'\0');
                if (DragQueryFileW(drop, 0, path.data(), length + 1) == length) {
                    path.resize(length);
                    entry.title = path.substr(path.find_last_of(L"\\/") + 1);
                }
            }
            entry.detail = std::to_wstring(count) + (count == 1 ? L" Datei" : L" Dateien");
        } else {
            entry.kind = Kind::Image;
            entry.title = L"Bild";
        }
    }
    locked.release();
    clipboard.close();
    return {std::move(entry)};
}

size_t bytesUsed(const Entry& entry) {
    return entry.data.size() + entry.preview.size() +
        (entry.title.size() + entry.detail.size()) * sizeof(wchar_t);
}
}

struct ClipboardHistory::State {
    std::mutex mutex;
    std::condition_variable_any wake;
    HWND owner{};
    bool pending{};
    uint64_t generation{};
    History processed;
    std::optional<History> answer;
    std::jthread worker;

    void run(std::stop_token stop) {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        DWORD sequence{};
        while (!stop.stop_requested()) {
            std::unique_lock lock(mutex);
            if (!wake.wait(lock, stop, [&] { return pending; })) break;
            pending = false;
            const HWND target = owner;
            const auto request = generation;
            lock.unlock();

            try {
                auto snapshot = readClipboard(target, sequence);
                for (int attempt = 0; snapshot.clipboardError && attempt < 3; ++attempt) {
                    lock.lock();
                    wake.wait_for(lock, stop, std::chrono::milliseconds(60),
                        [&] { return pending || generation != request; });
                    const bool superseded = pending || generation != request || stop.stop_requested();
                    lock.unlock();
                    if (superseded) break;
                    snapshot = readClipboard(target, sequence);
                }
                if (!snapshot.entry) {
                    if (snapshot.clipboardError && !stop.stop_requested()) {
                        const std::lock_guard guard(mutex);
                        if (!pending && generation == request)
                            diagnostics::log(diagnostics::Event::ClipboardBusy, diagnostics::Domain::Win32,
                                             snapshot.clipboardError);
                    }
                    continue;
                }
                if (stop.stop_requested()) break;
                auto entry = std::move(*snapshot.entry);
                if (entry.kind == Kind::Image && SUCCEEDED(com)) {
                    describeImage(entry, RegisterClipboardFormatW(L"PNG"));
                    if (entry.preview.empty())
                        diagnostics::log(diagnostics::Event::ClipboardPreview, diagnostics::Domain::Internal, 1);
                }
                auto item = std::make_shared<const Entry>(std::move(entry));
                History next;
                {
                    const std::lock_guard guard(mutex);
                    if (generation != request || stop.stop_requested()) continue;
                    next = processed;
                }
                // Exact comparisons and budget checks stay on the worker.
                std::erase_if(next, [&](const auto& old) {
                    return old->format == item->format && old->data == item->data;
                });
                next.insert(next.begin(), std::move(item));
                size_t total{}, keep{};
                for (const auto& current : next) {
                    total += bytesUsed(*current);
                    if (total > maxHistory || keep == maxCount) break;
                    ++keep;
                }
                next.resize(keep);
                const std::lock_guard guard(mutex);
                if (owner && generation == request && !stop.stop_requested()) {
                    processed = std::move(next);
                    answer = processed;
                    PostMessageW(owner, ClipboardHistory::changed, 0, 0);
                }
            } catch (...) {
                diagnostics::log(diagnostics::Event::ClipboardWorker, diagnostics::Domain::Internal, 1);
            }
        }
        if (SUCCEEDED(com)) CoUninitialize();
    }
};

ClipboardHistory::ClipboardHistory() = default;
ClipboardHistory::~ClipboardHistory() { cancel(); }

void ClipboardHistory::capture(HWND window) {
    try {
        if (!state) {
            auto pending = std::make_unique<State>();
            pending->worker = std::jthread([worker = pending.get()](std::stop_token stop) { worker->run(stop); });
            state = std::move(pending);
        }
        const std::lock_guard lock(state->mutex);
        state->owner = window;
        state->pending = true;
        state->wake.notify_one();
    } catch (...) {
        diagnostics::log(diagnostics::Event::ClipboardWorker, diagnostics::Domain::Internal, 2);
    }
}

bool ClipboardHistory::receive() {
    if (!state) return false;
    std::optional<History> answer;
    {
        const std::lock_guard lock(state->mutex);
        answer = std::exchange(state->answer, std::nullopt);
    }
    if (!answer) return false;
    history = std::move(*answer);
    return true;
}

void ClipboardHistory::clear() {
    history.clear();
    if (!state) return;
    const std::lock_guard lock(state->mutex);
    ++state->generation;
    state->pending = false;
    state->processed.clear();
    state->answer.reset();
    state->wake.notify_one();
}

void ClipboardHistory::cancel() {
    if (!state) return;
    {
        const std::lock_guard lock(state->mutex);
        state->owner = nullptr;
        state->pending = false;
    }
    state->worker.request_stop();
}

bool ClipboardHistory::restore(HWND window, size_t index) {
    if (index >= history.size()) return false;
    const auto& item = *history[index];
    const auto fail = [](DWORD code) {
        diagnostics::log(diagnostics::Event::ClipboardRestore, diagnostics::Domain::Win32, code);
        return false;
    };
    const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, item.data.size());
    if (!memory) return fail(GetLastError());
    auto* destination = GlobalLock(memory);
    if (!destination) {
        const auto error = GetLastError();
        GlobalFree(memory);
        return fail(error);
    }
    std::memcpy(destination, item.data.data(), item.data.size());
    GlobalUnlock(memory);
    OpenedClipboard clipboard(window);
    if (!clipboard.open || !EmptyClipboard() || !SetClipboardData(item.format, memory)) {
        const auto error = GetLastError();
        GlobalFree(memory);
        return fail(error);
    }
    markLocal();
    return true;
}

size_t ClipboardHistory::count(Kind filter) const {
    if (filter == Kind::All) return history.size();
    return std::ranges::count(history, filter, [](const auto& entry) { return entry->kind; });
}

std::optional<size_t> ClipboardHistory::index(Kind filter, size_t position) const {
    for (size_t i = 0; i < history.size(); ++i) {
        if (filter != Kind::All && history[i]->kind != filter) continue;
        if (position == 0) return i;
        --position;
    }
    return std::nullopt;
}

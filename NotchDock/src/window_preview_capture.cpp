#include "window_preview_capture.h"

#include <d3d11.h>
#include <roapi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace winrt::Windows::Graphics;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
using ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess;
}

namespace {
struct CaptureResources {
    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> context;
    winrt::com_ptr<ID3D11Texture2D> readback;
    Direct3D11::IDirect3DDevice captureDevice{nullptr};
    Direct3D11CaptureFramePool pool{nullptr};
    GraphicsCaptureSession session{nullptr};
    SIZE preview{};
    SizeInt32 capture{};
    std::vector<UINT32> pixels;
    bool readbackPending{};

    ~CaptureResources() {
        try { if (session) session.Close(); } catch (...) {}
        try { if (pool) pool.Close(); } catch (...) {}
    }
};

struct PreviewFrame {
    SIZE size{};
    std::vector<UINT32> pixels;
};

class Pipeline {
public:
    bool start(HWND source, SIZE size);
    bool update();
    bool active() const { return state != nullptr; }
    PreviewFrame frame() const { return {state->preview, state->pixels}; }
    void stop() { state.reset(); }

private:
    std::unique_ptr<CaptureResources> state;
};

bool Pipeline::start(HWND source, SIZE size) {
    stop();
    if (size.cx <= 0 || size.cy <= 0 || IsIconic(source)) return false;
    try {
        if (!GraphicsCaptureSession::IsSupported()) return false;
        auto next = std::make_unique<CaptureResources>();
        const auto factory = winrt::get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        GraphicsCaptureItem item{nullptr};
        winrt::check_hresult(factory->CreateForWindow(source, winrt::guid_of<GraphicsCaptureItem>(), winrt::put_abi(item)));
        winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, next->device.put(), nullptr, next->context.put()));
        winrt::com_ptr<IInspectable> inspectable;
        winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(next->device.as<IDXGIDevice>().get(), inspectable.put()));
        next->capture = item.Size();
        next->preview = size;
        next->captureDevice = inspectable.as<Direct3D11::IDirect3DDevice>();
        next->pool = Direct3D11CaptureFramePool::CreateFreeThreaded(next->captureDevice,
            DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, next->capture);
        next->session = next->pool.CreateCaptureSession(item);
        try { next->session.IsCursorCaptureEnabled(false); } catch (...) {}
        next->session.StartCapture();
        state = std::move(next);
        return true;
    } catch (...) { return false; }
}

bool Pipeline::update() {
    if (!state) return false;
    try {
        auto& data = *state;
        bool updated = false;
        if (data.readbackPending) {
            data.pixels.resize(static_cast<size_t>(data.preview.cx) * data.preview.cy);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            const auto result = data.context->Map(data.readback.get(), 0, D3D11_MAP_READ,
                                                  D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
            if (result == DXGI_ERROR_WAS_STILL_DRAWING) return false;
            winrt::check_hresult(result);
            if (!mapped.pData || mapped.RowPitch / sizeof(UINT32) < static_cast<UINT>(data.capture.Width)) {
                data.context->Unmap(data.readback.get(), 0);
                data.readbackPending = false;
                return false;
            }
            const auto tap = [](int position, int quarter, int source, int destination) {
                return static_cast<size_t>((4LL * position + quarter) * source / (4LL * destination));
            };
            for (int y = 0; y < data.preview.cy; ++y) {
                const auto top = tap(y, 1, data.capture.Height, data.preview.cy);
                const auto bottom = tap(y, 3, data.capture.Height, data.preview.cy);
                const auto* bytes = static_cast<const BYTE*>(mapped.pData);
                const auto* first = reinterpret_cast<const UINT32*>(bytes + top * mapped.RowPitch);
                const auto* last = reinterpret_cast<const UINT32*>(bytes + bottom * mapped.RowPitch);
                for (int x = 0; x < data.preview.cx; ++x) {
                    const auto left = tap(x, 1, data.capture.Width, data.preview.cx);
                    const auto right = tap(x, 3, data.capture.Width, data.preview.cx);
                    const UINT32 samples[]{first[left], first[right], last[left], last[right]};
                    UINT32 color = 0xFF000000;
                    for (unsigned shift : {0u, 8u, 16u}) {
                        unsigned sum{};
                        for (auto sample : samples) sum += (sample >> shift) & 255;
                        color |= ((sum + 2) / 4) << shift;
                    }
                    data.pixels[static_cast<size_t>(y) * data.preview.cx + x] = color;
                }
            }
            data.context->Unmap(data.readback.get(), 0);
            data.readbackPending = false;
            updated = true;
        }
        auto frame = data.pool.TryGetNextFrame();
        if (!frame) return updated;
        const auto content = frame.ContentSize();
        if (content.Width != data.capture.Width || content.Height != data.capture.Height) {
            frame.Close();
            frame = nullptr;
            if (content.Width <= 0 || content.Height <= 0) return updated;
            data.pool.Recreate(data.captureDevice, DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, content);
            data.capture = content;
            data.readback = nullptr;
            return updated;
        }
        const auto access = frame.Surface().as<IDirect3DDxgiInterfaceAccess>();
        winrt::com_ptr<ID3D11Texture2D> source;
        winrt::check_hresult(access->GetInterface(__uuidof(ID3D11Texture2D), source.put_void()));
        D3D11_TEXTURE2D_DESC desc{};
        source->GetDesc(&desc);
        if (desc.Width < static_cast<UINT>(content.Width) || desc.Height < static_cast<UINT>(content.Height))
            return updated;
        if (data.readback) {
            D3D11_TEXTURE2D_DESC staging{};
            data.readback->GetDesc(&staging);
            if (staging.Width != desc.Width || staging.Height != desc.Height) data.readback = nullptr;
        }
        if (!data.readback) {
            desc.Usage = D3D11_USAGE_STAGING;
            desc.BindFlags = 0;
            desc.MiscFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            winrt::check_hresult(data.device->CreateTexture2D(&desc, nullptr, data.readback.put()));
        }
        data.context->CopyResource(data.readback.get(), source.get());
        // Submit this copy now and read it on a later tick without waiting for the GPU.
        data.context->Flush();
        data.readbackPending = true;
        return updated;
    } catch (...) { stop(); return false; }
}

}

struct WindowPreviewCapture::State {
    struct Request { HWND source{}; SIZE size{}; };
    std::mutex mutex;
    std::condition_variable_any wake;
    Request requested;
    uint64_t generation{};
    bool pending{}, enabled{};
    std::shared_ptr<const PreviewFrame> result, current;
    std::jthread worker;

    void run(std::stop_token stop) {
        const auto com = RoInitialize(RO_INIT_MULTITHREADED);
        {
            Pipeline pipeline;
            uint64_t applied{};
            while (!stop.stop_requested()) {
                std::unique_lock lock(mutex);
                if (!wake.wait(lock, stop, [&] { return pending; })) break;
                pending = false;
                const auto request = requested;
                const auto revision = generation;
                lock.unlock();

                bool available = false;
                std::shared_ptr<const PreviewFrame> frame;
                try {
                    if (revision != applied) {
                        applied = revision;
                        pipeline.stop();
                        if (request.source && SUCCEEDED(com)) pipeline.start(request.source, request.size);
                    }
                    if (pipeline.update()) frame = std::make_shared<const PreviewFrame>(pipeline.frame());
                    available = pipeline.active();
                } catch (...) {
                    pipeline.stop();
                }
                lock.lock();
                if (revision == generation) {
                    enabled = available;
                    if (frame) result = std::move(frame);
                }
            }
        }
        if (SUCCEEDED(com)) RoUninitialize();
    }
};

WindowPreviewCapture::WindowPreviewCapture() = default;
WindowPreviewCapture::~WindowPreviewCapture() = default;

bool WindowPreviewCapture::start(HWND source, SIZE size) {
    stop();
    if (!IsWindow(source) || size.cx <= 0 || size.cy <= 0 || IsIconic(source)) return false;
    try {
        if (!state) {
            auto model = std::make_unique<State>();
            model->worker = std::jthread([worker = model.get()](std::stop_token stop) { worker->run(stop); });
            state = std::move(model);
        }
        const std::lock_guard lock(state->mutex);
        state->requested = {source, size};
        ++state->generation;
        state->pending = state->enabled = true;
        state->wake.notify_one();
        return true;
    } catch (...) { return false; }
}

bool WindowPreviewCapture::update() {
    if (!state) return false;
    const std::lock_guard lock(state->mutex);
    if (!state->enabled) return false;
    state->pending = true;
    state->wake.notify_one();
    if (!state->result) return false;
    state->current = std::exchange(state->result, {});
    return true;
}

bool WindowPreviewCapture::active() const {
    if (!state) return false;
    const std::lock_guard lock(state->mutex);
    return state->enabled;
}

void WindowPreviewCapture::stop() {
    if (!state) return;
    const std::lock_guard lock(state->mutex);
    ++state->generation;
    state->requested = {};
    state->enabled = false;
    state->result.reset();
    state->current.reset();
    state->pending = true;
    state->wake.notify_one();
}

void WindowPreviewCapture::paint(HDC dc, const RECT& area) const {
    if (!state || !state->current) return;
    const auto& frame = state->current;
    const auto size = frame->size;
    BITMAPINFO bitmap{};
    bitmap.bmiHeader = {sizeof(BITMAPINFOHEADER), size.cx, -size.cy, 1, 32, BI_RGB};
    const int previousMode = SetStretchBltMode(dc, HALFTONE);
    POINT brushOrigin{};
    SetBrushOrgEx(dc, 0, 0, &brushOrigin);
    StretchDIBits(dc, area.left, area.top, area.right - area.left, area.bottom - area.top,
        0, 0, size.cx, size.cy, frame->pixels.data(), &bitmap, DIB_RGB_COLORS, SRCCOPY);
    if (previousMode) SetStretchBltMode(dc, previousMode);
    SetBrushOrgEx(dc, brushOrigin.x, brushOrigin.y, nullptr);
}

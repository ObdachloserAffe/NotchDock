#include "window_preview_capture.h"

#include <d3d11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <algorithm>
#include <vector>

namespace {
using namespace winrt::Windows::Graphics;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
using ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess;
}

struct WindowPreviewCapture::State {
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

    ~State() {
        try { if (session) session.Close(); } catch (...) {}
        try { if (pool) pool.Close(); } catch (...) {}
    }
};

WindowPreviewCapture::WindowPreviewCapture() = default;
WindowPreviewCapture::~WindowPreviewCapture() = default;

bool WindowPreviewCapture::start(HWND source, SIZE size) {
    stop();
    if (size.cx <= 0 || size.cy <= 0 || IsIconic(source)) return false;
    try {
        if (!GraphicsCaptureSession::IsSupported()) return false;
        auto next = std::make_unique<State>();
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

bool WindowPreviewCapture::update() {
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
            for (int y = 0; y < data.preview.cy; ++y) {
                const auto row = static_cast<size_t>(y) * data.capture.Height / data.preview.cy;
                const auto* colors = reinterpret_cast<const UINT32*>(
                    static_cast<const BYTE*>(mapped.pData) + row * mapped.RowPitch);
                for (int x = 0; x < data.preview.cx; ++x) {
                    data.pixels[static_cast<size_t>(y) * data.preview.cx + x] =
                        colors[static_cast<size_t>(x) * data.capture.Width / data.preview.cx];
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
            if (content.Width <= 0 || content.Height <= 0) return updated;
            data.pool.Recreate(data.captureDevice, DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, content);
            data.capture = content;
            data.readback = nullptr;
            return updated;
        }
        const auto access = frame.Surface().as<IDirect3DDxgiInterfaceAccess>();
        winrt::com_ptr<ID3D11Texture2D> source;
        winrt::check_hresult(access->GetInterface(__uuidof(ID3D11Texture2D), source.put_void()));
        if (!data.readback) {
            D3D11_TEXTURE2D_DESC desc{};
            source->GetDesc(&desc);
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

void WindowPreviewCapture::paint(HDC dc, const RECT& area) const {
    if (!state || state->pixels.empty()) return;
    const auto size = state->preview;
    BITMAPINFO bitmap{};
    bitmap.bmiHeader = {sizeof(BITMAPINFOHEADER), size.cx, -size.cy, 1, 32, BI_RGB};
    StretchDIBits(dc, area.left, area.top, area.right - area.left, area.bottom - area.top,
        0, 0, size.cx, size.cy, state->pixels.data(), &bitmap, DIB_RGB_COLORS, SRCCOPY);
}

void WindowPreviewCapture::stop() { state.reset(); }
bool WindowPreviewCapture::active() const { return static_cast<bool>(state); }

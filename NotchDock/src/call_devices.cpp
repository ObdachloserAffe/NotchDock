#include "call_devices.h"
#include "diagnostics.h"
#include "device_lifecycle.h"

#include <audioclient.h>
#include <endpointvolume.h>
#include <propsys.h>
#include <propkeydef.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmdeviceapi.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <utility>

namespace {
using Microsoft::WRL::ComPtr;
using Kind = CallDevices::Kind;
using CameraStatus = CallDevices::CameraStatus;
using Clock = std::chrono::steady_clock;
constexpr auto number(Kind kind) { return static_cast<size_t>(kind); }

std::wstring deviceId(IMMDevice* device) {
    LPWSTR id{};
    if (!device || FAILED(device->GetId(&id)) || !id) return {};
    std::wstring name(id);
    CoTaskMemFree(id);
    return name;
}

std::wstring deviceName(IMMDevice* device) {
    ComPtr<IPropertyStore> properties;
    if (FAILED(device->OpenPropertyStore(STGM_READ, properties.GetAddressOf()))) return L"Audioger\u00E4t";
    PROPVARIANT value{};
    std::wstring text = L"Audioger\u00E4t";
    if (SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName, &value)) &&
        value.vt == VT_LPWSTR && value.pwszVal) text = value.pwszVal;
    PropVariantClear(&value);
    return text;
}

std::wstring attribute(IMFAttributes* attributes, REFGUID key) {
    LPWSTR value{};
    if (FAILED(attributes->GetAllocatedString(key, &value, nullptr)) || !value) return {};
    std::wstring text(value);
    CoTaskMemFree(value);
    return text;
}

std::shared_ptr<CallDevices::Frame> readFrame(IMFSample* sample, UINT width, UINT height, LONG stride) {
    if (!sample || !width || !height || width > 8192 || height > 8192) return {};
    ComPtr<IMFMediaBuffer> buffer;
    if (FAILED(sample->ConvertToContiguousBuffer(buffer.GetAddressOf()))) return {};
    ComPtr<IMF2DBuffer> image;
    BYTE* pixels{};
    bool locked2d{};
    if (SUCCEEDED(buffer.As(&image)) && SUCCEEDED(image->Lock2D(&pixels, &stride))) {
        locked2d = true;
    } else {
        DWORD length{};
        if (!stride || FAILED(buffer->Lock(&pixels, nullptr, &length))) return {};
        if (static_cast<uint64_t>(std::abs(static_cast<int64_t>(stride))) * height > length) {
            buffer->Unlock();
            return {};
        }
        if (stride < 0) pixels += static_cast<size_t>(-static_cast<int64_t>(stride)) * (height - 1);
    }
    struct Unlock {
        IMF2DBuffer* image;
        IMFMediaBuffer* buffer;
        ~Unlock() { if (image) image->Unlock2D(); else buffer->Unlock(); }
    } unlock{locked2d ? image.Get() : nullptr, buffer.Get()};
    if (!pixels || std::abs(static_cast<int64_t>(stride)) < static_cast<int64_t>(width) * 4) return {};
    const double scale = std::min(1.0, 320.0 / std::max(width, height));
    auto result = std::make_shared<CallDevices::Frame>();
    result->width = std::max(1u, static_cast<UINT>(scale * width));
    result->height = std::max(1u, static_cast<UINT>(scale * height));
    result->pixels.resize(static_cast<size_t>(result->width) * result->height * 4);
    for (UINT y = 0; y < result->height; ++y) {
        const auto* row = pixels + static_cast<ptrdiff_t>(y * height / result->height) * stride;
        for (UINT x = 0; x < result->width; ++x) {
            auto* pixel = result->pixels.data() + (static_cast<size_t>(y) * result->width + x) * 4;
            std::memcpy(pixel, row + (x * width / result->width) * 4, 3);
            pixel[3] = 255;
        }
    }
    return result;
}

struct CameraSession {
    std::mutex mutex;
    std::stop_source stop;
    std::shared_ptr<const CallDevices::Frame> frame;
    CameraStatus status{CameraStatus::Starting};
    HWND window{};
    UINT message{};
    bool posted{};

    void notify(CameraStatus next, std::shared_ptr<const CallDevices::Frame> picture = {}) {
        const std::lock_guard lock(mutex);
        if (!window) return;
        status = next;
        frame = std::move(picture);
        if (!posted) posted = PostMessageW(window, message, 0, 0) != FALSE;
    }
};

class CameraReaderEvents final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IMFSourceReaderCallback> {
public:
    struct Packet { HRESULT status; DWORD flags; ComPtr<IMFSample> sample; };

    IFACEMETHODIMP OnReadSample(HRESULT status, DWORD, DWORD flags, LONGLONG, IMFSample* sample) override {
        {
            const std::lock_guard lock(mutex);
            packet = Packet{status, flags, ComPtr<IMFSample>(sample)};
        }
        ready.notify_one();
        return S_OK;
    }
    IFACEMETHODIMP OnFlush(DWORD) override { return S_OK; }
    IFACEMETHODIMP OnEvent(DWORD, IMFMediaEvent*) override { return S_OK; }

    std::optional<Packet> take(std::stop_token stop) {
        const auto start = Clock::now();
        std::unique_lock lock(mutex);
        const auto result = device_lifecycle::waitFor(ready, lock, stop,
            start + device_lifecycle::cameraFrameTimeout, [&] { return packet.has_value(); });
        if (result == device_lifecycle::Wait::TimedOut) {
            diagnostics::elapsed(diagnostics::Event::CameraFrameWait, diagnostics::Domain::Win32,
                WAIT_TIMEOUT, start, device_lifecycle::cameraFrameTimeout);
        }
        if (result != device_lifecycle::Wait::Ready) return std::nullopt;
        return std::exchange(packet, std::nullopt);
    }

private:
    std::mutex mutex;
    std::condition_variable_any ready;
    std::optional<Packet> packet;
};
}

struct CallDevices::State {
    std::array<std::vector<Device>, 3> devices;
    std::array<std::wstring, 3> choice;
    ComPtr<IMMDeviceEnumerator> audio;
    ComPtr<IAudioMeterInformation> meters[2];
    ComPtr<IAudioEndpointVolume> micVolume;
    ComPtr<IAudioClient> micClient;
    ComPtr<IAudioCaptureClient> micReader;
    float levels[2]{};
    bool micMuted{};
    bool mediaFoundation{};

    std::shared_ptr<CameraSession> camera;
    struct CameraRequest {
        std::shared_ptr<CameraSession> session;
        std::wstring id;
    };
    std::mutex cameraQueueMutex;
    std::condition_variable_any cameraReady;
    std::optional<CameraRequest> cameraRequest;
    std::jthread cameraWorker;

    void runCamera(std::stop_token stop) {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const bool initialized = SUCCEEDED(com) && SUCCEEDED(MFStartup(MF_VERSION));
        while (!stop.stop_requested()) {
            std::unique_lock lock(cameraQueueMutex);
            if (!cameraReady.wait(lock, stop, [&] { return cameraRequest.has_value(); })) break;
            auto request = std::exchange(cameraRequest, std::nullopt);
            lock.unlock();
            auto& session = *request->session;
            if (session.stop.stop_requested()) continue;
            bool success = false;
            if (initialized) {
                try { success = readCamera(request->id, session); } catch (...) {}
            }
            if (!success && !session.stop.stop_requested()) {
                diagnostics::log(diagnostics::Event::CameraCapture,
                                 FAILED(com) ? diagnostics::Domain::HResult : diagnostics::Domain::Internal,
                                 FAILED(com) ? static_cast<DWORD>(com) : 1);
                session.notify(CameraStatus::Failed);
            }
        }
        if (initialized) MFShutdown();
        if (SUCCEEDED(com)) CoUninitialize();
    }
    std::shared_ptr<const Frame> displayed;
    CameraStatus shown{CameraStatus::Closed};

    void enumerateAudio(Kind kind, EDataFlow flow) {
        auto& group = devices[number(kind)];
        group.clear();
        ComPtr<IMMDeviceCollection> collection;
        if (!audio || FAILED(audio->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE,
            collection.GetAddressOf()))) return;
        UINT count{};
        collection->GetCount(&count);
        for (UINT i = 0; i < count; ++i) {
            ComPtr<IMMDevice> device;
            if (FAILED(collection->Item(i, device.GetAddressOf()))) continue;
            auto id = deviceId(device.Get());
            if (!id.empty()) group.push_back({deviceName(device.Get()), std::move(id)});
        }
        auto& selected = choice[number(kind)];
        if (std::ranges::find(group, selected, &Device::id) != group.end()) return;
        ComPtr<IMMDevice> current;
        selected = SUCCEEDED(audio->GetDefaultAudioEndpoint(flow, eConsole, current.GetAddressOf()))
            ? deviceId(current.Get()) : std::wstring{};
        if (std::ranges::find(group, selected, &Device::id) == group.end()) {
            selected = group.empty() ? L"" : group.front().id;
        }
    }

    void bind(Kind kind) {
        const auto index = number(kind);
        const bool mic = kind == Kind::Input;
        if (mic) {
            if (micClient) micClient->Stop();
            micReader.Reset();
            micClient.Reset();
            micVolume.Reset();
            micMuted = false;
        }
        meters[index].Reset();
        levels[index] = 0;
        if (!audio || choice[index].empty()) return;
        ComPtr<IMMDevice> device;
        if (FAILED(audio->GetDevice(choice[index].c_str(), device.GetAddressOf()))) return;
        device->Activate(__uuidof(IAudioMeterInformation), CLSCTX_ALL, nullptr,
                         reinterpret_cast<void**>(meters[index].GetAddressOf()));
        if (!mic) return;
        device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                         reinterpret_cast<void**>(micVolume.GetAddressOf()));
        if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
             reinterpret_cast<void**>(micClient.GetAddressOf())))) return;
        WAVEFORMATEX* format{};
        if (FAILED(micClient->GetMixFormat(&format))) {
            micClient.Reset();
            return;
        }
        const auto result = micClient->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 3000000, 0,
                                                  format, nullptr);
        CoTaskMemFree(format);
        if (FAILED(result) || FAILED(micClient->GetService(IID_PPV_ARGS(micReader.GetAddressOf()))) ||
            FAILED(micClient->Start())) {
            micReader.Reset();
            micClient.Reset();
        }
    }

    void enumerateCameras() {
        auto& group = devices[number(Kind::Camera)];
        group.clear();
        if (!mediaFoundation) mediaFoundation = SUCCEEDED(MFStartup(MF_VERSION));
        ComPtr<IMFAttributes> attrs;
        if (!mediaFoundation || FAILED(MFCreateAttributes(attrs.GetAddressOf(), 1)) ||
            FAILED(attrs->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
                MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID))) return;
        IMFActivate** list{};
        UINT32 count{};
        if (FAILED(MFEnumDeviceSources(attrs.Get(), &list, &count))) return;
        for (UINT32 i = 0; i < count; ++i) {
            ComPtr<IMFActivate> cameraDevice;
            cameraDevice.Attach(list[i]);
            auto id = attribute(cameraDevice.Get(), MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK);
            auto name = attribute(cameraDevice.Get(), MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME);
            if (!id.empty()) group.push_back({name.empty() ? L"Kamera" : std::move(name), std::move(id)});
        }
        CoTaskMemFree(list);
        auto& selected = choice[number(Kind::Camera)];
        if (std::ranges::find(group, selected, &Device::id) == group.end()) {
            selected = group.empty() ? L"" : group.front().id;
        }
    }

    static bool readCamera(const std::wstring& id, CameraSession& session) {
        const auto stop = session.stop.get_token();
        ComPtr<IMFAttributes> device, config;
        struct CameraSource {
            ComPtr<IMFMediaSource> source;
            ComPtr<IMFSourceReader> reader;
            ~CameraSource() {
                if (!source) return;
                const auto start = Clock::now();
                reader.Reset();
                const auto result = source->Shutdown();
                diagnostics::elapsed(diagnostics::Event::CameraShutdown, diagnostics::Domain::HResult,
                                     static_cast<DWORD>(result), start, device_lifecycle::shutdownWarning);
            }
        } cameraSource;
        if (FAILED(MFCreateAttributes(device.GetAddressOf(), 2)) ||
            FAILED(device->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID)) ||
            FAILED(device->SetString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK, id.c_str())) ||
            FAILED(MFCreateDeviceSource(device.Get(), cameraSource.source.GetAddressOf()))) return false;
        if (stop.stop_requested()) return true;
        auto& reader = cameraSource.reader;
        ComPtr<IMFMediaType> format;
        const auto events = Microsoft::WRL::Make<CameraReaderEvents>();
        constexpr DWORD capture = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
        if (!events || FAILED(MFCreateAttributes(config.GetAddressOf(), 2)) ||
            FAILED(config->SetUnknown(MF_SOURCE_READER_ASYNC_CALLBACK, events.Get())) ||
            FAILED(config->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE)) ||
            FAILED(MFCreateSourceReaderFromMediaSource(cameraSource.source.Get(), config.Get(), reader.GetAddressOf())) ||
            FAILED(MFCreateMediaType(format.GetAddressOf())) ||
            FAILED(format->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video)) ||
            FAILED(format->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32)) ||
            FAILED(reader->SetCurrentMediaType(capture, nullptr, format.Get())) ||
            FAILED(reader->GetCurrentMediaType(capture, format.ReleaseAndGetAddressOf()))) return false;
        UINT width{}, height{};
        if (FAILED(MFGetAttributeSize(format.Get(), MF_MT_FRAME_SIZE, &width, &height))) return false;
        LONG stride = static_cast<LONG>(MFGetAttributeUINT32(format.Get(), MF_MT_DEFAULT_STRIDE, width * 4));
        auto next = Clock::now();
        while (!stop.stop_requested()) {
            const auto request = reader->ReadSample(capture, 0, nullptr, nullptr, nullptr, nullptr);
            if (FAILED(request)) {
                diagnostics::log(diagnostics::Event::CameraCapture, diagnostics::Domain::HResult,
                                 static_cast<DWORD>(request));
                break;
            }
            const auto packet = events->take(stop);
            if (!packet) break;
            if (FAILED(packet->status)) {
                diagnostics::log(diagnostics::Event::CameraCapture, diagnostics::Domain::HResult,
                                 static_cast<DWORD>(packet->status));
                break;
            }
            if (packet->flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
            if (packet->flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
                if (FAILED(reader->GetCurrentMediaType(capture, format.ReleaseAndGetAddressOf())) ||
                    FAILED(MFGetAttributeSize(format.Get(), MF_MT_FRAME_SIZE, &width, &height))) break;
                stride = static_cast<LONG>(MFGetAttributeUINT32(format.Get(), MF_MT_DEFAULT_STRIDE, width * 4));
            }
            if (packet->sample && Clock::now() >= next) {
                if (auto image = readFrame(packet->sample.Get(), width, height, stride)) {
                    session.notify(CameraStatus::Streaming, std::move(image));
                }
                next = Clock::now() + std::chrono::milliseconds(85);
            }
        }
        return stop.stop_requested();
    }
};

CallDevices::CallDevices() : state(std::make_unique<State>()) {}
CallDevices::~CallDevices() {
    close();
    if (state->cameraWorker.joinable()) {
        state->cameraWorker.request_stop();
        const auto start = Clock::now();
        const auto waited = WaitForSingleObject(state->cameraWorker.native_handle(),
            static_cast<DWORD>(std::chrono::milliseconds(device_lifecycle::shutdownWarning).count()));
        diagnostics::elapsed(diagnostics::Event::CameraShutdownWait, diagnostics::Domain::Win32,
            waited == WAIT_FAILED ? GetLastError() : waited, start, device_lifecycle::shutdownWarning);
        state->cameraWorker.join();
    }
    if (state->mediaFoundation) MFShutdown();
}

void CallDevices::open() {
    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                     IID_PPV_ARGS(state->audio.ReleaseAndGetAddressOf()));
    state->enumerateAudio(Kind::Output, eRender);
    state->enumerateAudio(Kind::Input, eCapture);
    state->enumerateCameras();
    state->bind(Kind::Output);
    state->bind(Kind::Input);
    sample();
}

void CallDevices::close() {
    stopPreview();
    state->audio.Reset();
    state->bind(Kind::Input);
    state->bind(Kind::Output);
}

void CallDevices::sample() {
    if (state->micReader) {
        UINT32 frames{};
        for (int i = 0; i < 16 && SUCCEEDED(state->micReader->GetNextPacketSize(&frames)) && frames; ++i) {
            BYTE* data{};
            DWORD flags{};
            if (FAILED(state->micReader->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) break;
            state->micReader->ReleaseBuffer(frames);
        }
    }
    if (state->micVolume) {
        BOOL silent{};
        if (SUCCEEDED(state->micVolume->GetMute(&silent))) state->micMuted = silent != FALSE;
    }
    for (size_t i = 0; i < 2; ++i) {
        float peak{};
        if (state->meters[i] && (i == 0 || !state->micMuted)) state->meters[i]->GetPeakValue(&peak);
        state->levels[i] = i == 1 && state->micMuted ? 0 :
            std::max(std::clamp(peak, 0.0f, 1.0f), state->levels[i] * 0.7f);
    }
}

const std::vector<CallDevices::Device>& CallDevices::list(Kind kind) const {
    return state->devices[number(kind)];
}

const CallDevices::Device* CallDevices::selected(Kind kind) const {
    const auto& group = list(kind);
    const auto item = std::ranges::find(group, state->choice[number(kind)], &Device::id);
    return item == group.end() ? nullptr : &*item;
}

void CallDevices::select(Kind kind, size_t index) {
    const auto& group = list(kind);
    if (index >= group.size() || group[index].id == state->choice[number(kind)]) return;
    state->choice[number(kind)] = group[index].id;
    if (kind == Kind::Camera) stopPreview();
    else state->bind(kind);
    sample();
}

float CallDevices::peak(Kind kind) const { return kind == Kind::Camera ? 0 : state->levels[number(kind)]; }
bool CallDevices::muted() const { return state->micMuted; }
bool CallDevices::canMute() const { return state->micVolume != nullptr; }
std::optional<bool> CallDevices::toggleMute() {
    auto volume = state->micVolume;
    if (!volume) {
        ComPtr<IMMDeviceEnumerator> devices;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(devices.GetAddressOf())))) return std::nullopt;
        ComPtr<IMMDevice> mic;
        DWORD current{};
        const auto& selected = state->choice[number(Kind::Input)];
        if (selected.empty() || FAILED(devices->GetDevice(selected.c_str(), mic.GetAddressOf())) ||
            FAILED(mic->GetState(&current)) || !(current & DEVICE_STATE_ACTIVE)) {
            if (FAILED(devices->GetDefaultAudioEndpoint(eCapture, eConsole,
                mic.ReleaseAndGetAddressOf()))) return std::nullopt;
        }
        if (FAILED(mic->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
            reinterpret_cast<void**>(volume.GetAddressOf())))) return std::nullopt;
    }
    BOOL muted{};
    if (FAILED(volume->GetMute(&muted)) || FAILED(volume->SetMute(!muted, nullptr))) {
        return std::nullopt;
    }
    sample();
    return muted == FALSE;
}

void CallDevices::preview(HWND window, UINT message) {
    const auto* device = selected(Kind::Camera);
    if (!device) return;
    const auto id = device->id;
    stopPreview();
    auto camera = std::make_shared<CameraSession>();
    camera->window = window;
    camera->message = message;
    state->camera = camera;
    state->shown = CameraStatus::Starting;
    try {
        if (!state->cameraWorker.joinable()) {
            state->cameraWorker = std::jthread([model = state.get()](std::stop_token stop) {
                model->runCamera(stop);
            });
        }
        {
            const std::lock_guard lock(state->cameraQueueMutex);
            state->cameraRequest = State::CameraRequest{camera, id};
        }
        state->cameraReady.notify_one();
    } catch (...) {
        state->shown = CameraStatus::Failed;
        state->camera.reset();
    }
}

void CallDevices::stopPreview() {
    {
        const std::lock_guard lock(state->cameraQueueMutex);
        state->cameraRequest.reset();
    }
    if (auto camera = std::exchange(state->camera, nullptr)) {
        const std::lock_guard lock(camera->mutex);
        camera->window = nullptr;
        camera->stop.request_stop();
    }
    state->displayed.reset();
    state->shown = CameraStatus::Closed;
}

void CallDevices::receiveFrame() {
    const auto& camera = state->camera;
    if (!camera) return;
    const std::lock_guard lock(camera->mutex);
    if (!camera->posted) return;
    camera->posted = false;
    state->shown = camera->status;
    state->displayed = std::move(camera->frame);
}

CallDevices::CameraStatus CallDevices::cameraStatus() const { return state->shown; }
std::shared_ptr<const CallDevices::Frame> CallDevices::frame() const { return state->displayed; }

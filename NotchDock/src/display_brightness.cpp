#include "display_brightness.h"

#include <oleauto.h>
#include <algorithm>
#include <cmath>
#include <memory>

namespace {
using Microsoft::WRL::ComPtr;

auto bstr(const wchar_t* text) {
    return std::unique_ptr<wchar_t, decltype(&SysFreeString)>(SysAllocString(text), SysFreeString);
}

struct Value {
    VARIANT data{};
    ~Value() { VariantClear(&data); }
    std::wstring string() const { return data.vt == VT_BSTR && data.bstrVal ? data.bstrVal : L""; }
    long integer() const {
        if (data.vt == VT_UI1) return data.bVal;
        if (data.vt == VT_I4) return data.lVal;
        if (data.vt == VT_UI4 && data.ulVal <= LONG_MAX) return static_cast<long>(data.ulVal);
        return -1;
    }
};

std::wstring monitorInstancePrefix(HMONITOR monitor) {
    MONITORINFOEXW info{sizeof(info)};
    if (!GetMonitorInfoW(monitor, &info)) return {};
    DISPLAY_DEVICEW device{sizeof(device)};
    if (!EnumDisplayDevicesW(info.szDevice, 0, &device, EDD_GET_DEVICE_INTERFACE_NAME)) return {};
    std::wstring path = device.DeviceID;
    const auto suffix = path.rfind(L"#{");
    if (!path.starts_with(L"\\\\?\\") || suffix == std::wstring::npos) return {};
    path = path.substr(4, suffix - 4);
    std::ranges::replace(path, L'#', L'\\');
    return path;
}

bool query(IWbemServices* service, const wchar_t* statement, IEnumWbemClassObject** results) {
    const auto language = bstr(L"WQL");
    const auto expression = bstr(statement);
    return language && expression && SUCCEEDED(service->ExecQuery(language.get(), expression.get(),
        WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, results));
}

bool next(IEnumWbemClassObject* results, IWbemClassObject** object) {
    ULONG count{};
    return SUCCEEDED(results->Next(200, 1, object, &count)) && count == 1;
}
}

std::optional<float> DisplayBrightness::open(HMONITOR monitor) {
    close();
    ComPtr<IWbemLocator> locator;
    const auto nameSpace = bstr(L"ROOT\\WMI");
    if (!nameSpace || FAILED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(locator.GetAddressOf())))) return std::nullopt;
    ComPtr<IWbemServices> connection;
    if (FAILED(locator->ConnectServer(nameSpace.get(), nullptr, nullptr, nullptr, WBEM_FLAG_CONNECT_USE_MAX_WAIT, nullptr, nullptr,
        connection.GetAddressOf()))) return std::nullopt;
    if (FAILED(CoSetProxyBlanket(connection.Get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
        RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE))) return std::nullopt;

    const auto prefix = monitorInstancePrefix(monitor);
    const bool singleMonitor = GetSystemMetrics(SM_CMONITORS) == 1;
    ComPtr<IEnumWbemClassObject> monitors;
    if (!query(connection.Get(), L"SELECT * FROM WmiMonitorBrightness WHERE Active=TRUE",
               monitors.GetAddressOf())) return std::nullopt;
    std::wstring target;
    long current = -1;
    unsigned active{};
    bool matched{};
    ComPtr<IWbemClassObject> object;
    while (next(monitors.Get(), object.ReleaseAndGetAddressOf())) {
        ++active;
        Value instance, brightness;
        if (FAILED(object->Get(L"InstanceName", 0, &instance.data, nullptr, nullptr)) ||
            FAILED(object->Get(L"CurrentBrightness", 0, &brightness.data, nullptr, nullptr))) continue;
        const auto id = instance.string();
        const bool matches = !prefix.empty() && id.size() > prefix.size() &&
            id[prefix.size()] == L'_' && _wcsnicmp(id.c_str(), prefix.c_str(), prefix.size()) == 0;
        if (matches || (active == 1 && singleMonitor)) {
            target = id;
            current = brightness.integer();
        }
        if (matches) { matched = true; break; }
    }
    if ((!matched && (!singleMonitor || active != 1)) || target.empty() || current < 0 || current > 100)
        return std::nullopt;

    ComPtr<IEnumWbemClassObject> methods;
    if (!query(connection.Get(), L"SELECT * FROM WmiMonitorBrightnessMethods WHERE Active=TRUE",
               methods.GetAddressOf())) return std::nullopt;
    while (next(methods.Get(), object.ReleaseAndGetAddressOf())) {
        Value instance, path;
        if (FAILED(object->Get(L"InstanceName", 0, &instance.data, nullptr, nullptr)) ||
            _wcsicmp(instance.string().c_str(), target.c_str()) != 0 ||
            FAILED(object->Get(L"__RELPATH", 0, &path.data, nullptr, nullptr))) continue;
        const auto type = bstr(L"WmiMonitorBrightnessMethods");
        ComPtr<IWbemClassObject> definition;
        if (!type || FAILED(connection->GetObject(type.get(), 0, nullptr, definition.GetAddressOf(), nullptr)) ||
            FAILED(definition->GetMethod(L"WmiSetBrightness", 0, inputType.GetAddressOf(), nullptr)))
            return std::nullopt;
        objectPath = path.string();
        if (objectPath.empty()) return std::nullopt;
        service = std::move(connection);
        return static_cast<float>(current) / 100.0f;
    }
    return std::nullopt;
}

bool DisplayBrightness::set(float value) {
    if (!service || !inputType) return false;
    ComPtr<IWbemClassObject> input;
    if (FAILED(inputType->SpawnInstance(0, input.GetAddressOf()))) return false;
    Value timeout, brightness;
    timeout.data.vt = VT_I4;
    timeout.data.lVal = 0;
    brightness.data.vt = VT_UI1;
    brightness.data.bVal = static_cast<BYTE>(std::lround(std::clamp(value, 0.0f, 1.0f) * 100));
    if (FAILED(input->Put(L"Timeout", 0, &timeout.data, 0)) ||
        FAILED(input->Put(L"Brightness", 0, &brightness.data, 0))) return false;
    const auto path = bstr(objectPath.c_str());
    const auto name = bstr(L"WmiSetBrightness");
    ComPtr<IWbemClassObject> output;
    if (!path || !name || FAILED(service->ExecMethod(path.get(), name.get(), 0, nullptr, input.Get(),
        output.GetAddressOf(), nullptr))) return false;
    if (!output) return true;
    Value result;
    const auto status = output->Get(L"ReturnValue", 0, &result.data, nullptr, nullptr);
    if (status == WBEM_E_NOT_FOUND) return true;
    return SUCCEEDED(status) &&
        (result.data.vt == VT_EMPTY || result.data.vt == VT_NULL || result.integer() == 0);
}

void DisplayBrightness::close() {
    service.Reset();
    inputType.Reset();
    objectPath.clear();
}

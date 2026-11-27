#pragma once

#include <windows.h>
#include <wbemidl.h>
#include <wrl/client.h>
#include <optional>
#include <string>

class DisplayBrightness {
public:
    std::optional<float> open(HMONITOR monitor);
    bool set(float value);
    void close();
private:
    Microsoft::WRL::ComPtr<IWbemServices> service;
    Microsoft::WRL::ComPtr<IWbemClassObject> inputType;
    std::wstring objectPath;
};

#include "phone_devices.h"

#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <chrono>
#include <mutex>

namespace phone_devices {
namespace {
constexpr wchar_t key[] = L"Software\\IslandOverlay\\PhoneShare";
std::mutex storeLock;
uint64_t now() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());
}

bool random(Bytes& bytes) {
    return BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()),
                           BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
}

bool write(const wchar_t* name, DWORD type, const void* data, DWORD size) {
    HKEY handle{};
    if (RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &handle, nullptr)
        != ERROR_SUCCESS) return false;
    const auto status = RegSetValueExW(handle, name, 0, type, static_cast<const BYTE*>(data), size);
    RegCloseKey(handle);
    return status == ERROR_SUCCESS;
}

DWORD number(const wchar_t* name, DWORD fallback) {
    DWORD value{}, size = sizeof(value);
    const auto status = RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_DWORD, nullptr, &value, &size);
    return status == ERROR_SUCCESS ? value : fallback;
}

Preferences readPreferences() {
    return {number(L"Remember", 1) == 1, number(L"Automatic", 1) == 1};
}

// Each V1 record is 81 bytes, little-endian timestamps followed by ID, SHA-256 and device kind.
constexpr size_t recordSize = 81;
std::vector<Device> readDevices() {
    std::array<unsigned char, maxDevices * recordSize> buffer{};
    DWORD size = static_cast<DWORD>(buffer.size());
    if (RegGetValueW(HKEY_CURRENT_USER, key, L"DevicesV1", RRF_RT_REG_BINARY, nullptr, buffer.data(), &size)
        != ERROR_SUCCESS || size % recordSize != 0) return {};
    std::vector<Device> result;
    for (size_t offset = 0; offset < size; offset += recordSize) {
        const auto* row = buffer.data() + offset;
        if (row[80] > static_cast<unsigned>(Kind::Android)) continue;
        Device device{};
        for (unsigned i = 0; i < 8; ++i) {
            device.created |= uint64_t{row[i]} << (8 * i);
            device.used |= uint64_t{row[8 + i]} << (8 * i);
        }
        std::copy_n(row + 16, 32, device.id.begin());
        std::copy_n(row + 48, 32, device.hash.begin());
        device.kind = static_cast<Kind>(row[80]);
        if (device.created && device.created <= device.used) result.push_back(device);
    }
    return result;
}

bool saveDevices(const std::vector<Device>& devices) {
    std::array<unsigned char, maxDevices * recordSize> buffer{};
    for (size_t index = 0; index < devices.size(); ++index) {
        auto* row = buffer.data() + index * recordSize;
        const auto& device = devices[index];
        for (unsigned i = 0; i < 8; ++i) {
            row[i] = static_cast<unsigned char>(device.created >> (8 * i));
            row[8 + i] = static_cast<unsigned char>(device.used >> (8 * i));
        }
        std::copy(device.id.begin(), device.id.end(), row + 16);
        std::copy(device.hash.begin(), device.hash.end(), row + 48);
        row[80] = static_cast<unsigned char>(device.kind);
    }
    return write(L"DevicesV1", REG_BINARY, buffer.data(), static_cast<DWORD>(devices.size() * recordSize));
}

std::vector<Device> currentDevices() {
    auto result = readDevices();
    const auto count = result.size();
    purge(result, now());
    if (result.size() != count) saveDevices(result);
    return result;
}
}

std::string randomToken() {
    Bytes bytes{};
    if (!random(bytes)) return {};
    std::string result;
    result.reserve(64);
    constexpr char digits[] = "0123456789abcdef";
    for (auto byte : bytes) {
        result += digits[byte >> 4];
        result += digits[byte & 15];
    }
    return result;
}

std::optional<Bytes> tokenHash(std::string_view token) {
    if (token.size() != 64 || token.find_first_not_of("0123456789abcdef") != token.npos) return {};
    Bytes hash{};
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
                   reinterpret_cast<PUCHAR>(const_cast<char*>(token.data())), static_cast<ULONG>(token.size()),
                   hash.data(), static_cast<ULONG>(hash.size())) < 0) return {};
    return hash;
}

bool equal(const Bytes& a, const Bytes& b) {
    volatile unsigned difference = 0;
    for (size_t i = 0; i < a.size(); ++i) difference = difference | (a[i] ^ b[i]);
    return difference == 0;
}

void purge(std::vector<Device>& devices, uint64_t time) {
    std::erase_if(devices, [time](const Device& device) { return device.used > time || time - device.used >= lifetime; });
}

void add(std::vector<Device>& devices, Device device) {
    if (devices.size() == maxDevices) {
        devices.erase(std::ranges::min_element(devices, {}, &Device::created));
    }
    devices.push_back(device);
}

bool remove(std::vector<Device>& devices, const std::optional<Bytes>& id) {
    return std::erase_if(devices, [&id](const Device& entry) { return !id || equal(*id, entry.id); }) != 0;
}

std::optional<size_t> find(const std::vector<Device>& devices, const Bytes& hash) {
    size_t result = devices.size();
    for (size_t i = 0; i < devices.size(); ++i) {
        const auto mask = size_t{0} - static_cast<size_t>(equal(devices[i].hash, hash));
        result = (result & ~mask) | (i & mask);
    }
    return result == devices.size() ? std::nullopt : std::optional{result};
}

bool rotate(std::vector<Device>& devices, const Bytes& previous, const Bytes& next, uint64_t time) {
    const auto index = find(devices, previous);
    if (!index || equal(previous, next)) return false;
    devices[*index].hash = next;
    devices[*index].used = time;
    return true;
}

Preferences preferences() {
    const std::lock_guard lock(storeLock);
    return readPreferences();
}

bool setPreference(bool automatic, bool enabled) {
    const std::lock_guard lock(storeLock);
    const DWORD value = enabled;
    return write(automatic ? L"Automatic" : L"Remember", REG_DWORD, &value, sizeof(value));
}

std::vector<Device> devices() {
    const std::lock_guard lock(storeLock);
    return currentDevices();
}

bool forget(const std::optional<Bytes>& id) {
    const std::lock_guard lock(storeLock);
    auto entries = currentDevices();
    return !remove(entries, id) || saveDevices(entries);
}

std::optional<Kind> known(const Bytes& hash) {
    const std::lock_guard lock(storeLock);
    if (!readPreferences().remember) return {};
    const auto entries = currentDevices();
    const auto index = find(entries, hash);
    return index ? std::optional{entries[*index].kind} : std::nullopt;
}

bool remember(const Bytes& hash, Kind kind) {
    const std::lock_guard lock(storeLock);
    if (!readPreferences().remember) return false;
    Device entry{};
    if (!random(entry.id)) return false;
    entry.created = entry.used = now();
    entry.hash = hash;
    entry.kind = kind;
    auto entries = currentDevices();
    add(entries, entry);
    return saveDevices(entries);
}

Result rotateKnown(const Bytes& previous, const Bytes& next, bool confirmed) {
    const std::lock_guard lock(storeLock);
    const auto prefs = readPreferences();
    if (!prefs.remember || (!prefs.automatic && !confirmed)) return Result::Unavailable;
    auto entries = currentDevices();
    if (!rotate(entries, previous, next, now())) return Result::Unknown;
    return saveDevices(entries) ? Result::Success : Result::Unavailable;
}

uint32_t port() { return number(L"Port", 0); }
bool savePort(uint32_t value) { return write(L"Port", REG_DWORD, &value, sizeof(value)); }
uint32_t controllerPort() { return number(L"ControllerPort", 0); }
bool saveControllerPort(uint32_t value) { return write(L"ControllerPort", REG_DWORD, &value, sizeof(value)); }

Kind classify(std::string_view agent) {
    if (agent.find("iPhone") != agent.npos) return Kind::IPhone;
    if (agent.find("Android") != agent.npos) return Kind::Android;
    return Kind::Browser;
}

const wchar_t* name(Kind kind) {
    switch (kind) {
    case Kind::IPhone: return L"iPhone";
    case Kind::Android: return L"Android";
    default: return L"Browser";
    }
}

std::wstring lastUsed(uint64_t timestamp) {
    ULARGE_INTEGER utc{};
    utc.QuadPart = (timestamp + 11644473600ULL) * 10000000;
    const FILETIME file{utc.LowPart, utc.HighPart};
    SYSTEMTIME system{}, local{};
    wchar_t result[80]{};
    if (!FileTimeToSystemTime(&file, &system) || !SystemTimeToTzSpecificLocalTime(nullptr, &system, &local) ||
        !GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &local, nullptr, result, ARRAYSIZE(result), nullptr))
        return L"\u2014";
    return result;
}
}

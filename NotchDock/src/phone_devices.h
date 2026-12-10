#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace phone_devices {
using Bytes = std::array<unsigned char, 32>;
enum class Kind : uint32_t { Browser, IPhone, Android };
struct Device {
    uint64_t created{}, used{};
    Bytes id{}, hash{};
    Kind kind{};
};
struct Preferences { bool remember{true}, automatic{true}; };
enum class Result { Success, Unknown, Unavailable };
inline constexpr unsigned maxAttempts = 5;
inline constexpr size_t maxDevices = 10;
inline constexpr uint64_t lifetime = 90 * 24 * 60 * 60;

constexpr bool canRemember(bool enabled, bool optedIn, bool approved) {
    return enabled && optedIn && approved;
}
struct Attempts {
    unsigned failures{};
    bool locked() const { return failures >= maxAttempts; }
    void fail() { if (!locked()) ++failures; }
};

std::string randomToken();
std::optional<Bytes> tokenHash(std::string_view token);
bool equal(const Bytes& a, const Bytes& b);
void purge(std::vector<Device>& devices, uint64_t now);
void add(std::vector<Device>& devices, Device device);
bool remove(std::vector<Device>& devices, const std::optional<Bytes>& id);
std::optional<size_t> find(const std::vector<Device>& devices, const Bytes& hash);
bool rotate(std::vector<Device>& devices, const Bytes& previous, const Bytes& next, uint64_t now);

Preferences preferences();
bool setPreference(bool automatic, bool enabled);
std::vector<Device> devices();
bool forget(const std::optional<Bytes>& id);
std::optional<Kind> known(const Bytes& hash);
bool remember(const Bytes& hash, Kind kind);
Result rotateKnown(const Bytes& hash, const Bytes& next, bool confirmed);
uint32_t port();
bool savePort(uint32_t value);
uint32_t controllerPort();
bool saveControllerPort(uint32_t value);
Kind classify(std::string_view agent);
const wchar_t* name(Kind kind);
std::wstring lastUsed(uint64_t timestamp);
}

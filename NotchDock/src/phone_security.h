#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace phone_security {
enum class Network { Unknown, Public, Private, Domain };
enum class PublicMode { Ask, Block, AllowStrict };
enum class StrictMode { Auto, On, Off };
enum class Action { Ask, Block, Normal, Strict };
struct Settings {
    PublicMode publicMode{};
    StrictMode strictMode{};
    bool allTypes{};
};
constexpr Action decide(Network network, Settings settings, bool oneSessionPermission = false) {
    if (network == Network::Unknown || network == Network::Public) {
        if (settings.publicMode == PublicMode::Block) return Action::Block;
        return oneSessionPermission || settings.publicMode == PublicMode::AllowStrict ? Action::Strict : Action::Ask;
    }
    return settings.strictMode == StrictMode::On ? Action::Strict : Action::Normal;
}

constexpr bool changed(Network start, Network current) { return start != current; }
constexpr bool mayAuthorize(bool strict, bool pinValid, bool approved) {
    return pinValid && (!strict || approved);
}
constexpr bool peerAllowed(bool strict, bool paired, uint32_t owner, uint32_t peer) {
    return !strict || !paired || owner == peer;
}
struct Limits {
    unsigned minutes, digits, failures;
    uint64_t bytes;
    size_t files;
};
constexpr Limits limits(bool strict) {
    return strict ? Limits{2, 8, 3, 256ull * 1024 * 1024, 1} :
                    Limits{5, 6, 5, 1024ull * 1024 * 1024, 100};
}
constexpr bool withinBudget(Limits limit, uint64_t received, size_t files, uint64_t incoming) {
    return files < limit.files && received <= limit.bytes && incoming <= limit.bytes - received;
}

constexpr bool allowedFile(std::wstring_view name, bool allowAll) {
    // Colons are forbidden independently of the extension toggle (NTFS streams).
    if (name.empty() || name.find(L':') != name.npos) return false;
    if (allowAll) return true;
    while (!name.empty() && (name.back() == L' ' || name.back() == L'.')) name.remove_suffix(1);
    const auto dot = name.find_last_of(L'.');
    if (dot == name.npos) return !name.empty();
    const auto suffix = name.substr(dot);
    constexpr std::wstring_view denied[]{
        L".exe", L".dll", L".msi", L".bat", L".cmd", L".ps1", L".psm1", L".vbs", L".vbe",
        L".js", L".jse", L".wsf", L".hta", L".scr", L".lnk", L".url", L".reg", L".jar",
        L".com", L".cpl", L".msc", L".appx", L".msix", L".iso", L".img", L".vhd", L".vhdx",
        L".docm", L".xlsm", L".pptm", L".pif", L".scf", L".chm", L".wsc", L".wsh",
        L".xll", L".xlam", L".dotm", L".potm", L".ppam", L".ppsm", L".sldm", L".msp",
        L".mst", L".inf", L".gadget", L".application", L".appref-ms", L".diagcab",
        L".library-ms", L".search-ms", L".searchconnector-ms", L".settingcontent-ms"
    };
    for (auto extension : denied) {
        if (extension.size() != suffix.size()) continue;
        bool matches = true;
        for (size_t i = 0; i < suffix.size(); ++i) {
            const auto c = suffix[i];
            matches &= (c >= L'A' && c <= L'Z' ? c + (L'a' - L'A') : c) == extension[i];
        }
        if (matches) return false;
    }
    return true;
}

Network category(uint64_t interfaceLuid);
Settings load();
bool save(Settings settings);
}

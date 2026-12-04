#include <winsock2.h>
#include <iphlpapi.h>
#include <netlistmgr.h>
#include <wrl/client.h>

#include "phone_security.h"

namespace phone_security {
namespace {
constexpr wchar_t registry[] = L"Software\\IslandOverlay\\PhoneShare";
constexpr wchar_t valueName[] = L"NetworkPolicyV1";
}

Network category(uint64_t interfaceLuid) {
    using Microsoft::WRL::ComPtr;
    NET_LUID luid{};
    luid.Value = interfaceLuid;
    GUID adapter{};
    ComPtr<INetworkListManager> manager;
    ComPtr<IEnumNetworkConnections> connections;
    if (ConvertInterfaceLuidToGuid(&luid, &adapter) != NO_ERROR ||
        FAILED(CoCreateInstance(CLSID_NetworkListManager, nullptr, CLSCTX_ALL, IID_PPV_ARGS(manager.GetAddressOf()))) ||
        FAILED(manager->GetNetworkConnections(connections.GetAddressOf()))) return Network::Unknown;
    Network result = Network::Unknown;
    for (;;) {
        ComPtr<INetworkConnection> connection;
        const auto status = connections->Next(1, connection.GetAddressOf(), nullptr);
        if (status == S_FALSE) return result;
        if (FAILED(status)) return Network::Unknown;
        GUID id{};
        if (FAILED(connection->GetAdapterId(&id)) || !IsEqualGUID(id, adapter)) continue;
        ComPtr<INetwork> network;
        NLM_NETWORK_CATEGORY type{};
        if (FAILED(connection->GetNetwork(network.GetAddressOf())) || FAILED(network->GetCategory(&type)))
            return Network::Unknown;
        if (type == NLM_NETWORK_CATEGORY_PUBLIC) return Network::Public;
        if (type == NLM_NETWORK_CATEGORY_PRIVATE) result = Network::Private;
        else if (type == NLM_NETWORK_CATEGORY_DOMAIN_AUTHENTICATED && result == Network::Unknown)
            result = Network::Domain;
    }
}

Settings load() {
    DWORD value{}, size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, registry, valueName, RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
        return {};
    const auto publicMode = value & 3, strict = (value >> 2) & 3;
    return {publicMode <= 2 ? static_cast<PublicMode>(publicMode) : PublicMode::Ask,
            strict <= 2 ? static_cast<StrictMode>(strict) : StrictMode::Auto, !!(value & 16)};
}

bool save(Settings settings) {
    const DWORD value = static_cast<DWORD>(settings.publicMode) |
        (static_cast<DWORD>(settings.strictMode) << 2) | (settings.allTypes ? 16 : 0);
    return RegSetKeyValueW(HKEY_CURRENT_USER, registry, valueName, REG_DWORD, &value, sizeof(value)) == ERROR_SUCCESS;
}
}

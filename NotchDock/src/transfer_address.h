#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace transfer_address {
// IPv4 values are in host byte order.
constexpr bool local(uint32_t ip) {
    return (ip >> 24) == 10 || (ip >> 20) == 0xAC1 ||
        (ip >> 16) == 0xC0A8 || (ip >> 16) == 0xA9FE;
}

constexpr bool peerAllowed(uint32_t binding, uint32_t peer, unsigned prefix) {
    if (!prefix || prefix > 32 || !local(binding) || !local(peer)) return false;
    const uint32_t mask = UINT32_MAX << (32 - prefix);
    return (peer & mask) == (binding & mask);
}

constexpr int adapterPriority(bool physical, bool gateway, bool wifi, bool linkLocal) {
    // A real LAN wins over virtual adapters even if a VPN supplies its own gateway.
    return (physical ? 8 : 0) + (gateway ? 4 : 0) + (linkLocal ? 0 : 2) + (wifi ? 1 : 0);
}

inline bool matchesOrigin(std::string_view host, std::string_view origin, bool post,
                          std::string_view expectedHost, std::string_view expectedOrigin) {
    return host == expectedHost && (!post || origin == expectedOrigin);
}

inline std::string httpsBase(std::string_view authority) {
    return "https://" + std::string(authority) + "/";
}

inline std::string httpsLink(std::string_view authority, std::string_view token) {
    return httpsBase(authority) + std::string(token) + "/";
}

// The plaintext responder takes only the selected listener authority, never request data or a session path.
inline std::string httpsRequired(std::string_view authority) {
    const auto body = "Bitte " + httpsBase(authority) + " verwenden";
    return "HTTP/1.1 400 Bad Request\r\nConnection: close\r\n"
           "Content-Type: text/plain; charset=utf-8\r\nCache-Control: no-store\r\n"
           "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
}
}

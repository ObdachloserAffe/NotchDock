#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <bcrypt.h>

#include "phone_share.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <thread>
#include <utility>

namespace {
struct Address {
    sockaddr_in endpoint{};
    uint32_t mask{};
    int priority{};
};

Address localAddress() {
    ULONG bytes = 15000;
    std::vector<unsigned char> buffer(bytes);
    constexpr ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
        GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_INCLUDE_GATEWAYS;
    auto status = GetAdaptersAddresses(AF_INET, flags, nullptr,
        reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &bytes);
    if (status == ERROR_BUFFER_OVERFLOW) {
        buffer.resize(bytes);
        status = GetAdaptersAddresses(AF_INET, flags, nullptr,
            reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &bytes);
    }
    Address result{};
    if (status != NO_ERROR) return result;
    for (auto* adapter = reinterpret_cast<const IP_ADAPTER_ADDRESSES*>(buffer.data());
         adapter; adapter = adapter->Next) {
        if (adapter->OperStatus != IfOperStatusUp) continue;
        const int type = adapter->IfType == IF_TYPE_IEEE80211 ? 2 :
            adapter->IfType == IF_TYPE_ETHERNET_CSMACD ? 1 : 0;
        if (!type) continue;
        const int priority = type + (adapter->FirstGatewayAddress ? 2 : 0);
        for (auto* node = adapter->FirstUnicastAddress; node; node = node->Next) {
            if (!node->Address.lpSockaddr || node->Address.lpSockaddr->sa_family != AF_INET ||
                priority <= result.priority) continue;
            const auto endpoint = *reinterpret_cast<const sockaddr_in*>(node->Address.lpSockaddr);
            const auto ip = ntohl(endpoint.sin_addr.s_addr);
            const bool privateIp = (ip >> 24) == 10 || (ip >> 20) == 0xAC1 ||
                (ip >> 16) == 0xC0A8 || (ip >> 16) == 0xA9FE;
            const auto prefix = node->OnLinkPrefixLength;
            if (!privateIp || !prefix || prefix > 32) continue;
            result = {endpoint, 0xFFFFFFFFu << (32 - prefix), priority};
        }
    }
    return result;
}

std::string utf8(std::wstring_view value) {
    const int size = static_cast<int>(value.size());
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, value.data(), size, nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<size_t>(bytes), '\0');
    if (bytes) WideCharToMultiByte(CP_UTF8, 0, value.data(), size, result.data(), bytes, nullptr, nullptr);
    return result;
}

std::string escapeHtml(std::string_view text) {
    std::string result;
    for (char ch : text) {
        switch (ch) {
        case '&': result += "&amp;"; break;
        case '<': result += "&lt;"; break;
        case '>': result += "&gt;"; break;
        case '"': result += "&quot;"; break;
        default: result += ch;
        }
    }
    return result;
}

std::string encodeFilename(std::string_view name) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string encoded;
    for (const auto ch : name) {
        const auto value = static_cast<unsigned char>(ch);
        if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
            (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == '_') {
            encoded += ch;
        } else {
            encoded += '%';
            encoded += hex[value >> 4];
            encoded += hex[value & 15];
        }
    }
    return encoded;
}

std::string token() {
    std::array<unsigned char, 12> bytes{};
    if (BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return {};
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    for (const auto value : bytes) {
        result += hex[value >> 4];
        result += hex[value & 15];
    }
    return result;
}
}

struct PhoneShare::State {
    struct File {
        std::unique_ptr<void, decltype(&CloseHandle)> handle{nullptr, CloseHandle};
        std::string name;
        uint64_t size{};
    };

    bool winsock{};
    SOCKET listener{INVALID_SOCKET};
    HANDLE ready{};
    HANDLE closing{};
    Address address;
    std::string path;
    std::vector<File> files;
    std::jthread worker;

    ~State() {
        if (worker.joinable()) {
            worker.request_stop();
            SetEvent(closing);
            worker.join();
        }
        if (listener != INVALID_SOCKET) closesocket(listener);
        if (ready) WSACloseEvent(ready);
        if (closing) CloseHandle(closing);
        if (winsock) WSACleanup();
    }

    void addFiles(const FileShelf& shelf) {
        for (const auto& entry : shelf.entries()) {
            const HANDLE file = CreateFileW(entry.path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
            if (file == INVALID_HANDLE_VALUE) continue;
            File item;
            item.handle.reset(file);
            LARGE_INTEGER size{};
            if (GetFileType(file) != FILE_TYPE_DISK || !GetFileSizeEx(file, &size) || size.QuadPart < 0) continue;
            item.name = utf8(entry.name);
            item.size = static_cast<uint64_t>(size.QuadPart);
            files.push_back(std::move(item));
        }
    }

    bool sendAll(SOCKET socket, std::string_view bytes, std::stop_token stop) const {
        while (!bytes.empty() && !stop.stop_requested()) {
            const int sent = send(socket, bytes.data(), static_cast<int>(std::min<size_t>(bytes.size(), 65536)), 0);
            if (sent <= 0) return false;
            bytes.remove_prefix(static_cast<size_t>(sent));
        }
        return bytes.empty();
    }

    static std::string headers(std::string_view status, std::string_view content, uint64_t size) {
        return "HTTP/1.1 " + std::string(status) + "\r\nContent-Type: " + std::string(content) +
            "\r\nContent-Length: " + std::to_string(size) +
            "\r\nConnection: close\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer"
            "\r\nX-Content-Type-Options: nosniff\r\n";
    }

    void download(SOCKET socket, File& file, std::stop_token stop) {
        const auto header = headers("200 OK", "application/octet-stream", file.size) +
            "Content-Disposition: attachment; filename=\"download\"; filename*=UTF-8''" +
            encodeFilename(file.name) + "\r\n\r\n";
        if (!SetFilePointerEx(file.handle.get(), {}, nullptr, FILE_BEGIN) || !sendAll(socket, header, stop)) return;
        std::array<char, 65536> buffer{};
        uint64_t remaining = file.size;
        while (remaining && !stop.stop_requested()) {
            DWORD read{};
            const auto limit = static_cast<DWORD>(std::min<uint64_t>(remaining, buffer.size()));
            if (!ReadFile(file.handle.get(), buffer.data(), limit, &read, nullptr) || !read ||
                !sendAll(socket, {buffer.data(), read}, stop)) return;
            remaining -= read;
        }
    }

    void request(SOCKET socket, std::stop_token stop) {
        constexpr DWORD timeout = 1200;
        setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
        setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
        std::array<char, 8192> buffer{};
        size_t used{};
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        std::string_view header;
        while (used < buffer.size() && !stop.stop_requested() && std::chrono::steady_clock::now() < deadline) {
            const int read = recv(socket, buffer.data() + used, static_cast<int>(buffer.size() - used), 0);
            if (read <= 0) return;
            used += static_cast<size_t>(read);
            header = {buffer.data(), used};
            if (header.find("\r\n\r\n") != std::string_view::npos) break;
        }
        if (header.find("\r\n\r\n") == std::string_view::npos || !header.starts_with("GET ")) return;
        const size_t end = header.find(' ', 4);
        if (end == std::string_view::npos || end > header.find("\r\n")) return;
        const auto url = header.substr(4, end - 4);
        if (url == path || url == path + "/") {
            std::string body = "<!doctype html><html lang=de><meta charset=utf-8>"
                "<meta name=viewport content=\"width=device-width, initial-scale=1\">"
                "<title>NotchDock</title><style>body{background:#111;color:#fff;"
                "font:16px system-ui;margin:24px}a{display:block;background:#222;color:#fff;"
                "padding:14px;margin:8px 0;border-radius:10px;overflow-wrap:anywhere}</style>"
                "<h1>Dateien herunterladen</h1>";
            for (size_t i = 0; i < files.size(); ++i) {
                body += "<a download href=\"" + path + "/" + std::to_string(i) + "\">" +
                    escapeHtml(files[i].name) + "</a>";
            }
            sendAll(socket, headers("200 OK", "text/html; charset=utf-8", body.size()) +
                "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; frame-ancestors 'none'"
                "\r\n\r\n" + body, stop);
            return;
        }
        if (url.starts_with(path) && url.size() > path.size() && url[path.size()] == '/') {
            const auto number = url.substr(path.size() + 1);
            size_t index{};
            const auto result = std::from_chars(number.data(), number.data() + number.size(), index);
            if (result.ec == std::errc{} && result.ptr == number.data() + number.size() && index < files.size()) {
                download(socket, files[index], stop);
                return;
            }
        }
        sendAll(socket, headers("404 Not Found", "text/plain", 0) + "\r\n", stop);
    }

    void serve(std::stop_token stop) {
        const HANDLE events[]{closing, ready};
        while (WaitForMultipleObjects(ARRAYSIZE(events), events, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
            WSANETWORKEVENTS network{};
            if (WSAEnumNetworkEvents(listener, ready, &network) == SOCKET_ERROR) return;
            while (!stop.stop_requested()) {
                sockaddr_in peer{};
                int length = sizeof(peer);
                const SOCKET client = accept(listener, reinterpret_cast<sockaddr*>(&peer), &length);
                if (client == INVALID_SOCKET) break;
                const auto local = ntohl(address.endpoint.sin_addr.s_addr);
                if ((ntohl(peer.sin_addr.s_addr) & address.mask) == (local & address.mask)) {
                    u_long blocking = 0;
                    if (WSAEventSelect(client, nullptr, 0) == 0 &&
                        ioctlsocket(client, FIONBIO, &blocking) == 0) request(client, stop);
                }
                closesocket(client);
            }
        }
    }
};

PhoneShare::PhoneShare() = default;
PhoneShare::~PhoneShare() = default;
void PhoneShare::stop() { state.reset(); }
size_t PhoneShare::count() const { return state ? state->files.size() : 0; }

bool PhoneShare::start(const FileShelf& shelf) {
    stop();
    failure.clear();
    auto pending = std::make_unique<State>();
    pending->addFiles(shelf);
    if (pending->files.empty()) {
        failure = L"Keine lesbaren Dateien in der Ablage.";
        return false;
    }
    WSADATA winsock{};
    pending->winsock = WSAStartup(MAKEWORD(2, 2), &winsock) == 0;
    pending->address = localAddress();
    if (!pending->winsock || !pending->address.priority) {
        failure = L"Kein lokales WLAN oder Ethernet gefunden.";
        return false;
    }
    failure = L"Lokale Freigabe konnte nicht gestartet werden.";
    auto& endpoint = pending->address.endpoint;
    endpoint.sin_port = 0;
    pending->listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    pending->ready = WSACreateEvent();
    pending->closing = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (pending->listener == INVALID_SOCKET || !pending->ready || !pending->closing) return false;
    const BOOL exclusive = TRUE;
    int length = sizeof(endpoint);
    if (setsockopt(pending->listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                   reinterpret_cast<const char*>(&exclusive), sizeof(exclusive)) != 0 ||
        bind(pending->listener, reinterpret_cast<const sockaddr*>(&endpoint), sizeof(endpoint)) != 0 ||
        getsockname(pending->listener, reinterpret_cast<sockaddr*>(&endpoint), &length) != 0 ||
        WSAEventSelect(pending->listener, pending->ready, FD_ACCEPT) != 0 ||
        listen(pending->listener, SOMAXCONN) != 0) return false;
    char host[INET_ADDRSTRLEN]{};
    if (!InetNtopA(AF_INET, &endpoint.sin_addr, host, ARRAYSIZE(host))) return false;
    const auto secret = token();
    if (secret.empty()) return false;
    pending->path = "/" + secret;
    qr = encode("http://" + std::string(host) + ":" + std::to_string(ntohs(endpoint.sin_port)) + pending->path);
    try {
        pending->worker = std::jthread([server = pending.get()](std::stop_token stop) {
            server->serve(stop);
        });
    } catch (...) {
        return false;
    }
    state = std::move(pending);
    failure.clear();
    return true;
}

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <bcrypt.h>

#include "phone_share.h"
#include "phone_devices.h"
#include "phone_security.h"
#include "diagnostics.h"
#include "transfer_address.h"
#include "transfer_tls.h"
#include "transfer_filenames.h"
#include "transfer_request.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <thread>
#include <filesystem>
#include <mutex>
#include <atomic>
#include <shlobj.h>
#include <utility>
#include <cstring>

namespace {
using transfer_filenames::encodeFilename;
using transfer_filenames::uploadName;
struct Address {
    sockaddr_in endpoint{};
    NET_LUID interfaceId{};
    uint32_t metric{};
    unsigned prefix{};
    int priority{-1};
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
        const bool wifi = adapter->IfType == IF_TYPE_IEEE80211;
        if (!wifi && adapter->IfType != IF_TYPE_ETHERNET_CSMACD) continue;
        MIB_IF_ROW2 row{};
        row.InterfaceLuid = adapter->Luid;
        const bool physical = GetIfEntry2(&row) == NO_ERROR && row.InterfaceAndOperStatusFlags.HardwareInterface;
        bool gateway = false;
        for (auto* entry = adapter->FirstGatewayAddress; entry; entry = entry->Next) {
            if (entry->Address.lpSockaddr && entry->Address.lpSockaddr->sa_family == AF_INET) {
                gateway = true;
                break;
            }
        }
        for (auto* node = adapter->FirstUnicastAddress; node; node = node->Next) {
            if (!node->Address.lpSockaddr || node->Address.lpSockaddr->sa_family != AF_INET ||
                (node->DadState != IpDadStatePreferred && node->DadState != IpDadStateDeprecated)) continue;
            const auto endpoint = *reinterpret_cast<const sockaddr_in*>(node->Address.lpSockaddr);
            const auto ip = ntohl(endpoint.sin_addr.s_addr);
            const auto prefix = node->OnLinkPrefixLength;
            if (!transfer_address::local(ip) || !prefix || prefix > 32) continue;
            const auto priority = transfer_address::adapterPriority(physical, gateway, wifi, (ip >> 16) == 0xA9FE);
            if (priority < result.priority ||
                (priority == result.priority && adapter->Ipv4Metric >= result.metric)) continue;
            result = {endpoint, adapter->Luid, adapter->Ipv4Metric, prefix, priority};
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

std::wstring receiveDirectory(const std::wstring& custom) {
    std::error_code error;
    std::filesystem::path folder;
    if (!custom.empty()) {
        folder = custom;
        if (!folder.is_absolute() || !std::filesystem::is_directory(folder, error)) return {};
    } else {
        PWSTR downloads{};
        if (FAILED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &downloads))) return {};
        folder = std::filesystem::path(downloads) / L"NotchDock";
        CoTaskMemFree(downloads);
    }
    folder /= L"Eingang";
    std::filesystem::create_directories(folder, error);
    const auto flags = GetFileAttributesW(folder.c_str());
    if (error || flags == INVALID_FILE_ATTRIBUTES || !(flags & FILE_ATTRIBUTE_DIRECTORY) ||
        (flags & FILE_ATTRIBUTE_REPARSE_POINT)) return {};
    return folder.native();
}

constexpr uint64_t uploadLimit = 256ull * 1024 * 1024;
constexpr int acceptedDecision = 10, declinedDecision = 11;
using Clock = std::chrono::steady_clock;

std::string pairingCode(unsigned digits) {
    const uint32_t range = digits == 8 ? 100000000 : 1000000;
    const uint32_t limit = UINT32_MAX - UINT32_MAX % range;
    uint32_t value{};
    do {
        if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&value), sizeof(value),
                            BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return {};
    } while (value >= limit);
    return std::to_string(range + value % range).substr(1);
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

std::string qrToken() {
    std::array<unsigned char, 12> bytes{};
    if (BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return {};
    constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string result;
    for (size_t i = 0; i < bytes.size(); i += 3) {
        const unsigned value = (unsigned{bytes[i]} << 16) | (unsigned{bytes[i + 1]} << 8) | bytes[i + 2];
        for (int shift = 18; shift >= 0; shift -= 6) result += alphabet[(value >> shift) & 63];
    }
    return result;
}

bool bindSession(SOCKET listener, sockaddr_in& endpoint) {
    constexpr uint32_t first = 49152, count = 16384;
    const uint32_t stored = phone_devices::port();
    for (unsigned attempt = 0; attempt < 32; ++attempt) {
        uint32_t port = stored;
        if (attempt || port < first || port >= first + count) {
            uint16_t random{};
            if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&random), sizeof(random),
                                BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return false;
            port = first + random % count;
        }
        endpoint.sin_port = htons(static_cast<uint16_t>(port));
        if (bind(listener, reinterpret_cast<const sockaddr*>(&endpoint), sizeof(endpoint)) == 0)
            return port == stored || phone_devices::savePort(port);
        const auto error = WSAGetLastError();
        if (error != WSAEADDRINUSE && error != WSAEACCES) return false;
    }
    return false;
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
    HANDLE decision{};
    HANDLE addressNotification{};
    Address address;
    std::unique_ptr<transfer_tls::Certificate> tls;
    std::wstring shownUrl, shownFingerprint;
    phone_security::Network network{};
    bool strictMode{}, allowAllTypes{};
    std::atomic_bool networkLost{};
    std::atomic_bool transferred{};
    std::mutex peerLock;
    std::wstring shownPeer;
    std::string path, authority, origin, pin, browserToken;
    std::wstring shownPin;
    Clock::time_point expires{};
    uint32_t pairedAddress{};
    phone_devices::Attempts attempts;
    std::atomic_int prompt{};
    std::atomic_int connectedKind{-1};
    std::optional<phone_devices::Bytes> connectedDevice;
    std::atomic_bool paired{};
    std::atomic_bool pairingLocked{};
    std::atomic_bool markingFailed{};
    std::vector<File> files;
    HWND owner{};
    std::wstring receiveFolder;
    std::mutex receivedLock;
    std::mutex connectionLock;
    SOCKET connection{INVALID_SOCKET};
    std::atomic_bool finished{};
    std::atomic_bool addressLost{};
    std::vector<std::wstring> received;
    uint64_t transferredBytes{};
    size_t transferredFiles{};
    std::jthread worker;
    struct HandshakeBudget { uint32_t peer; Clock::time_point retry; unsigned failures; };
    std::vector<HandshakeBudget> handshakes;

    void interrupt() {
        SetEvent(closing);
        const std::lock_guard lock(connectionLock);
        if (connection != INVALID_SOCKET) shutdown(connection, SD_BOTH);
    }

    void requestStop() {
        if (!worker.joinable()) return;
        worker.request_stop();
        interrupt();
    }

    static void CALLBACK addressChanged(void* context, PMIB_UNICASTIPADDRESS_ROW row,
                                        MIB_NOTIFICATION_TYPE change) {
        auto& self = *static_cast<State*>(context);
        if (!row || row->Address.si_family != AF_INET || row->InterfaceLuid.Value != self.address.interfaceId.Value ||
            row->Address.Ipv4.sin_addr.s_addr != self.address.endpoint.sin_addr.s_addr) return;
        if (change != MibDeleteInstance &&
            row->OnLinkPrefixLength == self.address.prefix &&
            (row->DadState == IpDadStatePreferred || row->DadState == IpDadStateDeprecated)) return;
        if (self.addressLost.exchange(true)) return;
        self.interrupt();
        PostMessageW(self.owner, PhoneShare::receivedMessage, 0, 0);
    }

    void monitorNetwork(std::stop_token stop) {
        const auto apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(apartment)) {
            networkLost = true;
            interrupt();
            return;
        }
        while (!stop.stop_requested() && WaitForSingleObject(closing, 1000) == WAIT_TIMEOUT) {
            if (phone_security::changed(network, phone_security::category(address.interfaceId.Value))) {
                networkLost = true;
                interrupt();
                PostMessageW(owner, PhoneShare::receivedMessage, 0, 0);
                break;
            }
        }
        CoUninitialize();
    }

    bool watchAddress() {
        if (NotifyUnicastIpAddressChange(AF_INET, addressChanged, this, FALSE, &addressNotification) != NO_ERROR)
            return false;
        MIB_UNICASTIPADDRESS_ROW row{};
        InitializeUnicastIpAddressEntry(&row);
        row.InterfaceLuid = address.interfaceId;
        row.Address.Ipv4 = address.endpoint;
        row.Address.Ipv4.sin_port = 0;
        return GetUnicastIpAddressEntry(&row) == NO_ERROR && row.OnLinkPrefixLength == address.prefix &&
            (row.DadState == IpDadStatePreferred || row.DadState == IpDadStateDeprecated) && !addressLost;
    }

    ~State() {
        if (addressNotification) CancelMibChangeNotify2(addressNotification);
        requestStop();
        if (worker.joinable()) worker.join();
        if (listener != INVALID_SOCKET) closesocket(listener);
        if (ready) WSACloseEvent(ready);
        if (closing) CloseHandle(closing);
        if (decision) CloseHandle(decision);
        if (winsock) WSACleanup();
    }

    void addFiles(const std::vector<FileShelf::Entry>& snapshot, std::stop_token stop) {
        for (const auto& entry : snapshot) {
            if (stop.stop_requested()) break;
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

    static std::string headers(std::string_view status, std::string_view content, uint64_t size) {
        return "HTTP/1.1 " + std::string(status) + "\r\nContent-Type: " + std::string(content) +
            "\r\nContent-Length: " + std::to_string(size) +
            "\r\nConnection: close\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer"
            "\r\nX-Content-Type-Options: nosniff\r\n";
    }

    void reply(transfer_tls::Stream& stream, std::string_view status, std::string_view message, std::stop_token stop) {
        if (stop.stop_requested()) return;
        stream.write(headers(status, "text/plain; charset=utf-8", message.size()) + "\r\n" +
                std::string(message));
    }

    void download(transfer_tls::Stream& stream, File& file, std::stop_token stop) {
        if (!phone_security::withinBudget(phone_security::limits(strictMode), transferredBytes, transferredFiles, file.size))
            return reply(stream, "413 Content Too Large", "Transferlimit dieser Sitzung erreicht.", stop);
        const auto header = headers("200 OK", "application/octet-stream", file.size) +
            "Content-Disposition: attachment; filename=\"download\"; filename*=UTF-8''" +
            encodeFilename(file.name) + "\r\n\r\n";
        if (!SetFilePointerEx(file.handle.get(), {}, nullptr, FILE_BEGIN) || !stream.write(header)) return;
        std::array<char, 65536> buffer{};
        uint64_t remaining = file.size;
        while (remaining && !stop.stop_requested() && Clock::now() < expires) {
            DWORD read{};
            const auto limit = static_cast<DWORD>(std::min<uint64_t>(remaining, buffer.size()));
            if (!ReadFile(file.handle.get(), buffer.data(), limit, &read, nullptr) || !read ||
                !stream.write({buffer.data(), read})) return;
            remaining -= read;
        }
        if (!remaining) {
            transferredBytes += file.size;
            ++transferredFiles;
            transferred = true;
        }
    }

    void upload(transfer_tls::Stream& stream, const transfer_request::Request& request, std::stop_token stop) {
        const auto reply = [&](std::string_view status) {
            std::string_view message = "Ungueltiger oder abgebrochener Upload.";
            if (status.starts_with("413")) message = "Upload-Limit dieser Sitzung erreicht.";
            if (status.starts_with("415")) message = "Dateityp aus Sicherheitsgr\xC3\xBCnden nicht erlaubt";
            if (status.starts_with("503")) message = "Der Empfangsordner ist nicht verfuegbar.";
            if (status.starts_with("507")) message = "Datei konnte nicht gespeichert werden.";
            if (status.starts_with("422")) message = "Herkunftsschutz nicht verfuegbar. Datei verworfen.";
            if (status.starts_with("500")) message = "Interner Fehler beim Speichern.";
            if (status.starts_with("201")) message = "Datei gespeichert und mit Herkunftsschutz markiert.";
            this->reply(stream, status, message, stop);
        };
        const auto size = request.contentLength.value_or(0);
        auto body = request.body;
        const auto name = uploadName(request.filename, true);
        if (!request.contentLength || request.filename.empty()) return reply("400 Bad Request");
        if (!phone_security::allowedFile(name, allowAllTypes)) return reply("415 Unsupported Media Type");
        if (size > uploadLimit ||
            !phone_security::withinBudget(phone_security::limits(strictMode), transferredBytes, transferredFiles, size))
            return reply("413 Content Too Large");
        if (receiveFolder.empty()) return reply("503 Service Unavailable");

        const auto suffix = token();
        if (suffix.empty()) return reply("500 Internal Server Error");
        const std::wstring prefix(suffix.begin(), suffix.end());
        const auto directory = std::filesystem::path(receiveFolder);
        const auto temp = directory / (L".notchdock-" + prefix + L".part");
        auto destination = directory / name;
        const auto file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                     FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (file == INVALID_HANDLE_VALUE) return reply("507 Insufficient Storage");
        struct PendingFile {
            const std::filesystem::path& path;
            bool published{};
            ~PendingFile() { if (!published) DeleteFileW(path.c_str()); }
        } pending{temp};
        std::unique_ptr<void, decltype(&CloseHandle)> fileHandle(file, CloseHandle);
        std::array<char, 65536> buffer{};
        uint64_t remaining = size;
        bool success = true;
        const auto deadline = std::min(expires, Clock::now() + std::chrono::minutes(2));
        while (!stop.stop_requested() && Clock::now() < deadline) {
            if (!body.empty()) {
                DWORD written{};
                const auto length = static_cast<DWORD>(body.size());
                if (!WriteFile(file, body.data(), length, &written, nullptr) || written != length) {
                    success = false;
                    break;
                }
                remaining -= written;
            }
            if (!remaining) break;
            const int read = stream.read({buffer.data(), static_cast<size_t>(std::min<uint64_t>(remaining, buffer.size()))}, std::min(deadline, Clock::now() + std::chrono::seconds(5)));
            if (read <= 0) break;
            body = {buffer.data(), static_cast<size_t>(read)};
        }
        fileHandle.reset();
        if (!success || remaining || stop.stop_requested() || Clock::now() >= deadline) {
            return reply(success ? "400 Bad Request" : "507 Insufficient Storage");
        }

        // Fail closed when the destination cannot preserve Windows' origin marker.
        const auto zone = temp.native() + L":Zone.Identifier";
        const auto marker = CreateFileW(zone.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        bool marked = false;
        DWORD markingError = marker == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
        if (marker != INVALID_HANDLE_VALUE) {
            constexpr char contents[] = "[ZoneTransfer]\r\nZoneId=3\r\n";
            DWORD written{};
            marked = WriteFile(marker, contents, sizeof(contents) - 1, &written, nullptr) &&
                     written == sizeof(contents) - 1 && FlushFileBuffers(marker);
            if (!marked) markingError = GetLastError();
            CloseHandle(marker);
        }
        if (!marked) {
            diagnostics::log(diagnostics::Event::TransferMarker, diagnostics::Domain::Win32,
                             markingError ? markingError : ERROR_WRITE_FAULT);
            markingFailed = true;
            PostMessageW(owner, PhoneShare::receivedMessage, 0, 0);
            return reply("422 Unprocessable Content");
        }
        if (stop.stop_requested() || addressLost || networkLost || Clock::now() >= expires) {
            return;
        }
        if (!MoveFileExW(temp.c_str(), destination.c_str(), 0)) {
            destination = directory / (prefix + L"-" + name);
            if (!MoveFileExW(temp.c_str(), destination.c_str(), 0)) {
                return reply("507 Insufficient Storage");
            }
        }
        pending.published = true;
        {
            const std::scoped_lock lock(receivedLock);
            received.push_back(destination.native());
        }
        ++transferredFiles;
        transferredBytes += size;
        transferred = true;
        PostMessageW(owner, PhoneShare::receivedMessage, 0, 0);
        reply("201 Created");
    }

    bool confirm(PhoneShare::Approval action, std::stop_token stop) {
        ResetEvent(decision);
        prompt = static_cast<int>(action);
        const HANDLE events[]{closing, decision};
        const auto limit = std::min(expires, Clock::now() + std::chrono::seconds(25));
        if (PostMessageW(owner, PhoneShare::receivedMessage, 0, 0)) {
            const auto time = std::chrono::ceil<std::chrono::milliseconds>(limit - Clock::now()).count();
            if (time > 0) WaitForMultipleObjects(ARRAYSIZE(events), events, FALSE, static_cast<DWORD>(time));
        }
        const bool allow = prompt.exchange(0) == acceptedDecision && !stop.stop_requested() &&
            !addressLost && !networkLost && Clock::now() < limit;
        PostMessageW(owner, PhoneShare::receivedMessage, 0, 0);
        return allow;
    }

    void authorize(transfer_tls::Stream& stream, uint32_t peer, std::stop_token stop, const std::string& device = {}) {
        if (stop.stop_requested() || addressLost || networkLost || Clock::now() >= expires) return;
        pairedAddress = peer;
        paired = true;
        PostMessageW(owner, PhoneShare::receivedMessage, 0, 0);
        stream.write( headers(device.empty() ? "204 No Content" : "200 OK", "text/plain", device.size()) +
            "Set-Cookie: nd_session=" + browserToken + "; Path=" + path +
            "; Secure; HttpOnly; SameSite=Strict; Max-Age=" + std::to_string(phone_security::limits(strictMode).minutes * 60) +
            "\r\n\r\n" + device);
    }

    void request(transfer_tls::Stream& stream, uint32_t peer, std::stop_token stop) {
        std::array<char, transfer_request::maxHeaderBytes> buffer{};
        size_t used{};
        const auto deadline = std::min(expires, Clock::now() + std::chrono::seconds(3));
        std::string_view header;
        while (used < buffer.size() && !stop.stop_requested() && std::chrono::steady_clock::now() < deadline) {
            const int read = stream.read({buffer.data() + used, buffer.size() - used}, deadline);
            if (read <= 0) return;
            used += static_cast<size_t>(read);
            header = {buffer.data(), used};
            if (header.find("\r\n\r\n") != std::string_view::npos) break;
        }
        if (used == buffer.size() && header.find("\r\n\r\n") == header.npos)
            return reply(stream, "431 Request Header Fields Too Large", "Ungueltige Header.", stop);
        const auto request = transfer_request::parse(header);
        if (!request) return reply(stream, "400 Bad Request", "Ungueltige HTTP-Anfrage.", stop);
        const auto url = request->target;
        const bool post = request->post;
        auto cookie = request->cookie;
        if (addressLost || networkLost || Clock::now() >= expires) return;
        if (url.size() < path.size() || !transfer_request::secretMatches(url.substr(0, path.size()), path) ||
            (url.size() > path.size() && url[path.size()] != '/'))
            return reply(stream, "404 Not Found", "Freigabe nicht gefunden.", stop);
        if (!transfer_address::matchesOrigin(request->host, request->origin, post, authority, origin))
            return reply(stream, "403 Forbidden", "Anfrage stammt nicht von dieser Freigabeseite.", stop);

        const auto route = url.substr(path.size());
        if (post && (route == "/pair" || route == "/device")) {
            if (request->contentLength.value_or(0) != 0)
                return reply(stream, "400 Bad Request", "Ungueltige HTTP-Anfrage.", stop);
            if (paired) return reply(stream, "409 Conflict", "Freigabe ist bereits gekoppelt.", stop);
            const auto maximum = phone_security::limits(strictMode).failures;
            if (attempts.failures >= maximum)
                return reply(stream, "429 Too Many Requests", "Kopplung gesperrt. Am PC eine neue Freigabe starten.", stop);
            const auto invalid = [&](bool device) {
                attempts.fail();
                if (attempts.failures >= maximum) {
                    pairingLocked = true;
                    PostMessageW(owner, PhoneShare::receivedMessage, 0, 0);
                    return reply(stream, "429 Too Many Requests", "Kopplung gesperrt. Am PC eine neue Freigabe starten.", stop);
                }
                reply(stream, device ? "401 Unauthorized" : "403 Forbidden",
                      device ? "Ger\xC3\xA4t nicht bekannt. Bitte mit Code koppeln." : "Kopplungscode stimmt nicht.", stop);
            };
            const auto prefs = phone_devices::preferences();
            if (route == "/device") {
                if (strictMode || !prefs.remember)
                    return reply(stream, "403 Forbidden", "Gemerkte Ger\xC3\xA4te sind am PC deaktiviert.", stop);
                const auto hash = phone_devices::tokenHash(request->device);
                const auto kind = hash ? phone_devices::known(*hash) : std::nullopt;
                if (!kind) return invalid(true);
                const bool confirmed = !prefs.automatic && confirm(PhoneShare::Approval::Connect, stop);
                if (!prefs.automatic && !confirmed)
                    return reply(stream, "403 Forbidden", "Am PC nicht zugelassen. Bitte mit Code koppeln.", stop);
                if (stop.stop_requested() || Clock::now() >= expires) return;
                const auto next = phone_devices::randomToken();
                const auto nextHash = phone_devices::tokenHash(next);
                if (!nextHash) return reply(stream, "503 Service Unavailable", "Bitte mit Code koppeln.", stop);
                const auto result = phone_devices::rotateKnown(*hash, *nextHash, confirmed);
                if (result == phone_devices::Result::Unknown) return invalid(true);
                if (result != phone_devices::Result::Success)
                    return reply(stream, "503 Service Unavailable", "Bitte mit Code koppeln.", stop);
                connectedDevice = *nextHash;
                connectedKind = static_cast<int>(*kind);
                return authorize(stream, peer, stop, next);
            }
            const bool pinValid = transfer_request::secretMatches(request->pin, pin);
            if (!pinValid) return invalid(false);
            if (strictMode) {
                char text[INET_ADDRSTRLEN]{};
                IN_ADDR addressValue{};
                addressValue.s_addr = peer;
                if (!InetNtopA(AF_INET, &addressValue, text, ARRAYSIZE(text)))
                    return reply(stream, "403 Forbidden", "Ger\xC3\xA4t nicht identifizierbar.", stop);
                {
                    const std::lock_guard lock(peerLock);
                    shownPeer.assign(text, text + std::strlen(text));
                    shownPeer += L" \u00B7 ";
                    shownPeer += phone_devices::name(phone_devices::classify(request->agent));
                }
                if (!phone_security::mayAuthorize(true, pinValid, confirm(PhoneShare::Approval::Strict, stop)))
                    return reply(stream, "403 Forbidden", "Am PC nicht zugelassen.", stop);
                return authorize(stream, peer, stop);
            }
            const bool optedIn = request->remember == "1";
            if (prefs.remember && optedIn) {
                const bool approved = confirm(PhoneShare::Approval::Remember, stop);
                if (phone_devices::canRemember(prefs.remember, optedIn, approved)) {
                    const auto next = phone_devices::randomToken();
                    const auto hash = phone_devices::tokenHash(next);
                    if (hash && !stop.stop_requested() && Clock::now() < expires &&
                        phone_devices::remember(*hash, phone_devices::classify(request->agent)))
                        return authorize(stream, peer, stop, next);
                }
            }
            return authorize(stream, peer, stop);
        }

        bool authorized = false;
        if (paired && pairedAddress == peer) {
            const auto expected = "nd_session=" + browserToken;
            while (!cookie.empty()) {
                const auto separator = cookie.find(';');
                auto item = cookie.substr(0, separator);
                while (!item.empty() && item.front() == ' ') item.remove_prefix(1);
                authorized |= transfer_request::secretMatches(item, expected);
                if (separator == std::string_view::npos) break;
                cookie.remove_prefix(separator + 1);
            }
        }
        if (authorized && connectedDevice && !phone_devices::known(*connectedDevice))
            return reply(stream, "403 Forbidden", "Ger\xC3\xA4t nicht mehr zugelassen. Am PC eine neue Freigabe starten.", stop);
        if (post) {
            if (!authorized) return reply(stream, "403 Forbidden", "Zuerst den Browser koppeln.", stop);
            if (url == path + "/upload")
                upload(stream, *request, stop);
            else reply(stream, "404 Not Found", "Ziel nicht gefunden.", stop);
            return;
        }
        if (url == path || url == path + "/") {
            const auto nonce = token();
            if (nonce.empty()) return reply(stream, "503 Service Unavailable", "Freigabe nicht verfuegbar.", stop);
            std::string body = "<!doctype html><html lang=de><meta charset=utf-8>"
                "<meta name=viewport content=\"width=device-width, initial-scale=1\">"
                "<title>NotchDock</title><style>body{background:#111;color:#fff;"
                "font:16px system-ui;margin:24px}a{display:block;background:#222;color:#fff;"
                "padding:14px;margin:8px 0;border-radius:10px;overflow-wrap:anywhere}</style>"
                "<h1>Handy-Transfer</h1><p>Nur im vertrauenswuerdigen lokalen Netz verwenden. "
                "Die Browserwarnung ist erwartbar: NotchDock nutzt ein eigenes, nur f&uuml;r diese Sitzung erzeugtes Zertifikat.</p>";
            if (!authorized) {
                const bool remembering = !strictMode && phone_devices::preferences().remember;
                const auto digits = std::to_string(phone_security::limits(strictMode).digits);
                body += "<h2>Browser koppeln</h2><p>Gib den Code aus NotchDock ein.</p>"
                    "<form><input aria-label=Kopplungscode inputmode=numeric autocomplete=off "
                    "pattern='[0-9]{" + digits + "}' maxlength=" + digits + " required> <button>Koppeln</button>";
                if (remembering)
                    body += "<p><label><input type=checkbox id=remember> Dieses Ger&auml;t merken</label></p>";
                body += "</form>"
                    "<p role=status aria-live=polite></p>"
                    "<script nonce=\"" + nonce + "\">"
                    "const form=document.querySelector('form'),button=form.querySelector('button'),"
                    "status=document.querySelector('[role=status]'),opt=document.querySelector('#remember'),"
                    "key='notchdock-device-v1';"
                    "async function pair(route,headers){button.disabled=true;try{"
                    "const res=await fetch('" + path + "/'+route,{method:'POST',headers,cache:'no-store',redirect:'error'});"
                    "if(res.ok){if(res.status===200){const value=await res.text();"
                    "if(/^[0-9a-f]{64}$/.test(value)){try{localStorage.setItem(key,value);}catch{}}}"
                    "location.reload();return;}"
                    "if(route==='device'&&res.status===401){try{localStorage.removeItem(key);}catch{}}"
                    "status.textContent=await res.text();"
                    "}catch{status.textContent='PC nicht erreichbar.';}finally{button.disabled=false;}}"
                    "form.onsubmit=e=>{e.preventDefault();if(button.disabled)return;"
                    "const headers={'X-NotchDock-Code':form.querySelector('input').value};"
                    "if(opt?.checked)headers['X-NotchDock-Remember']='1';"
                    "status.textContent=opt?.checked?'Bitte am PC best\\u00e4tigen.':'';pair('pair',headers);};"
                    "if(opt){let value;try{value=localStorage.getItem(key);}catch{}"
                    "if(value&&/^[0-9a-f]{64}$/.test(value)){status.textContent='Bekanntes Ger\\u00e4t wird gepr\\u00fcft.';"
                    "pair('device',{'X-NotchDock-Device':value});}}</script>";
            } else {
                body += "<h2>An PC senden</h2>";
                if (receiveFolder.empty()) body += "<p>Der Empfangsordner am PC ist nicht verfuegbar.</p>";
                else body += "<p>Ziel am PC: " + escapeHtml(utf8(receiveFolder)) +
                    ". Der Ordner kann synchronisiert werden. Dateien ohne Windows-Herkunftsmarkierung werden verworfen.</p>";
                body += std::string("<form><input type=file ") + (strictMode ? "" : "multiple ") +
                    "required> <button>Senden</button></form>"
                    "<p role=status aria-live=polite></p><h2>Vom PC herunterladen</h2>";
                if (files.empty()) body += "<p>Keine Dateien vom PC freigegeben.</p>";
                for (size_t i = 0; i < files.size(); ++i) {
                    body += "<a download href=\"" + path + "/" + std::to_string(i) + "\">" +
                        escapeHtml(files[i].name) + "</a>";
                }
                body += "<script nonce=\"" + nonce + "\">"
                    "const form=document.querySelector('form'),input=form.querySelector('input'),"
                    "button=form.querySelector('button'),status=document.querySelector('[role=status]');"
                    "form.onsubmit=async e=>{e.preventDefault();button.disabled=input.disabled=true;"
                    "let ok=0;const errors=[];for(const file of input.files){try{"
                    "status.textContent='Sende '+file.name;"
                    "const res=await fetch('" + path + "/upload',{method:'POST',body:file,"
                    "headers:{'X-NotchDock-Filename':encodeURIComponent(file.name)}});"
                    "if(res.ok)ok++;else errors.push(file.name+': '+await res.text());"
                    "}catch{errors.push(file.name+': Verbindung abgebrochen.');}}"
                    "status.textContent=ok+' gesendet. '+errors.join(' ');"
                    "input.value='';button.disabled=input.disabled=false;};</script>";
            }
            stream.write( headers("200 OK", "text/html; charset=utf-8", body.size()) +
                "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; "
                "frame-ancestors 'none'; form-action 'none'; connect-src 'self'; script-src 'nonce-" + nonce +
                "'\r\n\r\n" + body);
            return;
        }
        if (!authorized) return reply(stream, "403 Forbidden", "Zuerst den Browser koppeln.", stop);
        if (url.starts_with(path) && url.size() > path.size() && url[path.size()] == '/') {
            const auto number = url.substr(path.size() + 1);
            size_t index{};
            const auto result = std::from_chars(number.data(), number.data() + number.size(), index);
            if (result.ec == std::errc{} && result.ptr == number.data() + number.size() && index < files.size()) {
                download(stream, files[index], stop);
                return;
            }
        }
        stream.write( headers("404 Not Found", "text/plain", 0) + "\r\n");
    }

    void serve(std::stop_token stop) {
        const HANDLE events[]{closing, ready};
        while (!stop.stop_requested() && Clock::now() < expires) {
            const auto wait = std::chrono::ceil<std::chrono::milliseconds>(expires - Clock::now()).count();
            if (wait <= 0 || WaitForMultipleObjects(ARRAYSIZE(events), events, FALSE,
                    static_cast<DWORD>(wait)) != WAIT_OBJECT_0 + 1) return;
            WSANETWORKEVENTS eventsReady{};
            if (WSAEnumNetworkEvents(listener, ready, &eventsReady) == SOCKET_ERROR) return;
            while (!stop.stop_requested() && !addressLost && Clock::now() < expires) {
                sockaddr_in peer{};
                int length = sizeof(peer);
                const SOCKET client = accept(listener, reinterpret_cast<sockaddr*>(&peer), &length);
                if (client == INVALID_SOCKET) break;
                {
                    const std::lock_guard lock(connectionLock);
                    connection = client;
                }
                const auto local = ntohl(address.endpoint.sin_addr.s_addr);
                if (!addressLost && !networkLost &&
                    phone_security::peerAllowed(strictMode, paired, pairedAddress, peer.sin_addr.s_addr) &&
                    transfer_address::peerAllowed(local, ntohl(peer.sin_addr.s_addr), address.prefix)) {
                    if (!stop.stop_requested() && WSAEventSelect(client, nullptr, 0) == 0) {
                        try {
                            const auto now = Clock::now();
                            std::erase_if(handshakes, [now](const auto& entry) { return entry.retry <= now; });
                            auto entry = std::ranges::find(handshakes, peer.sin_addr.s_addr, &HandshakeBudget::peer);
                            if (entry == handshakes.end() && handshakes.size() < 128) {
                                handshakes.push_back({peer.sin_addr.s_addr, now + std::chrono::seconds(30), 0});
                                entry = std::prev(handshakes.end());
                            }
                            if (entry != handshakes.end() && entry->failures < 5) {
                                transfer_tls::Stream stream(client, stop, expires);
                                if (stream.accept(tls->credentials(), std::chrono::seconds(5), authority)) {
                                    request(stream, peer.sin_addr.s_addr, stop);
                                    stream.close();
                                } else ++entry->failures;
                            }
                        }
                        catch (...) { diagnostics::log(diagnostics::Event::TransferRequest, diagnostics::Domain::Internal, 1); }
                    }
                }
                {
                    const std::lock_guard lock(connectionLock);
                    connection = INVALID_SOCKET;
                    closesocket(client);
                }
                if (strictMode && transferred) return;
            }
        }
    }
};

PhoneShare::PhoneShare() = default;
PhoneShare::~PhoneShare() = default;
void PhoneShare::cleanStaleKeys() { transfer_tls::cleanStaleKeys(); }

bool PhoneShare::copyLink(HWND owner) const {
    if (!state || state->finished || state->addressLost || !OpenClipboard(owner)) return false;
    const auto put = [](UINT format, const void* value, size_t size) {
        if (!format) return false;
        const HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, size);
        void* bytes = data ? GlobalLock(data) : nullptr;
        if (bytes) {
            std::memcpy(bytes, value, size);
            GlobalUnlock(data);
            if (SetClipboardData(format, data)) return true;
        }
        if (data) GlobalFree(data);
        return false;
    };
    const DWORD exclude = 1, no = 0;
    const bool copied = EmptyClipboard() &&
        put(RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing"), &exclude, sizeof(exclude)) &&
        put(RegisterClipboardFormatW(L"CanIncludeInClipboardHistory"), &no, sizeof(no)) &&
        put(RegisterClipboardFormatW(L"CanUploadToCloudClipboard"), &no, sizeof(no)) &&
        put(CF_UNICODETEXT, state->shownUrl.c_str(), (state->shownUrl.size() + 1) * sizeof(wchar_t));
    CloseClipboard();
    return copied;
}
void PhoneShare::stop() {
    askPublic = false;
    blockedPublic = false;
    if (!state) return;
    state->requestStop();
    stopping.push_back(std::move(state));
}

void PhoneShare::addReceived(FileShelf& shelf) {
    const auto drain = [&](State& session) {
        std::vector<std::wstring> paths;
        {
            const std::scoped_lock lock(session.receivedLock);
            paths.swap(session.received);
        }
        for (auto& path : paths) shelf.addPath(std::move(path));
    };
    if (state) {
        drain(*state);
        if (state->addressLost || state->networkLost) {
            stop();
            failure = L"Das Netzwerk hat sich ge\u00E4ndert. Bitte eine neue Freigabe starten.";
        } else if (state->finished) {
            const bool completed = state->strictMode && state->transferred;
            stop();
            failure = completed ? L"Datei \u00FCbertragen. Die einmalige Freigabe ist beendet." :
                                  L"Die Freigabe ist beendet oder abgelaufen.";
        }
    }
    std::erase_if(stopping, [&](const auto& session) {
        const bool done = session->finished.load();
        drain(*session);
        return done;
    });
}
std::wstring PhoneShare::status() const {
    if (!state) return {};
    if (state->markingFailed) return L"Datei ohne Herkunftsschutz verworfen.";
    if (state->paired && knownConnected())
        return std::wstring(L"Bekanntes Ger\u00E4t verbunden: ") +
            phone_devices::name(static_cast<phone_devices::Kind>(state->connectedKind.load()));
    if (state->paired) return L"Handy gekoppelt";
    if (state->pairingLocked) return L"Kopplung gesperrt. Neu starten.";
    return L"Kopplungscode " + state->shownPin;
}

PhoneShare::Approval PhoneShare::approval() const {
    if (!state) return Approval::None;
    const auto value = state->prompt.load();
    return value >= 1 && value <= 3 ? static_cast<Approval>(value) : Approval::None;
}

void PhoneShare::decide(bool allow) {
    int current = static_cast<int>(approval());
    if (current && state->prompt.compare_exchange_strong(current, allow ? acceptedDecision : declinedDecision))
        SetEvent(state->decision);
}

bool PhoneShare::knownConnected() const {
    return state && state->paired && state->connectedKind >= 0;
}

std::wstring_view PhoneShare::url() const { return state ? std::wstring_view(state->shownUrl) : std::wstring_view{}; }
std::wstring_view PhoneShare::fingerprint() const {
    return state ? std::wstring_view(state->shownFingerprint) : std::wstring_view{};
}

bool PhoneShare::strict() const { return state && state->strictMode; }

std::wstring PhoneShare::peerLabel() const {
    if (!state) return {};
    const std::lock_guard lock(state->peerLock);
    return state->shownPeer;
}

bool PhoneShare::start(const FileShelf& shelf, HWND owner, const std::wstring& receiveFolder, bool publicPermission) {
    const bool previouslyAsked = askPublic;
    stop();
    failure.clear();
    if (std::ranges::any_of(stopping, [](const auto& session) { return !session->finished.load(); })) {
        failure = L"Vorherige Freigaben werden noch beendet.";
        return false;
    }
    auto pending = std::make_unique<State>();
    pending->owner = owner;
    WSADATA winsock{};
    pending->winsock = WSAStartup(MAKEWORD(2, 2), &winsock) == 0;
    pending->address = localAddress();
    if (!pending->winsock || pending->address.priority < 0) {
        failure = L"Kein lokales WLAN oder Ethernet gefunden.";
        return false;
    }
    const auto policy = phone_security::load();
    pending->network = phone_security::category(pending->address.interfaceId.Value);
    const bool allowedOnce = publicPermission && previouslyAsked &&
        askedAdapter == pending->address.interfaceId.Value &&
        askedAddress == pending->address.endpoint.sin_addr.s_addr;
    const auto action = phone_security::decide(pending->network, policy, allowedOnce);
    if (action == phone_security::Action::Ask || action == phone_security::Action::Block) {
        askedAdapter = pending->address.interfaceId.Value;
        askedAddress = pending->address.endpoint.sin_addr.s_addr;
        askPublic = action == phone_security::Action::Ask;
        blockedPublic = true;
        failure = L"\u00D6ffentliches oder unbekanntes Netz. Handy-Transfer ist gesperrt.";
        return false;
    }
    pending->strictMode = action == phone_security::Action::Strict;
    pending->allowAllTypes = policy.allTypes && !pending->strictMode;
    failure = L"Lokale Freigabe konnte nicht gestartet werden.";
    auto& endpoint = pending->address.endpoint;
    pending->tls = std::make_unique<transfer_tls::Certificate>();
    if (!pending->tls->create(endpoint.sin_addr)) {
        diagnostics::log(diagnostics::Event::TransferWorker, diagnostics::Domain::HResult,
                         static_cast<uint32_t>(pending->tls->credentialError()));
        failure = L"HTTPS-Zertifikat konnte nicht bereitgestellt werden.";
        return false;
    }
    pending->shownFingerprint = pending->tls->fingerprint();
    pending->listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    pending->ready = WSACreateEvent();
    pending->closing = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    pending->decision = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (pending->listener == INVALID_SOCKET || !pending->ready || !pending->closing || !pending->decision) return false;
    const BOOL exclusive = TRUE;
    if (setsockopt(pending->listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                   reinterpret_cast<const char*>(&exclusive), sizeof(exclusive)) != 0 ||
        !bindSession(pending->listener, endpoint) ||
        WSAEventSelect(pending->listener, pending->ready, FD_ACCEPT) != 0 ||
        listen(pending->listener, SOMAXCONN) != 0) return false;
    char host[INET_ADDRSTRLEN]{};
    if (!InetNtopA(AF_INET, &endpoint.sin_addr, host, ARRAYSIZE(host))) return false;
    const auto secret = qrToken();
    pending->browserToken = token();
    const auto limits = phone_security::limits(pending->strictMode);
    pending->pin = pairingCode(limits.digits);
    if (secret.empty() || pending->browserToken.empty() || pending->pin.empty()) return false;
    pending->shownPin.assign(pending->pin.begin(), pending->pin.end());
    pending->authority = std::string(host) + ":" + std::to_string(ntohs(endpoint.sin_port));
    pending->origin = "https://" + pending->authority;
    if (!pending->watchAddress()) {
        failure = L"Die Netzwerkadresse ist nicht mehr verf\u00FCgbar. Bitte erneut versuchen.";
        return false;
    }
    pending->expires = Clock::now() + std::chrono::minutes(limits.minutes);
    pending->path = "/" + secret;
    const auto link = transfer_address::httpsLink(pending->authority, secret);
    pending->shownUrl.assign(link.begin(), link.end());
    qr = encode(link);
    try {
        pending->worker = std::jthread([server = pending.get(), snapshot = shelf.entries(), receiveFolder](std::stop_token stop) {
            try {
                if (!stop.stop_requested()) {
                    server->receiveFolder = receiveDirectory(receiveFolder);
                    server->addFiles(snapshot, stop);
                    std::jthread monitor([server](std::stop_token watch) { server->monitorNetwork(watch); });
                    server->serve(stop);
                    SetEvent(server->closing);
                }
            } catch (...) { diagnostics::log(diagnostics::Event::TransferWorker, diagnostics::Domain::Internal, 1); }
            closesocket(std::exchange(server->listener, INVALID_SOCKET));
            server->tls.reset();
            server->finished = true;
            PostMessageW(server->owner, PhoneShare::receivedMessage, 0, 0);
        });
    } catch (...) {
        return false;
    }
    state = std::move(pending);
    failure.clear();
    return true;
}

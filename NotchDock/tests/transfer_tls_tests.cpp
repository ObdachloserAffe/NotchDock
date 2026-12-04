#include "transfer_tls.h"
#include "transfer_request.h"

#include <doctest/doctest.h>
#include <winhttp.h>
#include <array>
#include <cstring>
#include <functional>
#include <iostream>
#include <random>
#include <thread>

namespace {
using transfer_tls::Clock;
using namespace std::chrono_literals;

struct Loopback {
    WSADATA data{};
    bool started = WSAStartup(MAKEWORD(2, 2), &data) == 0;
    SOCKET listener = started ? socket(AF_INET, SOCK_STREAM, IPPROTO_TCP) : INVALID_SOCKET;
    sockaddr_in endpoint{};
    Loopback() {
        endpoint.sin_family = AF_INET;
        endpoint.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int size = sizeof(endpoint);
        if (listener != INVALID_SOCKET &&
            (bind(listener, reinterpret_cast<sockaddr*>(&endpoint), size) ||
             listen(listener, 1) || getsockname(listener, reinterpret_cast<sockaddr*>(&endpoint), &size))) {
            closesocket(listener);
            listener = INVALID_SOCKET;
        }
    }
    ~Loopback() {
        if (listener != INVALID_SOCKET) closesocket(listener);
        if (started) WSACleanup();
    }
    SOCKET acceptClient() const {
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(listener, &readable);
        timeval timeout{5, 0};
        return select(0, &readable, nullptr, nullptr, &timeout) == 1 ? accept(listener, nullptr, nullptr) : INVALID_SOCKET;
    }
    SOCKET connectClient() const {
        const auto client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (client == INVALID_SOCKET) return client;
        if (connect(client, reinterpret_cast<const sockaddr*>(&endpoint), sizeof(endpoint))) {
            closesocket(client);
            return INVALID_SOCKET;
        }
        DWORD wait = 5000;
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char*>(&wait), sizeof(wait));
        return client;
    }
};

struct HttpHandle {
    HINTERNET value;
    ~HttpHandle() { if (value) WinHttpCloseHandle(value); }
};

bool httpClient(const Loopback& loopback, const transfer_tls::Certificate* cert, DWORD protocols,
                const std::function<bool(HINTERNET)>& read) {
    HttpHandle session{WinHttpOpen(L"NotchDock TLS tests", WINHTTP_ACCESS_TYPE_NO_PROXY,
                                   WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.value || !WinHttpSetTimeouts(session.value, 5000, 5000, 5000, 5000)) return false;
    if (cert && !WinHttpSetOption(session.value, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols)))
        return false;
    HttpHandle connection{WinHttpConnect(session.value, L"127.0.0.1", ntohs(loopback.endpoint.sin_port), 0)};
    if (!connection.value) return false;
    HttpHandle request{WinHttpOpenRequest(connection.value, L"GET", L"/test", nullptr, WINHTTP_NO_REFERER,
                                           WINHTTP_DEFAULT_ACCEPT_TYPES, cert ? WINHTTP_FLAG_SECURE : 0)};
    if (!request.value) return false;
    DWORD policy = SECURITY_FLAG_IGNORE_UNKNOWN_CA;
    if (cert && !WinHttpSetOption(request.value, WINHTTP_OPTION_SECURITY_FLAGS, &policy, sizeof(policy))) return false;
    if (!WinHttpSendRequest(request.value, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.value, nullptr)) { std::cerr << "WinHTTP " << GetLastError() << "\n"; return false; }
    if (cert) {
        PCCERT_CONTEXT remote{};
        DWORD size = sizeof(remote);
        if (!WinHttpQueryOption(request.value, WINHTTP_OPTION_SERVER_CERT_CONTEXT, &remote, &size)) return false;
        // Only the test ignores trust. It verifies the complete expected DER directly.
        const auto expected = cert->context();
        const bool same = remote->cbCertEncoded == expected->cbCertEncoded &&
            std::memcmp(remote->pbCertEncoded, expected->pbCertEncoded, expected->cbCertEncoded) == 0;
        CertFreeCertificateContext(remote);
        if (!same) return false;
    }
    return read(request.value);
}

uint64_t threadCpu() {
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetThreadTimes(GetCurrentThread(), &created, &exited, &kernel, &user)) return 0;
    const auto ticks = [](FILETIME t) { return (uint64_t{t.dwHighDateTime} << 32) | t.dwLowDateTime; };
    return ticks(kernel) + ticks(user);
}

std::string response(size_t size) {
    return "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " + std::to_string(size) + "\r\n\r\n";
}

struct TransferResult { bool ok{}; DWORD protocol{}; wchar_t suite[64]{}; uint64_t cpu{}; };

TransferResult transfer(bool secure, DWORD protocols, size_t byteCount, size_t readBlock) {
    Loopback loopback;
    transfer_tls::Certificate cert;
    if (loopback.listener == INVALID_SOCKET || (secure && !cert.create(loopback.endpoint.sin_addr))) return {};
    TransferResult result{};
    std::jthread worker([&](std::stop_token stop) {
        const auto socket = loopback.acceptClient();
        if (socket == INVALID_SOCKET) return;
        const auto serve = [&] {
            transfer_tls::Stream stream(socket, stop, Clock::now() + 30s, readBlock);
            if (secure && !stream.accept(cert.credentials())) return false;
            if (secure) {
                result.protocol = stream.cipher().dwProtocol;
                wcsncpy_s(result.suite, stream.cipher().szCipherSuite, _TRUNCATE);
            }
            std::array<char, 8192> request{};
            size_t used{};
            while (used < request.size()) {
                const auto tail = std::span{request}.subspan(used);
                const int got = secure ? stream.read(tail, Clock::now() + 5s) :
                    recv(socket, tail.data(), static_cast<int>(tail.size()), 0);
                if (got <= 0) return false;
                used += got;
                const std::string_view header(request.data(), used);
                if (header.find("\r\n\r\n") != header.npos) {
                    if (!transfer_request::parse(header)) return false;
                    break;
                }
            }
            const auto write = [&](std::string_view data) {
                if (secure) return stream.write(data);
                while (!data.empty()) {
                    const int count = send(socket, data.data(), static_cast<int>(data.size()), 0);
                    if (count <= 0) return false;
                    data.remove_prefix(count);
                }
                return true;
            };
            const auto cpu = threadCpu();
            if (!write(response(byteCount))) return false;
            std::array<char, 64 * 1024> block{};
            block.fill('N');
            for (size_t left = byteCount; left;) {
                const size_t count = (std::min)(left, block.size());
                if (!write({block.data(), count})) return false;
                left -= count;
            }
            result.cpu = threadCpu() - cpu;
            if (secure) stream.close();
            return true;
        };
        result.ok = serve();
        closesocket(socket);
    });
    const bool received = httpClient(loopback, secure ? &cert : nullptr, protocols, [&](HINTERNET request) {
        std::array<char, 48 * 1024> block{};
        size_t total{};
        DWORD got{};
        do {
            if (!WinHttpReadData(request, block.data(), static_cast<DWORD>(block.size()), &got)) return false;
            for (DWORD i = 0; i < got; ++i) if (block[i] != 'N') return false;
            total += got;
        } while (got);
        return total == byteCount;
    });
    worker.join();
    result.ok &= received;
    return result;
}
}

TEST_CASE("Transfer certificate has an IPv4 SAN, one-day lifetime and a non-exportable P-256 key") {
    Loopback loopback;
    transfer_tls::Certificate cert;
    const bool acquired = cert.create(loopback.endpoint.sin_addr);
    const auto context = cert.context();
    REQUIRE(context);
    CAPTURE(static_cast<uint32_t>(cert.credentialError()));
    REQUIRE(acquired);
    const auto* info = context->pCertInfo;
    auto* extension = CertFindExtension(szOID_SUBJECT_ALT_NAME2, info->cExtension, info->rgExtension);
    REQUIRE(extension);
    CERT_ALT_NAME_INFO* san{};
    DWORD bytes{};
    REQUIRE(CryptDecodeObjectEx(X509_ASN_ENCODING, X509_ALTERNATE_NAME, extension->Value.pbData,
        extension->Value.cbData, CRYPT_DECODE_ALLOC_FLAG, nullptr, &san, &bytes));
    REQUIRE(san->cAltEntry == 1);
    CHECK(san->rgAltEntry[0].dwAltNameChoice == CERT_ALT_NAME_IP_ADDRESS);
    REQUIRE(san->rgAltEntry[0].IPAddress.cbData == 4);
    CHECK(std::memcmp(san->rgAltEntry[0].IPAddress.pbData, &loopback.endpoint.sin_addr, 4) == 0);
    LocalFree(san);
    const auto ticks = [](FILETIME t) { return (uint64_t{t.dwHighDateTime} << 32) | t.dwLowDateTime; };
    CHECK(ticks(info->NotAfter) - ticks(info->NotBefore) == 864000000000ULL);
    CHECK(CertVerifyTimeValidity(nullptr, context->pCertInfo) == 0);
    auto publicKey = info->SubjectPublicKeyInfo;
    CHECK(CertGetPublicKeyLength(X509_ASN_ENCODING, &publicKey) == 256);
    CHECK(CertFindExtension(szOID_KEY_USAGE, info->cExtension, info->rgExtension) != nullptr);
    CHECK(CertFindExtension(szOID_ENHANCED_KEY_USAGE, info->cExtension, info->rgExtension) != nullptr);
    HCRYPTPROV_OR_NCRYPT_KEY_HANDLE key{};
    DWORD spec{}, privateBytes{};
    BOOL callerFree{};
    REQUIRE(CryptAcquireCertificatePrivateKey(context, CRYPT_ACQUIRE_ONLY_NCRYPT_KEY_FLAG,
                                              nullptr, &key, &spec, &callerFree));
    CHECK(NCryptExportKey(key, 0, BCRYPT_ECCPRIVATE_BLOB, nullptr, nullptr, 0,
                         &privateBytes, 0) != ERROR_SUCCESS);
    if (callerFree) NCryptFreeObject(key);
    CHECK(cert.fingerprint().size() == 14);
    constexpr unsigned char sample[]{0xab, 0x12, 0xcd, 0x34, 0xef, 0x56};
    CHECK(transfer_tls::shortFingerprint(sample) == L"AB12 CD34 EF56");
}

TEST_CASE("Schannel decrypts partial records and streams 100 MiB without a full buffer") {
    const auto fragmented = transfer(true, WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2, 20000, 7);
    CHECK(fragmented.ok);
    CHECK(fragmented.protocol == 0x0303);
    constexpr size_t payload = 100 * 1024 * 1024;
    const auto raw = transfer(false, 0, payload, 16384);
    const auto tls = transfer(true, WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3, payload, 16384);
    CHECK(raw.ok);
    std::cout << "100 MiB raw loopback server CPU in ms: " << raw.cpu / 10000.0 << "\n";
    CHECK(tls.ok);
    if (tls.ok) {
        std::wcout << L"100 MiB loopback server CPU in ms (raw / TLS): "
                   << raw.cpu / 10000.0 << L" / " << tls.cpu / 10000.0 << L"; protocols "
                   << fragmented.suite << L" / " << tls.suite << L" (" << tls.protocol << L")\n";
    }
}

TEST_CASE("Schannel rejects plaintext, a broken ClientHello, a disconnected peer and a slow handshake") {
    for (const std::string_view input : {std::string_view("GET /never-echo HTTP/1.1\r\n\r\n"),
                                        std::string_view("\x16\x03\x03\x00\x01\xff", 6),
                                        std::string_view{}, std::string_view("\x16", 1)}) {
        Loopback loopback;
        transfer_tls::Certificate cert;
        REQUIRE(cert.create(loopback.endpoint.sin_addr));
        bool accepted{};
        std::chrono::milliseconds elapsed{};
        std::jthread worker([&](std::stop_token stop) {
            const auto socket = loopback.acceptClient();
            if (socket == INVALID_SOCKET) return;
            const auto start = Clock::now();
            transfer_tls::Stream stream(socket, stop, start + 5s);
            accepted = stream.accept(cert.credentials(), 180ms, "127.0.0.1:12345");
            elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
            closesocket(socket);
        });
        const SOCKET client = loopback.connectClient();
        REQUIRE(client != INVALID_SOCKET);
        if (!input.empty()) CHECK(send(client, input.data(), static_cast<int>(input.size()), 0) == input.size());
        if (input.empty()) shutdown(client, SD_BOTH);
        if (input.starts_with("GET")) {
            std::string reply;
            std::array<char, 512> bytes{};
            int count{};
            while ((count = recv(client, bytes.data(), static_cast<int>(bytes.size()), 0)) > 0)
                reply.append(bytes.data(), count);
            CHECK(reply.find("Bitte https://127.0.0.1:12345/ verwenden") != reply.npos);
            CHECK(reply.find("never-echo") == reply.npos);
        }
        worker.join();
        closesocket(client);
        CHECK_FALSE(accepted);
        CHECK(elapsed < 1500ms);
        if (input.size() == 1) CHECK(elapsed >= 130ms);
    }
}

TEST_CASE("Schannel handles deterministic malformed ClientHello mutations") {
    IN_ADDR address{};
    address.s_addr = htonl(INADDR_LOOPBACK);
    transfer_tls::Certificate cert;
    REQUIRE(cert.create(address));
    std::mt19937 random(0xc119);
    for (unsigned i = 0; i < 64; ++i) {
        Loopback loopback;
        REQUIRE(loopback.listener != INVALID_SOCKET);
        const SOCKET client = loopback.connectClient();
        REQUIRE(client != INVALID_SOCKET);
        const SOCKET server = loopback.acceptClient();
        REQUIRE(server != INVALID_SOCKET);
        std::array<char, 112> hello{};
        hello[0] = 0x16;
        hello[1] = hello[2] = 3;
        hello[4] = 107;
        hello[5] = 1;
        hello[8] = 103;
        hello[9] = hello[10] = 3;
        const auto offset = 5 + random() % (hello.size() - 5);
        hello[offset] = static_cast<char>(random() & 255);
        const auto bytes = static_cast<int>(6 + random() % (hello.size() - 5));
        CHECK(send(client, hello.data(), bytes, 0) == bytes);
        shutdown(client, SD_SEND);
        {
            transfer_tls::Stream stream(server, {}, Clock::now() + 1s);
            CHECK_FALSE(stream.accept(cert.credentials(), 180ms));
        }
        closesocket(server);
        closesocket(client);
    }
}

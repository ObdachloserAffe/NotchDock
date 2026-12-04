#pragma once

#include <winsock2.h>
#define SECURITY_WIN32
#include <security.h>
#include <winternl.h>
#define SCHANNEL_USE_BLACKLISTS
#include <schannel.h>
#include <wincrypt.h>
#include <ncrypt.h>
#include <chrono>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace transfer_tls {
using Clock = std::chrono::steady_clock;
std::wstring shortFingerprint(std::span<const unsigned char> hash);
void cleanStaleKeys();

class Certificate {
public:
    Certificate() = default;
    ~Certificate();
    Certificate(const Certificate&) = delete;
    Certificate& operator=(const Certificate&) = delete;
    bool create(IN_ADDR address);
    PCCERT_CONTEXT context() const { return cert; }
    CredHandle* credentials() { return &credential; }
    const std::wstring& fingerprint() const { return label; }
    SECURITY_STATUS credentialError() const { return error; }

private:
    NCRYPT_PROV_HANDLE provider{};
    NCRYPT_KEY_HANDLE key{};
    PCCERT_CONTEXT cert{};
    CredHandle credential{};
    bool acquired{};
    SECURITY_STATUS error{};
    std::wstring label;
};

class Stream {
public:
    Stream(SOCKET socket, std::stop_token stop, Clock::time_point expires, size_t readBlock = 16 * 1024)
        : socket(socket), stop(stop), expires(expires), readBlock(readBlock) { SecInvalidateHandle(&context); }
    ~Stream();
    Stream(const Stream&) = delete;
    Stream& operator=(const Stream&) = delete;
    bool accept(CredHandle* credentials, std::chrono::milliseconds timeout = std::chrono::seconds(5),
                std::string_view authority = {});
    int read(std::span<char> buffer, Clock::time_point deadline);
    bool write(std::string_view bytes);
    void close();
    const SecPkgContext_CipherInfo& cipher() const { return negotiated; }

private:
    bool wait(bool writing, Clock::time_point limit) const;
    bool receive(Clock::time_point limit);
    bool sendRaw(std::string_view bytes, Clock::time_point limit);
    void retain(size_t extra);
    SOCKET socket;
    std::stop_token stop;
    Clock::time_point expires;
    size_t readBlock;
    CtxtHandle context{};
    CredHandle* credential{};
    SecPkgContext_StreamSizes sizes{};
    SecPkgContext_CipherInfo negotiated{};
    std::vector<char> encrypted, plaintext, output;
    size_t readPosition{};
    bool established{};
    bool failed{};
};
}

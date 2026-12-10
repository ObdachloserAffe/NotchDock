#include "transfer_tls.h"
#include "diagnostics.h"
#include "transfer_address.h"

#include <algorithm>
#include <array>
#include <cstring>


namespace transfer_tls {
namespace {
constexpr DWORD encoding = X509_ASN_ENCODING;
constexpr DWORD serverFlags = ASC_REQ_SEQUENCE_DETECT | ASC_REQ_REPLAY_DETECT |
    ASC_REQ_CONFIDENTIALITY | ASC_REQ_ALLOCATE_MEMORY | ASC_REQ_STREAM;
constexpr auto ioLimit = std::chrono::seconds(5);
constexpr size_t maxInput = 128 * 1024;
constexpr std::wstring_view keyPrefix = L"NotchDock-Transfer-";

std::wstring containerName() {
    std::array<unsigned char, 8> bytes{};
    if (BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return {};
    constexpr wchar_t hex[] = L"0123456789abcdef";
    std::wstring result(keyPrefix);
    for (auto byte : bytes) {
        result += hex[byte >> 4];
        result += hex[byte & 15];
    }
    return result;
}

void deleteKey(NCRYPT_KEY_HANDLE key) {
    const auto status = NCryptDeleteKey(key, NCRYPT_SILENT_FLAG);
    if (status != ERROR_SUCCESS) {
        diagnostics::log(diagnostics::Event::TransferKeyCleanup, diagnostics::Domain::HResult,
                         static_cast<uint32_t>(status));
        NCryptFreeObject(key);
    }
}

struct Encoded {
    BYTE* bytes{};
    DWORD size{};
    ~Encoded() { LocalFree(bytes); }
    bool encode(LPCSTR type, const void* value) {
        return CryptEncodeObjectEx(encoding, type, value, CRYPT_ENCODE_ALLOC_FLAG, nullptr, &bytes, &size);
    }
    CERT_EXTENSION extension(LPSTR oid, bool critical) const {
        return {oid, critical, {size, bytes}};
    }
};

PCCERT_CONTEXT makeCertificate(NCRYPT_KEY_HANDLE key, IN_ADDR address) {
    constexpr wchar_t subject[] = L"CN=NotchDock Transfer";
    std::array<BYTE, 128> name{};
    DWORD nameSize = static_cast<DWORD>(name.size());
    if (!CertStrToNameW(encoding, subject, CERT_X500_NAME_STR, nullptr, name.data(), &nameSize, nullptr))
        return nullptr;
    CERT_NAME_BLOB nameBlob{nameSize, name.data()};
    CERT_ALT_NAME_ENTRY ip{};
    ip.dwAltNameChoice = CERT_ALT_NAME_IP_ADDRESS;
    ip.IPAddress = {sizeof(address), reinterpret_cast<BYTE*>(&address)};
    CERT_ALT_NAME_INFO altName{1, &ip};
    BYTE usageBits = CERT_DIGITAL_SIGNATURE_KEY_USAGE;
    CRYPT_BIT_BLOB bitUsage{1, &usageBits, 7};
    char serverAuth[] = szOID_PKIX_KP_SERVER_AUTH;
    LPSTR purpose = serverAuth;
    CERT_ENHKEY_USAGE eku{1, &purpose};
    Encoded san, usage, purposes;
    if (!san.encode(X509_ALTERNATE_NAME, &altName) || !usage.encode(X509_KEY_USAGE, &bitUsage) ||
        !purposes.encode(X509_ENHANCED_KEY_USAGE, &eku)) return nullptr;
    char sanOid[] = szOID_SUBJECT_ALT_NAME2, usageOid[] = szOID_KEY_USAGE, ekuOid[] = szOID_ENHANCED_KEY_USAGE;
    CERT_EXTENSION extensions[]{san.extension(sanOid, false), usage.extension(usageOid, true),
        purposes.extension(ekuOid, false)};
    CERT_EXTENSIONS list{ARRAYSIZE(extensions), extensions};

    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER time{};
    time.LowPart = now.dwLowDateTime;
    time.HighPart = now.dwHighDateTime;
    constexpr uint64_t ticksPerMinute = 60ULL * 10000000;
    time.QuadPart -= 2 * ticksPerMinute;
    const FILETIME first{time.LowPart, time.HighPart};
    time.QuadPart += 24 * 60 * ticksPerMinute;
    const FILETIME last{time.LowPart, time.HighPart};
    SYSTEMTIME from{}, to{};
    if (!FileTimeToSystemTime(&first, &from) || !FileTimeToSystemTime(&last, &to)) return nullptr;
    char signatureOid[] = szOID_ECDSA_SHA256;
    CRYPT_ALGORITHM_IDENTIFIER signature{signatureOid, {}};
    return CertCreateSelfSignCertificate(key, &nameBlob, CERT_CREATE_SELFSIGN_NO_KEY_INFO,
                                         nullptr, &signature, &from, &to, &list);
}

UNICODE_STRING cngName(const wchar_t* name) {
    const auto bytes = static_cast<USHORT>(wcslen(name) * sizeof(wchar_t));
    return {bytes, bytes, const_cast<wchar_t*>(name)};
}

SECURITY_STATUS acquire(CredHandle& result, PCCERT_CONTEXT cert) {
    auto cbc = cngName(BCRYPT_CHAIN_MODE_CBC);
    CRYPTO_SETTINGS disabled[]{
        {TlsParametersCngAlgUsageKeyExchange, cngName(BCRYPT_RSA_ALGORITHM)},
        {TlsParametersCngAlgUsageCipher, cngName(BCRYPT_AES_ALGORITHM), 1, &cbc},
        {TlsParametersCngAlgUsageCipher, cngName(BCRYPT_RC4_ALGORITHM)},
        {TlsParametersCngAlgUsageCipher, cngName(BCRYPT_3DES_ALGORITHM)},
        {TlsParametersCngAlgUsageCipher, cngName(BCRYPT_DES_ALGORITHM)}
    };
    TLS_PARAMETERS tls{};
    tls.grbitDisabledProtocols = SP_PROT_SSL2 | SP_PROT_SSL3 | SP_PROT_TLS1_0 | SP_PROT_TLS1_1;
    tls.cDisabledCrypto = ARRAYSIZE(disabled);
    tls.pDisabledCrypto = disabled;
    SCH_CREDENTIALS config{};
    config.dwVersion = SCH_CREDENTIALS_VERSION;
    config.cCreds = 1;
    config.paCred = &cert;
    config.dwFlags = SCH_USE_STRONG_CRYPTO | SCH_CRED_CACHE_ONLY_URL_RETRIEVAL | SCH_CRED_DISABLE_RECONNECTS;
    config.cTlsParameters = 1;
    config.pTlsParameters = &tls;
    return AcquireCredentialsHandleW(nullptr, const_cast<LPWSTR>(UNISP_NAME_W), SECPKG_CRED_INBOUND,
        nullptr, &config, nullptr, nullptr, &result, nullptr);
}

bool allowed(const SecPkgContext_CipherInfo& cipher) {
    // Strict post-handshake gate before any application bytes. TLS 1.2 uses ECDHE/ECDSA only.
    switch (cipher.dwCipherSuite) {
    case 0xC02B: case 0xC02C: case 0xCCA9:
        return cipher.dwProtocol == 0x0303;
    case 0x1301: case 0x1302: case 0x1303:
        return cipher.dwProtocol == 0x0304;
    default:
        return false;
    }
}

struct Token {
    SecBuffer buffer{0, SECBUFFER_TOKEN, nullptr};
    SecBufferDesc desc{SECBUFFER_VERSION, 1, &buffer};
    ~Token() { if (buffer.pvBuffer) FreeContextBuffer(buffer.pvBuffer); }
    std::string_view bytes() const {
        return buffer.cbBuffer ? std::string_view{static_cast<const char*>(buffer.pvBuffer), buffer.cbBuffer} :
                                std::string_view{};
    }
};

bool plaintextHttp(std::string_view bytes) {
    constexpr std::string_view verbs[]{"GET ", "POST ", "HEAD ", "OPTIONS ", "PUT ", "DELETE ", "PATCH "};
    return std::ranges::any_of(verbs, [&](auto verb) { return bytes.starts_with(verb); });
}
}

std::wstring shortFingerprint(std::span<const unsigned char> hash) {
    if (hash.size() < 6) return {};
    constexpr wchar_t digits[] = L"0123456789ABCDEF";
    std::wstring text;
    for (size_t i = 0; i < 6; ++i) {
        if (i && i % 2 == 0) text += L' ';
        text += digits[hash[i] >> 4];
        text += digits[hash[i] & 15];
    }
    return text;
}

Certificate::~Certificate() {
    if (acquired) FreeCredentialsHandle(&credential);
    if (cert) CertFreeCertificateContext(cert);
    if (key) deleteKey(key);
    if (provider) NCryptFreeObject(provider);
}

bool Certificate::create(IN_ADDR address) {
    if (provider) return false;
    auto name = containerName();
    if (name.empty()) return false;
    if (NCryptOpenStorageProvider(&provider, MS_KEY_STORAGE_PROVIDER, 0) != ERROR_SUCCESS ||
        NCryptCreatePersistedKey(provider, &key, NCRYPT_ECDSA_P256_ALGORITHM, name.c_str(), 0, NCRYPT_SILENT_FLAG) != ERROR_SUCCESS)
        return false;
    DWORD policy = 0;
    if (NCryptSetProperty(key, NCRYPT_EXPORT_POLICY_PROPERTY, reinterpret_cast<BYTE*>(&policy),
                          sizeof(policy), NCRYPT_SILENT_FLAG) != ERROR_SUCCESS ||
        NCryptFinalizeKey(key, NCRYPT_SILENT_FLAG) != ERROR_SUCCESS) return false;
    const auto signedCert = makeCertificate(key, address);
    if (!signedCert) return false;
    cert = CertCreateCertificateContext(encoding, signedCert->pbCertEncoded, signedCert->cbCertEncoded);
    CertFreeCertificateContext(signedCert);
    wchar_t providerName[] = MS_KEY_STORAGE_PROVIDER;
    CRYPT_KEY_PROV_INFO association{name.data(), providerName, 0, 0, 0, nullptr, 0};
    if (!cert || !CertSetCertificateContextProperty(cert, CERT_KEY_PROV_INFO_PROP_ID, 0, &association))
        return false;
    std::array<unsigned char, 32> hash{};
    DWORD size = static_cast<DWORD>(hash.size());
    if (!CertGetCertificateContextProperty(cert, CERT_SHA256_HASH_PROP_ID, hash.data(), &size) ||
        size != hash.size()) return false;
    label = shortFingerprint(hash);
    error = acquire(credential, cert);
    acquired = error == SEC_E_OK;
    return acquired;
}

void cleanStaleKeys() {
    NCRYPT_PROV_HANDLE provider{};
    const auto opened = NCryptOpenStorageProvider(&provider, MS_KEY_STORAGE_PROVIDER, 0);
    if (opened != ERROR_SUCCESS) {
        diagnostics::log(diagnostics::Event::TransferKeyCleanup, diagnostics::Domain::HResult, static_cast<uint32_t>(opened));
        return;
    }
    PVOID cursor{};
    NCryptKeyName* entry{};
    std::vector<std::wstring> obsolete;
    SECURITY_STATUS status{};
    while ((status = NCryptEnumKeys(provider, nullptr, &entry, &cursor, NCRYPT_SILENT_FLAG)) == ERROR_SUCCESS) {
        if (entry->pszName && std::wstring_view(entry->pszName).starts_with(keyPrefix))
            obsolete.emplace_back(entry->pszName);
        NCryptFreeBuffer(entry);
    }
    if (status != NTE_NO_MORE_ITEMS)
        diagnostics::log(diagnostics::Event::TransferKeyCleanup, diagnostics::Domain::HResult, static_cast<uint32_t>(status));
    if (cursor) NCryptFreeBuffer(cursor);
    for (const auto& name : obsolete) {
        NCRYPT_KEY_HANDLE handle{};
        status = NCryptOpenKey(provider, &handle, name.c_str(), 0, NCRYPT_SILENT_FLAG);
        if (status == ERROR_SUCCESS) deleteKey(handle);
        else if (status != NTE_BAD_KEYSET)
            diagnostics::log(diagnostics::Event::TransferKeyCleanup, diagnostics::Domain::HResult, static_cast<uint32_t>(status));
    }
    NCryptFreeObject(provider);
}

Stream::~Stream() {
    if (SecIsValidHandle(&context)) DeleteSecurityContext(&context);
}

void HandshakeBudget::expire(Clock::time_point now) {
    for (auto& peer : peers) {
        const auto first = peer.failures.begin(), last = first + peer.count;
        const auto expired = std::upper_bound(first, last, now - failureWindow);
        if (expired != first) std::move(expired, last, first);
        peer.count = static_cast<size_t>(last - expired);
    }
    std::erase_if(peers, [](const auto& peer) { return !peer.count; });
}

bool HandshakeBudget::allows(uint32_t peer, Clock::time_point now) {
    expire(now);
    const auto entry = std::ranges::find(peers, peer, &Peer::address);
    return entry == peers.end() ? peers.size() < maxTrackedPeers : entry->count < failureLimit;
}

void HandshakeBudget::record(uint32_t peer, Clock::time_point now, HandshakeResult result) {
    if (result != HandshakeResult::NonTls && result != HandshakeResult::MalformedHello &&
        result != HandshakeResult::IdleTimeout) return;
    expire(now);
    auto entry = std::ranges::find(peers, peer, &Peer::address);
    if (entry == peers.end()) {
        if (peers.size() == maxTrackedPeers) return;
        peers.push_back({peer});
        entry = peers.end() - 1;
    }
    if (entry->count < failureLimit) entry->failures[entry->count++] = now;
}

bool Stream::wait(bool writing, Clock::time_point limit, bool* timedOut) const {
    const auto deadline = std::min(expires, limit);
    while (!stop.stop_requested()) {
        const bool bounded = deadline != Clock::time_point::max();
        const auto remaining = bounded ?
            std::chrono::ceil<std::chrono::microseconds>(deadline - Clock::now()).count() : 0;
        if (bounded && remaining <= 0) {
            if (timedOut) *timedOut = true;
            return false;
        }
        fd_set sockets;
        FD_ZERO(&sockets);
        FD_SET(socket, &sockets);
        timeval timeout{static_cast<long>(remaining / 1000000), static_cast<long>(remaining % 1000000)};
        const int ready = select(0, writing ? nullptr : &sockets, writing ? &sockets : nullptr, nullptr,
                                 bounded ? &timeout : nullptr);
        if (ready != SOCKET_ERROR) {
            if (timedOut) *timedOut = ready == 0;
            return ready > 0 && !stop.stop_requested();
        }
        if (WSAGetLastError() != WSAEINTR) return false;
    }
    return false;
}

bool Stream::receive(Clock::time_point limit, bool* timedOut) {
    const size_t previous = encrypted.size();
    if (previous >= maxInput || !wait(false, limit, timedOut)) return false;
    const auto count = static_cast<int>(std::min(readBlock, maxInput - previous));
    encrypted.resize(previous + count);
    const int got = recv(socket, encrypted.data() + previous, count, 0);
    encrypted.resize(got > 0 ? previous + got : previous);
    return got > 0;
}

bool Stream::sendRaw(std::string_view bytes, Clock::time_point limit) {
    while (!bytes.empty() && wait(true, limit)) {
        const auto size = static_cast<int>(std::min(bytes.size(), maxInput));
        const int sent = send(socket, bytes.data(), size, 0);
        if (sent == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) continue;
        if (sent <= 0) return false;
        bytes.remove_prefix(sent);
    }
    return bytes.empty();
}

void Stream::retain(size_t extra) {
    if (extra && extra < encrypted.size())
        std::memmove(encrypted.data(), encrypted.data() + encrypted.size() - extra, extra);
    encrypted.resize(extra);
}

HandshakeResult Stream::accept(CredHandle* credentials, std::chrono::milliseconds timeout, std::string_view authority) {
    credential = credentials;
    const auto deadline = std::min(expires, Clock::now() + timeout);
    u_long nonblocking = 1;
    if (ioctlsocket(socket, FIONBIO, &nonblocking) != 0) return HandshakeResult::Ignored;
    bool timedOut{};
    if (!receive(deadline, &timedOut))
        return timedOut && !stop.stop_requested() && deadline < expires
            ? HandshakeResult::IdleTimeout : HandshakeResult::Ignored;
    if (encrypted.front() != 0x16) {
        // Never echo path, authority, headers or input. Recognize only ordinary plaintext HTTP verbs.
        while (encrypted.size() < 8 && !plaintextHttp({encrypted.data(), encrypted.size()}) && receive(deadline)) {}
        if (!authority.empty() && plaintextHttp({encrypted.data(), encrypted.size()}))
            sendRaw(transfer_address::httpsRequired(authority), deadline);
        return HandshakeResult::NonTls;
    }
    // After accepting the ClientHello, Schannel may report an alert or an
    // encrypted TLS 1.3 disconnect when the browser refuses our certificate.
    bool initialHello = true;
    while (!stop.stop_requested() && Clock::now() < deadline) {
        if (initialHello && encrypted.size() >= 5) {
            const auto payload = (static_cast<unsigned char>(encrypted[3]) << 8) |
                                  static_cast<unsigned char>(encrypted[4]);
            if (encrypted[1] != 3 || !payload || payload > 16384 ||
                (encrypted.size() > 5 && encrypted[5] != 1))
                return HandshakeResult::MalformedHello;
        }
        SecBuffer in[]{{static_cast<unsigned long>(encrypted.size()), SECBUFFER_TOKEN, encrypted.data()},
                       {0, SECBUFFER_EMPTY, nullptr}};
        SecBufferDesc input{SECBUFFER_VERSION, ARRAYSIZE(in), in};
        Token out;
        ULONG attributes{};
        const auto status = AcceptSecurityContext(credential, SecIsValidHandle(&context) ? &context : nullptr,
            &input, serverFlags, SECURITY_NATIVE_DREP, &context, &out.desc, &attributes, nullptr);
        if (status == SEC_E_INCOMPLETE_MESSAGE) {
            if (initialHello && encrypted.size() >= maxInput) return HandshakeResult::MalformedHello;
            if (!receive(deadline)) return HandshakeResult::Ignored;
            continue;
        }
        if (status != SEC_E_OK && status != SEC_I_CONTINUE_NEEDED) {
            const bool malformed = status == SEC_E_INVALID_TOKEN || status == SEC_E_ILLEGAL_MESSAGE;
            return initialHello && malformed ? HandshakeResult::MalformedHello : HandshakeResult::Ignored;
        }
        initialHello = false;
        const size_t extra = in[1].BufferType == SECBUFFER_EXTRA ? in[1].cbBuffer : 0;
        if (extra > encrypted.size() || !sendRaw(out.bytes(), deadline)) return HandshakeResult::Ignored;
        retain(extra);
        if (status == SEC_E_OK) {
            negotiated.dwVersion = SECPKGCONTEXT_CIPHERINFO_V1;
            established = QueryContextAttributesW(&context, SECPKG_ATTR_STREAM_SIZES, &sizes) == SEC_E_OK &&
                sizes.cbMaximumMessage && sizes.cbMaximumMessage <= maxInput &&
                QueryContextAttributesW(&context, SECPKG_ATTR_CIPHER_INFO, &negotiated) == SEC_E_OK &&
                allowed(negotiated);
            return established ? HandshakeResult::Accepted : HandshakeResult::Ignored;
        }
        if (encrypted.empty() && !receive(deadline)) return HandshakeResult::Ignored;
    }
    return HandshakeResult::Ignored;
}

int Stream::read(std::span<char> destination, Clock::time_point deadline) {
    if (destination.empty()) return 0;
    if (!established || failed) return -1;
    while (readPosition == plaintext.size()) {
        if (stop.stop_requested() || Clock::now() >= std::min(expires, deadline) ||
            (encrypted.empty() && !receive(deadline))) return -1;
        SecBuffer buffers[]{{static_cast<unsigned long>(encrypted.size()), SECBUFFER_DATA, encrypted.data()},
            {0, SECBUFFER_EMPTY, nullptr}, {0, SECBUFFER_EMPTY, nullptr}, {0, SECBUFFER_EMPTY, nullptr}};
        SecBufferDesc input{SECBUFFER_VERSION, ARRAYSIZE(buffers), buffers};
        const auto status = DecryptMessage(&context, &input, 0, nullptr);
        if (status == SEC_E_INCOMPLETE_MESSAGE) {
            if (!receive(deadline)) return -1;
            continue;
        }
        if (status == SEC_I_CONTEXT_EXPIRED) return 0;
        if (status != SEC_E_OK) { // This includes SEC_I_RENEGOTIATE. Never allow client renegotiation.
            failed = true;
            return -1;
        }
        size_t extra{};
        plaintext.clear();
        readPosition = 0;
        for (const auto& buffer : buffers) {
            if (buffer.BufferType == SECBUFFER_EXTRA) extra = buffer.cbBuffer;
            if (buffer.BufferType == SECBUFFER_DATA && buffer.cbBuffer) {
                const auto* bytes = static_cast<const char*>(buffer.pvBuffer);
                plaintext.assign(bytes, bytes + buffer.cbBuffer);
            }
        }
        if (extra > encrypted.size()) { failed = true; return -1; }
        retain(extra);
    }
    const size_t count = std::min(destination.size(), plaintext.size() - readPosition);
    std::copy_n(plaintext.data() + readPosition, count, destination.data());
    readPosition += count;
    return static_cast<int>(count);
}

bool Stream::write(std::string_view bytes) {
    if (!established || failed) return false;
    while (!bytes.empty()) {
        const auto count = static_cast<ULONG>(std::min<size_t>(bytes.size(), sizes.cbMaximumMessage));
        output.resize(sizes.cbHeader + count + sizes.cbTrailer);
        std::memcpy(output.data() + sizes.cbHeader, bytes.data(), count);
        SecBuffer buffers[]{{sizes.cbHeader, SECBUFFER_STREAM_HEADER, output.data()},
            {count, SECBUFFER_DATA, output.data() + sizes.cbHeader},
            {sizes.cbTrailer, SECBUFFER_STREAM_TRAILER, output.data() + sizes.cbHeader + count},
            {0, SECBUFFER_EMPTY, nullptr}};
        SecBufferDesc message{SECBUFFER_VERSION, ARRAYSIZE(buffers), buffers};
        const auto deadline = Clock::now() + ioLimit;
        if (EncryptMessage(&context, 0, &message, 0) != SEC_E_OK ||
            !sendRaw({output.data(), buffers[0].cbBuffer + buffers[1].cbBuffer + buffers[2].cbBuffer}, deadline)) {
            failed = true;
            return false;
        }
        bytes.remove_prefix(count);
    }
    return true;
}

void Stream::close() {
    if (!established || failed || stop.stop_requested()) return;
    established = false;
    DWORD shutdown = SCHANNEL_SHUTDOWN;
    SecBuffer command{sizeof(shutdown), SECBUFFER_TOKEN, &shutdown};
    SecBufferDesc control{SECBUFFER_VERSION, 1, &command};
    Token out;
    DWORD attributes{};
    if (ApplyControlToken(&context, &control) == SEC_E_OK &&
        AcceptSecurityContext(credential, &context, nullptr, serverFlags, SECURITY_NATIVE_DREP, &context,
                              &out.desc, &attributes, nullptr) == SEC_E_OK)
        sendRaw(out.bytes(), Clock::now() + std::chrono::milliseconds(200));
}
}

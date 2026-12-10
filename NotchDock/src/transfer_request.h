#pragma once

#include <array>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string_view>

namespace transfer_request {
inline constexpr size_t maxHeaderBytes = 8192;
inline constexpr size_t pinLength = 6;

struct Request {
    bool post{};
    std::string_view target, host, origin, cookie, pin, filename, device, remember, agent, body;
    std::optional<uint64_t> contentLength;
    std::string_view upgrade, connection, socketKey, socketVersion;
};

inline bool asciiEqual(std::string_view left, std::string_view right) {
    if (left.size() != right.size()) return false;
    const auto lower = [](char ch) { return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch; };
    for (size_t i = 0; i < left.size(); ++i)
        if (lower(left[i]) != lower(right[i])) return false;
    return true;
}

inline bool headerContains(std::string_view value, std::string_view token) {
    while (!value.empty()) {
        const auto comma = value.find(',');
        auto item = value.substr(0, comma);
        const auto first = item.find_first_not_of(" \t");
        const auto last = item.find_last_not_of(" \t");
        if (first != item.npos && asciiEqual(item.substr(first, last - first + 1), token)) return true;
        if (comma == value.npos) break;
        value.remove_prefix(comma + 1);
    }
    return false;
}

inline bool secretMatches(std::string_view supplied, std::string_view expected) {
    if (supplied.size() != expected.size()) return false;
    // Length is public. Read every byte even when the first byte differs.
    volatile unsigned difference = 0;
    for (size_t i = 0; i < expected.size(); ++i)
        difference = difference | (static_cast<unsigned char>(supplied[i]) ^
                                   static_cast<unsigned char>(expected[i]));
    return difference == 0;
}

inline bool pinMatches(std::string_view supplied, std::string_view expected) {
    return expected.size() == pinLength && secretMatches(supplied, expected);
}

inline std::optional<Request> parse(std::string_view bytes) {
    const auto headerEnd = bytes.find("\r\n\r\n");
    const auto lineEnd = bytes.find("\r\n");
    if (headerEnd == bytes.npos || headerEnd > maxHeaderBytes - 4 || lineEnd >= headerEnd)
        return std::nullopt;
    auto line = bytes.substr(0, lineEnd);
    Request request;
    if (line.starts_with("GET ")) line.remove_prefix(4);
    else if (line.starts_with("POST ")) {
        request.post = true;
        line.remove_prefix(5);
    } else return std::nullopt;
    constexpr std::string_view protocol = " HTTP/1.1";
    if (!line.ends_with(protocol)) return std::nullopt;
    line.remove_suffix(protocol.size());
    // Routes consist solely of an opaque token and fixed ASCII path segments.
    constexpr std::string_view manifest = "/manifest.webmanifest";
    const auto checkedPath = line.ends_with(manifest) ? line.substr(0, line.size() - manifest.size()) : line;
    if (!checkedPath.starts_with('/') ||
        checkedPath.find_first_not_of("/abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") != line.npos)
        return std::nullopt;
    request.target = line;

    std::array<std::string_view, 64> seen{};
    size_t count{};
    auto fields = bytes.substr(lineEnd + 2, headerEnd - lineEnd - 2);
    while (!fields.empty()) {
        const auto end = fields.find("\r\n");
        const auto field = fields.substr(0, end);
        const auto colon = field.find(':');
        if (colon == field.npos || !colon || count == seen.size()) return std::nullopt;
        const auto name = field.substr(0, colon);
        if (name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!#$%&'*+-.^_`|~") != name.npos)
            return std::nullopt;
        for (size_t i = 0; i < count; ++i)
            if (asciiEqual(seen[i], name)) return std::nullopt;
        seen[count++] = name;

        auto value = field.substr(colon + 1);
        for (const unsigned char ch : value)
            if ((ch < 32 && ch != '\t') || ch == 127) return std::nullopt;
        const auto first = value.find_first_not_of(" \t");
        const auto last = value.find_last_not_of(" \t");
        value = first == value.npos ? std::string_view{} : value.substr(first, last - first + 1);
        if (asciiEqual(name, "transfer-encoding")) return std::nullopt;
        auto* output = asciiEqual(name, "host") ? &request.host :
                       asciiEqual(name, "origin") ? &request.origin :
                       asciiEqual(name, "cookie") ? &request.cookie :
                       asciiEqual(name, "x-notchdock-code") ? &request.pin :
                       asciiEqual(name, "x-notchdock-device") ? &request.device :
                       asciiEqual(name, "x-notchdock-remember") ? &request.remember :
                       asciiEqual(name, "user-agent") ? &request.agent :
                       asciiEqual(name, "upgrade") ? &request.upgrade :
                       asciiEqual(name, "connection") ? &request.connection :
                       asciiEqual(name, "sec-websocket-key") ? &request.socketKey :
                       asciiEqual(name, "sec-websocket-version") ? &request.socketVersion :
                       asciiEqual(name, "x-notchdock-filename") ? &request.filename : nullptr;
        if (output) {
            if ((value.empty() && output != &request.agent) ||
                (output == &request.device && value.size() > 64) ||
                (output == &request.remember && value != "1")) return std::nullopt;
            *output = value;
        }
        if (asciiEqual(name, "content-length")) {
            if (value.empty()) return std::nullopt;
            uint64_t length{};
            const auto result = std::from_chars(value.data(), value.data() + value.size(), length);
            if (result.ec != std::errc{} || result.ptr != value.data() + value.size()) return std::nullopt;
            request.contentLength = length;
        }
        if (end == fields.npos) break;
        fields.remove_prefix(end + 2);
    }

    request.body = bytes.substr(headerEnd + 4);
    const auto declared = request.contentLength.value_or(0);
    if (request.body.size() > declared || (!request.post && declared != 0)) return std::nullopt;
    return request;
}
}

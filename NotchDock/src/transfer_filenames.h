#pragma once

#include <windows.h>
#include <charconv>
#include <string>
#include <string_view>

namespace transfer_filenames {
inline std::string encodeFilename(std::string_view name) {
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

inline std::wstring uploadName(std::string_view encoded, bool rejectStreams = false) {
    if (encoded.empty() || encoded.size() > 4096) return {};
    std::string bytes;
    for (size_t i = 0; i < encoded.size(); ++i) {
        if (encoded[i] != '%') {
            bytes += encoded[i];
            continue;
        }
        if (i + 2 >= encoded.size()) return {};
        unsigned byte{};
        const auto result = std::from_chars(encoded.data() + i + 1, encoded.data() + i + 3, byte, 16);
        if (result.ec != std::errc{} || result.ptr != encoded.data() + i + 3) return {};
        bytes += static_cast<char>(byte);
        i += 2;
    }
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(),
        static_cast<int>(bytes.size()), nullptr, 0);
    if (size <= 0 || size > 180) return {};
    std::wstring name(size, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(),
        static_cast<int>(bytes.size()), name.data(), size);
    if (rejectStreams && name.find(L':') != name.npos) return {};
    for (auto& ch : name) {
        if (ch < 32 || std::wstring_view(L"<>:\"/\\|?*").find(ch) != std::wstring_view::npos) ch = L'_';
    }
    while (!name.empty() && (name.back() == L'.' || name.back() == L' ')) name.pop_back();
    auto stem = name.substr(0, name.find(L'.'));
    for (auto& ch : stem) if (ch >= L'a' && ch <= L'z') ch -= L'a' - L'A';
    while (!stem.empty() && stem.back() == L' ') stem.pop_back();
    if (stem == L"CON" || stem == L"PRN" || stem == L"AUX" || stem == L"NUL" ||
        stem == L"CONIN$" || stem == L"CONOUT$" ||
        (stem.size() == 4 && (stem.starts_with(L"COM") || stem.starts_with(L"LPT")) &&
         std::wstring_view(L"0123456789\u00B9\u00B2\u00B3").find(stem.back()) != std::wstring_view::npos)) {
        name.insert(name.begin(), L'_');
    }
    return name;
}
}

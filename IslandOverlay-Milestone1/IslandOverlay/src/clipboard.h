#pragma once

#include <windows.h>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

class ClipboardHistory {
public:
    enum class Kind { All, Text, Link, Image, Files };
    struct Entry {
        Kind kind{};
        UINT format{};
        std::wstring title;
        std::wstring detail;
        std::vector<uint8_t> data;
        std::vector<uint8_t> preview;
        UINT width{};
        UINT height{};
    };

    bool capture(HWND window);
    bool restore(HWND window, size_t index);
    void clear() { history.clear(); }
    const std::vector<Entry>& entries() const { return history; }
    size_t count(Kind filter) const;
    std::optional<size_t> index(Kind filter, size_t position) const;

private:
    std::vector<Entry> history;
    DWORD sequence{};
};

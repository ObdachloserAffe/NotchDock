#pragma once

#include <windows.h>
#include <cstdint>
#include <optional>
#include <memory>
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

    ClipboardHistory();
    ~ClipboardHistory();
    static constexpr UINT changed = WM_APP + 12;
    void capture(HWND window);
    bool receive();
    void cancel();
    bool restore(HWND window, size_t index);
    void clear();
    const std::vector<std::shared_ptr<const Entry>>& entries() const { return history; }
    size_t count(Kind filter) const;
    std::optional<size_t> index(Kind filter, size_t position) const;

private:
    using History = std::vector<std::shared_ptr<const Entry>>;
    struct State;
    std::unique_ptr<State> state;
    History history;
};

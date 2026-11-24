#pragma once

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include "shelf.h"

class PhoneShare {
public:
    static constexpr int qrSize = 29;
    using Qr = std::array<bool, qrSize * qrSize>;
    static Qr encode(std::string_view url);
    PhoneShare();
    ~PhoneShare();
    bool start(const FileShelf& shelf);
    void stop();
    bool active() const { return state != nullptr; }
    const Qr& code() const { return qr; }
    const std::wstring& error() const { return failure; }
    size_t count() const;

private:
    struct State;
    std::unique_ptr<State> state;
    Qr qr{};
    std::wstring failure;
};

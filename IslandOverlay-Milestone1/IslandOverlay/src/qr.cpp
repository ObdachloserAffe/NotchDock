#include "phone_share.h"

#include <algorithm>
#include <cmath>

namespace {
uint8_t multiply(uint8_t left, uint8_t right) {
    unsigned result{};
    for (unsigned value = left; right; right >>= 1) {
        if (right & 1) result ^= value;
        value = (value << 1) ^ ((value & 0x80) ? 0x11D : 0);
    }
    return static_cast<uint8_t>(result);
}
}

PhoneShare::Qr PhoneShare::encode(std::string_view url) {
    // Version 3-L, byte mode, one block of 55 data and 15 correction codewords.
    Qr modules{}, function{};
    if (url.size() > 53) return modules;
    std::array<uint8_t, 70> words{};
    size_t bit{};
    const auto append = [&](unsigned value, int count) {
        for (int i = count - 1; i >= 0; --i, ++bit) {
            words[bit / 8] |= static_cast<uint8_t>(((value >> i) & 1) << (7 - bit % 8));
        }
    };
    append(4, 4);
    append(static_cast<unsigned>(url.size()), 8);
    for (const auto byte : url) append(static_cast<uint8_t>(byte), 8);
    append(0, 4);
    for (size_t i = bit / 8; i < 55; ++i) words[i] = (i - bit / 8) % 2 ? 0x11 : 0xEC;

    std::array<uint8_t, 15> generator{};
    generator.back() = 1;
    uint8_t root = 1;
    for (size_t i = 0; i < generator.size(); ++i) {
        for (size_t j = 0; j < generator.size(); ++j) {
            generator[j] = multiply(generator[j], root);
            if (j + 1 < generator.size()) generator[j] ^= generator[j + 1];
        }
        root = multiply(root, 2);
    }
    for (size_t i = 0; i < 55; ++i) {
        const auto factor = static_cast<uint8_t>(words[i] ^ words[55]);
        for (size_t j = 0; j < generator.size(); ++j) {
            const uint8_t next = j + 1 < generator.size() ? words[56 + j] : 0;
            words[55 + j] = static_cast<uint8_t>(next ^ multiply(generator[j], factor));
        }
    }

    const auto fixed = [&](int x, int y, bool dark) {
        if (x < 0 || y < 0 || x >= qrSize || y >= qrSize) return;
        modules[y * qrSize + x] = dark;
        function[y * qrSize + x] = true;
    };
    for (int i = 0; i < qrSize; ++i) {
        fixed(6, i, i % 2 == 0);
        fixed(i, 6, i % 2 == 0);
    }
    const auto finder = [&](int cx, int cy) {
        for (int y = -4; y <= 4; ++y) {
            for (int x = -4; x <= 4; ++x) {
                const auto distance = std::max(std::abs(x), std::abs(y));
                fixed(cx + x, cy + y, distance != 2 && distance != 4);
            }
        }
    };
    finder(3, 3);
    finder(qrSize - 4, 3);
    finder(3, qrSize - 4);
    for (int y = -2; y <= 2; ++y) {
        for (int x = -2; x <= 2; ++x) {
            fixed(22 + x, 22 + y, std::max(std::abs(x), std::abs(y)) != 1);
        }
    }
    const auto format = [](int i) { return ((0x77C4 >> i) & 1) != 0; }; // Level L, mask 0.
    for (int i = 0; i < 6; ++i) fixed(8, i, format(i));
    fixed(8, 7, format(6));
    fixed(8, 8, format(7));
    fixed(7, 8, format(8));
    for (int i = 9; i < 15; ++i) fixed(14 - i, 8, format(i));
    for (int i = 0; i < 8; ++i) fixed(qrSize - 1 - i, 8, format(i));
    for (int i = 8; i < 15; ++i) fixed(8, qrSize - 15 + i, format(i));
    fixed(8, qrSize - 8, true);

    bit = 0;
    bool upward = true;
    for (int right = qrSize - 1; right >= 1; right -= 2, upward = !upward) {
        if (right == 6) --right;
        for (int row = 0; row < qrSize; ++row) {
            const int y = upward ? qrSize - 1 - row : row;
            for (int x : {right, right - 1}) {
                const auto index = y * qrSize + x;
                if (function[index]) continue;
                const bool dark = bit < words.size() * 8 && ((words[bit / 8] >> (7 - bit % 8)) & 1);
                modules[index] = dark != ((x + y) % 2 == 0);
                ++bit;
            }
        }
    }
    return modules;
}

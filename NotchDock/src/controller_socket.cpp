#include "controller_socket.h"
#include "diagnostics.h"

#include <bcrypt.h>

namespace controller_socket {
namespace {
using namespace controller_input;
using transfer_tls::Clock;

bool readExact(transfer_tls::Stream& stream, std::span<char> buffer, Clock::time_point expires) {
    while (!buffer.empty()) {
        const int read = stream.read(buffer, expires);
        if (read <= 0) return false;
        buffer = buffer.subspan(static_cast<size_t>(read));
    }
    return true;
}

bool sendFrame(transfer_tls::Stream& stream, unsigned char opcode, std::string_view data) {
    std::string reply{static_cast<char>(0x80 | opcode), static_cast<char>(data.size())};
    reply += data;
    return stream.write(reply);
}

struct Mouse {
    bool left{}, right{};
    bool reported{};
    bool input(DWORD flags, LONG x = 0, LONG y = 0, LONG data = 0) {
        INPUT value{};
        value.type = INPUT_MOUSE;
        value.mi.dx = x;
        value.mi.dy = y;
        value.mi.mouseData = static_cast<DWORD>(data);
        value.mi.dwFlags = flags;
        if (SendInput(1, &value, sizeof(value)) == 1) return true;
        if (!reported) diagnostics::log(diagnostics::Event::WindowOperation, diagnostics::Domain::Win32, GetLastError());
        reported = true;
        return false;
    }
    void button(bool alternate, bool down) {
        auto& pressed = alternate ? right : left;
        if (pressed == down) return;
        const DWORD flags = alternate ? (down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP) :
                                       (down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP);
        if (input(flags)) pressed = down;
    }
    ~Mouse() { button(false, false); button(true, false); }

    void dispatch(const Event& event) {
        switch (event.type) {
        case Type::Pointer:
            if (event.phase != Phase::Cancel)
                input(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK, absolute(event.x), absolute(event.y));
            if (event.phase != Phase::Move) button(false, event.phase == Phase::Down);
            break;
        case Type::Absolute:
            input(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK, absolute(event.x), absolute(event.y));
            break;
        case Type::Relative: input(MOUSEEVENTF_MOVE, std::lround(event.x), std::lround(event.y)); break;
        case Type::Button: button(event.right, event.phase == Phase::Down); break;
        case Type::Scroll:
            if (event.x) input(MOUSEEVENTF_HWHEEL, 0, 0, std::lround(event.x));
            if (event.y) input(MOUSEEVENTF_WHEEL, 0, 0, std::lround(event.y));
            break;
        default: break;
        }
    }
};
}

bool accept(transfer_tls::Stream& stream, std::string_view key) {
    if (key.size() != 24 || !key.ends_with("==") ||
        key.substr(0, 22).find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/") != key.npos)
        return false;
    std::string challenge(key);
    challenge += "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    BYTE digest[20]{};
    DWORD size = sizeof(digest);
    if (!CryptHashCertificate2(BCRYPT_SHA1_ALGORITHM, 0, nullptr,
        reinterpret_cast<const BYTE*>(challenge.data()), static_cast<DWORD>(challenge.size()), digest, &size)) return false;
    char encoded[32]{};
    DWORD count = sizeof(encoded);
    if (!CryptBinaryToStringA(digest, size, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, encoded, &count))
        return false;
    return stream.write(std::string("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
                                    "Connection: Upgrade\r\nSec-WebSocket-Accept: ") + encoded + "\r\n\r\n");
}

void run(transfer_tls::Stream& stream, std::stop_token stop, Clock::time_point expires,
         const std::function<bool(bool, Client)>& connected) {
    enum class State { Hello, Auth, Ready } state = State::Hello;
    struct Connection {
        const std::function<bool(bool, Client)>& notify;
        bool active{};
        Client client{};
        ~Connection() { if (active) notify(false, client); }
    } connection{connected};
    Mouse mouse;
    // The upgrade already authenticated the cookie and origin. hello/auth negotiate this stream only.
    const auto authenticateBy = std::min(expires, Clock::now() + std::chrono::seconds(5));
    auto window = Clock::now();
    unsigned frames{};
    while (!stop.stop_requested() && Clock::now() < expires) {
        char header[2]{}, mask[4]{};
        const auto headerDeadline = state == State::Ready ? expires : authenticateBy;
        if (!readExact(stream, {header, 1}, headerDeadline)) break;
        const auto deadline = std::min(headerDeadline, Clock::now() + std::chrono::seconds(5));
        if (!readExact(stream, {header + 1, 1}, deadline)) break;
        const auto opcode = static_cast<unsigned char>(header[0]) & 15;
        const auto length = static_cast<unsigned char>(header[1]) & 127;
        if ((static_cast<unsigned char>(header[0]) & 0xF0) != 0x80 || !(header[1] & 0x80) ||
            length > 125 || (opcode != 1 && opcode != 8 && opcode != 9 && opcode != 10)) break;
        std::array<char, 125> data{};
        if (!readExact(stream, mask, deadline) || !readExact(stream, {data.data(), static_cast<size_t>(length)}, deadline)) break;
        for (int i = 0; i < length; ++i) data[i] ^= mask[i % 4];
        const std::string_view payload(data.data(), length);
        if (Clock::now() - window >= std::chrono::seconds(1)) { window = Clock::now(); frames = 0; }
        if (++frames > 240) break;
        if (opcode == 8) { sendFrame(stream, 8, {}); break; }
        if (opcode == 9) { if (!sendFrame(stream, 10, payload)) break; continue; }
        if (opcode == 10) continue;
        if (state == State::Ready && payload == "ping") continue;
        const auto event = parse(payload);
        if (!event || stop.stop_requested() || Clock::now() >= expires) break;
        if (state == State::Hello && event->type == Type::Hello) {
            if (!sendFrame(stream, 1, "hello")) break;
            connection.client = event->client;
            state = State::Auth;
        } else if (state == State::Auth && event->type == Type::Auth) {
            if (!connected(true, connection.client)) break;
            connection.active = true;
            if (!sendFrame(stream, 1, "auth ok")) break;
            state = State::Ready;
        } else if (state == State::Ready && event->type != Type::Hello && event->type != Type::Auth) {
            mouse.dispatch(*event);
        } else break;
    }
}
}

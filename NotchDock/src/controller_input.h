#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <optional>
#include <string_view>

namespace controller_input {
enum class Type { Hello, Auth, Absolute, Relative, Pointer, Button, Scroll };
enum class Device { Pen, Touch, Mouse };
enum class Client { Browser, IPad, IPhone };
enum class Phase { Down, Move, Up, Cancel };

struct Event {
    Type type;
    double x{}, y{}, pressure{}, tiltX{}, tiltY{};
    Device device{Device::Mouse};
    Phase phase{Phase::Move};
    bool right{};
    Client client{};
};

inline std::optional<Event> parse(std::string_view message) {
    std::array<std::string_view, 8> fields{};
    size_t count{};
    while (!message.empty() && count < fields.size()) {
        const auto end = message.find(' ');
        fields[count++] = message.substr(0, end);
        message = end == message.npos ? std::string_view{} : message.substr(end + 1);
    }
    if (!message.empty()) return std::nullopt;
    const auto number = [&](size_t i, double& value, double minimum, double maximum) {
        const auto field = fields[i];
        if (field.empty()) return false;
        const auto result = std::from_chars(field.data(), field.data() + field.size(), value);
        return result.ec == std::errc{} && result.ptr == field.data() + field.size() &&
            std::isfinite(value) && value >= minimum && value <= maximum;
    };
    if ((count == 1 || count == 2) && fields[0] == "hello") {
        Event event{Type::Hello};
        if (fields[1] == "ipad") event.client = Client::IPad;
        if (fields[1] == "iphone") event.client = Client::IPhone;
        return event;
    }
    if (count == 1 && fields[0] == "auth") return Event{Type::Auth};
    if (count == 3 && (fields[0] == "move_abs" || fields[0] == "move_rel" || fields[0] == "scroll")) {
        const bool absolute = fields[0] == "move_abs";
        const bool relative = fields[0] == "move_rel";
        Event event{absolute ? Type::Absolute : relative ? Type::Relative : Type::Scroll};
        if (number(1, event.x, absolute ? 0 : -120, absolute ? 1 : 120) &&
            number(2, event.y, absolute ? 0 : -120, absolute ? 1 : 120)) return event;
    }
    if (count == 3 && fields[0] == "button" && (fields[1] == "left" || fields[1] == "right") &&
        (fields[2] == "down" || fields[2] == "up")) {
        Event event{Type::Button};
        event.right = fields[1] == "right";
        event.phase = fields[2] == "down" ? Phase::Down : Phase::Up;
        return event;
    }
    if (count == 8 && fields[0] == "pointer") {
        Event event{Type::Pointer};
        if (fields[1] == "down") event.phase = Phase::Down;
        else if (fields[1] == "up") event.phase = Phase::Up;
        else if (fields[1] == "cancel") event.phase = Phase::Cancel;
        else if (fields[1] != "move") return std::nullopt;
        if (fields[2] == "pen") event.device = Device::Pen;
        else if (fields[2] == "touch") event.device = Device::Touch;
        else if (fields[2] != "mouse") return std::nullopt;
        if (number(3, event.x, 0, 1) && number(4, event.y, 0, 1) && number(5, event.pressure, 0, 1) &&
            number(6, event.tiltX, -90, 90) && number(7, event.tiltY, -90, 90)) return event;
    }
    return std::nullopt;
}

inline long absolute(double value) { return std::lround(std::clamp(value, 0.0, 1.0) * 65535); }

}

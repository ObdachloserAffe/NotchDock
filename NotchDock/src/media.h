#pragma once

#include <windows.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class Media {
public:
    enum class Action { Previous, Toggle, Next, Seek };
    struct Cover {
        unsigned width{};
        unsigned height{};
        std::vector<uint8_t> pixels;
    };

    Media();
    ~Media();
    void start(HWND window, UINT message);
    void stop();
    void receive();
    void setExpanded(bool expanded);
    void command(Action action, double fraction = 0.0);
    bool canToggleForApp(const std::wstring& appId, const std::wstring& executable) const;
    bool toggleForApp(const std::wstring& appId, const std::wstring& executable);
    bool enabled(Action action) const;
    std::optional<double> progress() const;
    double durationSeconds() const;
    bool advancing() const;
    bool playing() const;
    bool available() const;
    const std::wstring& title() const;
    const std::wstring& artist() const;
    std::shared_ptr<const Cover> cover() const;
    uint64_t revision() const;

private:
    struct State;
    std::unique_ptr<State> state;
};

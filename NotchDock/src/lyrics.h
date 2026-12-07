#pragma once

#include <windows.h>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

class Lyrics {
public:
    enum class Status { Idle, Loading, Retrying, Ready, Missing, Unavailable };
    struct Line {
        double at;
        std::wstring text;
        struct Cue {
            size_t offset;
            double at;
        };
        std::vector<Cue> cues;
    };
    struct Word {
        size_t offset;
        double at;
    };
    Lyrics();
    ~Lyrics();
    void lookup(HWND window, UINT message, uint64_t track, std::wstring_view title,
                std::wstring_view artist, double duration);
    void receive();
    void allowRetry();
    void pause();
    void cancel();
    void stop();
    Status status() const { return currentStatus; }
    const std::vector<Line>& lines() const { return currentLines; }
    static std::vector<Line> parse(std::wstring_view text);
    static std::vector<Word> timeWords(const Line& line, double nextAt);

private:
    struct State;
    std::unique_ptr<State> state;
    Status currentStatus{Status::Idle};
    std::vector<Line> currentLines;
    uint64_t requested{};
    bool hasRequest{};
};

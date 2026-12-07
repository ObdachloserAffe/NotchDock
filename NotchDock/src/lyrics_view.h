#pragma once

#include "lyrics.h"
#include "ui_motion.h"
#include <dwrite.h>
#include <wrl/client.h>
#include <iterator>
#include <optional>
#include <span>

namespace lyrics_view {

struct Viewport {
    float left, top, right, bottom;
    static constexpr float gap = 13;
    static constexpr float pulseHeight = 12;

    bool includes(float y, float height) const { return y >= top && y + height <= bottom; }
    float edgeFade(float y, float height) const {
        const float edge = std::clamp(std::min(y - top, bottom - (y + height)) / 32.0f, 0.0f, 1.0f);
        return edge * edge * (3 - 2 * edge);
    }
};

inline constexpr double wordFade = 0.12;

struct WordHighlight {
    UINT32 length{}, upcoming{};
    std::optional<UINT32> current;
    float emphasis{1.0f};
};

inline WordHighlight highlightWords(std::span<const Lyrics::Word> words, UINT32 length, double seconds, bool motion) {
    const auto upcoming = std::ranges::upper_bound(words, seconds, {}, &Lyrics::Word::at);
    WordHighlight result{length, upcoming == words.end() ? length : static_cast<UINT32>(upcoming->offset)};
    if (upcoming != words.begin()) {
        const auto word = std::prev(upcoming);
        result.current = static_cast<UINT32>(word->offset);
        const double fadeTime = upcoming == words.end() ? wordFade : std::min(wordFade, upcoming->at - word->at);
        if (motion && fadeTime > 0) {
            const auto t = static_cast<float>(std::clamp((seconds - word->at) / fadeTime, 0.0, 1.0));
            result.emphasis = t * t * (3 - 2 * t);
        }
    }
    return result;
}

struct Row {
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    float height{};
    float scale{1};
    float textTop{};
    float y{};
    float opacity{};
    bool focused{};
};

struct Playback {
    double seconds;
    double duration;
    uint64_t revision;
    bool scrubbing;
    bool playing;
    bool advancing;
};

struct Frame {
    std::vector<Row> rows;
    WordHighlight words;
    std::optional<float> pulseY;
    bool animatePulse{};
};

class State {
public:
    Frame prepare(std::span<const Lyrics::Line> lines, const Playback& playback, const Viewport& view,
                  IDWriteFactory& factory, IDWriteTextFormat& format, ui_motion::Clock::time_point now);
    bool animating(ui_motion::Clock::time_point now) const { return scroll.active(now) || pulse || wordMotion; }
    void finish() { scroll.finish(); pulse = wordMotion = false; }
    void reset() { activeLine.reset(); scroll.reset(0); pulse = wordMotion = false; }

private:
    std::optional<size_t> activeLine;
    uint64_t track{};
    ui_motion::Tween scroll;
    bool pulse{}, motionEnabled{}, wordMotion{};
    std::vector<Lyrics::Word> words;
};

}

#include "lyrics_view.h"

#include <utility>

namespace lyrics_view {
namespace {

Row measure(std::wstring_view text, bool focused, const Viewport& view,
            IDWriteFactory& factory, IDWriteTextFormat& format) {
    if (text.find_first_not_of(L" \t\r\n\u00A0\u200B\uFEFF") == std::wstring_view::npos) return {};
    Row row;
    if (FAILED(factory.CreateTextLayout(text.data(), static_cast<UINT32>(text.size()), &format,
        view.right - view.left, 4096, row.layout.GetAddressOf()))) return {};
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_NONE, 0, 0};
    row.layout->SetTrimming(&trimming, nullptr);
    row.layout->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK);
    row.layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    if (focused) {
        const DWRITE_TEXT_RANGE range{0, static_cast<UINT32>(text.size())};
        row.layout->SetFontSize(18.0f, range);
        row.layout->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, range);
    }
    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(row.layout->GetMetrics(&metrics)) || metrics.height <= 0) return {};
    row.scale = std::min(1.0f, (view.bottom - view.top - 4.0f) / metrics.height);
    row.height = std::ceil(metrics.height * row.scale);
    row.textTop = metrics.top;
    row.focused = focused;
    return row;
}

}

Frame State::prepare(std::span<const Lyrics::Line> lines, const Playback& playback, const Viewport& view,
                     IDWriteFactory& factory, IDWriteTextFormat& format, ui_motion::Clock::time_point now) {
    const auto next = std::ranges::upper_bound(lines, playback.seconds, {}, &Lyrics::Line::at);
    const auto active = next == lines.begin() ? lines.size() : static_cast<size_t>(next - lines.begin() - 1);
    const auto measureLine = [&](size_t index) {
        return measure(lines[index].text, index == active, view, factory, format);
    };
    auto current = active < lines.size() ? measureLine(active) : Row{};
    const float focusHeight = current.layout ? current.height : Viewport::pulseHeight;
    if (!activeLine || track != playback.revision || *activeLine != active) {
        BOOL animations{};
        motionEnabled = SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0) && animations;
        if (motionEnabled && !playback.scrubbing && activeLine && track == playback.revision) {
            const auto previous = *activeLine < lines.size() ? measureLine(*activeLine) : Row{};
            const float distance = std::min(62.0f, Viewport::gap +
                (focusHeight + (previous.layout ? previous.height : Viewport::pulseHeight)) / 2);
            const bool forward = *activeLine == lines.size() || (active < lines.size() && active > *activeLine);
            const double offset = scroll.value(now) + (forward ? distance : -distance);
            const double room = std::max(0.0f, (view.bottom - view.top - focusHeight) / 2 - 2.0f);
            scroll.reset(std::clamp(offset, -room, room));
            scroll.moveTo(0, now, std::chrono::milliseconds(240));
        } else {
            scroll.reset(0);
        }
        activeLine = active;
        track = playback.revision;
        words = current.layout ? Lyrics::timeWords(lines[active],
            next != lines.end() ? next->at : playback.duration) : std::vector<Lyrics::Word>{};
    }
    pulse = !current.layout && motionEnabled && playback.playing && !playback.scrubbing;
    wordMotion = current.layout && !words.empty() && playback.advancing && !playback.scrubbing &&
        playback.seconds < words.back().at + wordFade;

    Frame frame;
    const float focusY = (view.top + view.bottom) / 2 + static_cast<float>(scroll.value(now)) - focusHeight / 2;
    const auto add = [&](Row&& row, float y, float opacity) {
        if (!view.includes(y, row.height)) return;
        row.y = y;
        row.opacity = opacity * view.edgeFade(y, row.height);
        frame.rows.push_back(std::move(row));
    };
    float y = focusY - Viewport::gap;
    for (size_t index = active < lines.size() ? active : 0; index > 0 && y > view.top;) {
        auto row = measureLine(--index);
        if (!row.layout) continue;
        y -= row.height;
        if (y < view.top) break;
        add(std::move(row), y, 0.30f);
        y -= Viewport::gap;
    }
    if (current.layout) {
        frame.words = highlightWords(words, static_cast<UINT32>(lines[active].text.size()), playback.seconds, motionEnabled);
        add(std::move(current), focusY, 1.0f);
    } else {
        frame.pulseY = focusY + Viewport::pulseHeight / 2;
        frame.animatePulse = pulse;
    }
    y = focusY + focusHeight + Viewport::gap;
    for (auto line = next; line != lines.end() && y < view.bottom; ++line) {
        auto row = measureLine(static_cast<size_t>(line - lines.begin()));
        if (!row.layout) continue;
        if (y + row.height > view.bottom) break;
        const auto height = row.height;
        add(std::move(row), y, 0.55f);
        y += height + Viewport::gap;
    }
    return frame;
}

}

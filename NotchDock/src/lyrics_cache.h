#pragma once

#include "lyrics.h"
#include <algorithm>
#include <cmath>
#include <deque>

namespace lyrics_cache {

inline constexpr wchar_t userAgent[] = L"NotchDock/" NOTCHDOCK_VERSION
    L" (https://github.com/ObdachloserAffe/NotchDock)";

struct Entry {
    std::wstring title, artist;
    double duration;
    Lyrics::Status status;
    std::vector<Lyrics::Line> lines;
};

class Cache {
public:
    const Entry* find(std::wstring_view title, std::wstring_view artist, double duration) const {
        const auto match = std::ranges::find_if(entries, [&](const Entry& entry) {
            return entry.title == title && entry.artist == artist &&
                ((duration > 0) == (entry.duration > 0)) && std::abs(entry.duration - duration) <= 0.5;
        });
        return match == entries.end() ? nullptr : &*match;
    }

    void remember(std::wstring_view title, std::wstring_view artist, double duration,
                  Lyrics::Status status, const std::vector<Lyrics::Line>& lines) {
        if (status != Lyrics::Status::Ready && status != Lyrics::Status::Missing) return;
        if (find(title, artist, duration)) return;
        entries.push_front({std::wstring(title), std::wstring(artist), duration, status, lines});
        if (entries.size() > 32) entries.pop_back();
    }

private:
    std::deque<Entry> entries;
};

}

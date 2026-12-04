#pragma once

#include "clipboard.h"

namespace clipboard_budget {
inline constexpr size_t maxHistory = 64 * 1024 * 1024;
inline constexpr size_t maxCount = 24;

inline size_t bytesUsed(const ClipboardHistory::Entry& entry) {
    return entry.data.size() + entry.preview.size() +
        (entry.title.size() + entry.detail.size()) * sizeof(wchar_t);
}

template <typename Range, typename Size>
size_t retainedCount(const Range& newestFirst, Size bytes) {
    size_t total{}, keep{};
    for (const auto& entry : newestFirst) {
        total += bytes(entry);
        if (total > maxHistory || keep == maxCount) break;
        ++keep;
    }
    return keep;
}
}

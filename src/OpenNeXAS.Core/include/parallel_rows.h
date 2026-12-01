#pragma once

// Rows of pixel work shared between cores (after OpenShiina's ParallelRows, which the MPEG-1
// decoder uses): a call is cut into a few equal pieces of at least PieceWork pixels, at most
// MaxParts(); work too small for two pieces runs on the calling thread.

#include <algorithm>
#include <cstdint>
#include <functional>
#include <thread>
#include <vector>

namespace nexas::ParallelRows {

constexpr int64_t PieceWork = int64_t(1) << 18;

inline int MaxParts() {
    static const int parts = std::clamp(static_cast<int>(std::thread::hardware_concurrency()), 1, 4);
    return parts;
}

// Runs range(from, to) over rows 0 to count: in equal pieces on several threads when the work is
// worth it, else at once on this thread.
inline void For(int count, int64_t work, const std::function<void(int, int)>& range) {
    int parts = static_cast<int>(std::min<int64_t>({MaxParts(), work / PieceWork, count}));
    if (parts < 2) {
        range(0, count);
        return;
    }
    std::vector<std::thread> threads;
    threads.reserve(parts - 1);
    for (int i = 1; i < parts; ++i)
        threads.emplace_back(range, count * i / parts, count * (i + 1) / parts);
    range(0, count / parts);
    for (auto& t : threads) t.join();
}

} // namespace nexas::ParallelRows

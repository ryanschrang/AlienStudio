#pragma once
// LIVE-04: one bit per Session track, for any compiled track limit (a std::uint64_t stops at 64).
#include "SessionCapacity.h"
#include <array>
#include <atomic>
#include <bit>
#include <bitset>
#include <cstddef>
#include <cstdint>

namespace alien {
using TrackMask = std::bitset<static_cast<std::size_t>(maxSessionTracks)>;

// Calls `visit(index)` for each set bit, lowest first, and stops after the last one.
template <std::size_t N, class Visit>
void forEachSet(const std::bitset<N>& mask, Visit&& visit) {
    for (std::size_t i = 0, left = mask.count(); left != 0 && i < N; ++i)
        if (mask[i]) { --left; visit(i); }
}
// Whether every one of the first `count` bits is set.
template <std::size_t N>
bool allSetBelow(const std::bitset<N>& mask, std::size_t count) noexcept {
    return (mask | (std::bitset<N>{}.set() << count)).all();
}

// A mask one thread writes and another reads without a lock. Each word is atomic on its own: a reader
// may see some words of a new value and some of the old one, which suits monitoring switches only.
template <std::size_t N>
class AtomicBits {
public:
    void store(const std::bitset<N>& value, std::memory_order order = std::memory_order_seq_cst) noexcept {
        for (std::size_t w = 0; w < words.size(); ++w) {
            std::uint64_t word = 0;
            for (std::size_t b = 0; b < 64 && w * 64 + b < N; ++b)
                if (value[w * 64 + b]) word |= std::uint64_t{1} << b;
            words[w].store(word, order);
        }
    }
    std::bitset<N> load(std::memory_order order = std::memory_order_seq_cst) const noexcept {
        std::bitset<N> value;
        for (std::size_t w = 0; w < words.size(); ++w)
            for (auto word = words[w].load(order); word != 0; word &= word - 1)
                value.set(w * 64 + static_cast<std::size_t>(std::countr_zero(word)));
        return value;
    }
private:
    std::array<std::atomic<std::uint64_t>, (N + 63) / 64> words{};
};
using AtomicTrackMask = AtomicBits<static_cast<std::size_t>(maxSessionTracks)>;
} // namespace alien

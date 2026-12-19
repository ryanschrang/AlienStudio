#pragma once
// MIDI-10: System Exclusive over UMP, the 7-bit form (message type 0x3, 64-bit packets of up to six data bytes).
// Header-only and real-time safe: no heap, locks or logging. `encodeSysex7` cuts a message's data bytes (without the
// MIDI 1.0 F0 and F7) into packets; `Sysex7Assembler` puts a stream of packets back together, one message at a time for
// each of the 16 groups, so messages on different groups may interleave. Wiring this to a device, and the librarian that
// would use it, are not part of this header.
#include "Midi2Ump.h"
#include <array>
#include <cstddef>
#include <cstdint>

namespace alien::midi2 {

namespace sysex7 {
inline constexpr std::uint8_t complete = 0x0, start = 0x1, continuation = 0x2, end = 0x3;
inline constexpr std::size_t perPacket = 6;
}

// First word: type 3 | group | status | number of data bytes in this packet (0-6) | data byte 1 | data byte 2.
inline constexpr std::uint32_t sysex7Word0(std::uint8_t group, std::uint8_t status, std::uint8_t count,
                                           std::uint8_t b1, std::uint8_t b2) noexcept {
    return (std::uint32_t{mtData64} << 28) | (static_cast<std::uint32_t>(group & 0x0f) << 24)
        | (static_cast<std::uint32_t>(status & 0x0f) << 20) | (static_cast<std::uint32_t>(count & 0x0f) << 16)
        | (static_cast<std::uint32_t>(b1 & 0x7f) << 8) | static_cast<std::uint32_t>(b2 & 0x7f);
}
// Second word: data bytes 3-6.
inline constexpr std::uint32_t sysex7Word1(std::uint8_t b3, std::uint8_t b4, std::uint8_t b5, std::uint8_t b6) noexcept {
    return (static_cast<std::uint32_t>(b3 & 0x7f) << 24) | (static_cast<std::uint32_t>(b4 & 0x7f) << 16)
        | (static_cast<std::uint32_t>(b5 & 0x7f) << 8) | static_cast<std::uint32_t>(b6 & 0x7f);
}

// Calls emit(word0, word1) for each packet of the message `data[0..size)`. Returns false, emitting nothing, when a byte
// has its top bit set (it is not a data byte). An empty message is one complete packet with no data.
template<class Emit>
bool encodeSysex7(std::uint8_t group, const std::uint8_t* data, std::size_t size, Emit&& emit) noexcept {
    for (std::size_t i = 0; i < size; ++i) if (data[i] > 0x7f) return false;
    std::size_t done = 0;
    do {
        const std::size_t left = size - done, count = left < sysex7::perPacket ? left : sysex7::perPacket;
        const bool first = done == 0, last = done + count == size;
        const std::uint8_t status = first && last ? sysex7::complete : first ? sysex7::start : last ? sysex7::end : sysex7::continuation;
        auto at = [&](std::size_t i) { return i < count ? data[done + i] : std::uint8_t{0}; };
        emit(sysex7Word0(group, status, static_cast<std::uint8_t>(count), at(0), at(1)), sysex7Word1(at(2), at(3), at(4), at(5)));
        done += count;
    } while (done < size);
    return true;
}

// Puts SysEx7 packets back together. `Capacity` is the longest message kept per group; a longer one is dropped whole
// (counted in `overflows`) rather than cut. A continue or end packet with no start, and a start inside an unfinished
// message (which restarts it), are counted in `sequenceErrors`.
template<std::size_t Capacity = 512>
class Sysex7Assembler {
public:
    std::size_t overflows{0}, sequenceErrors{0};

    // Feed one packet's two words. Calls onMessage(group, data, size) when a message is complete. Anything that is not a
    // SysEx7 packet, or has a bad count, is ignored and returns false.
    template<class OnMessage>
    bool feed(std::uint32_t word0, std::uint32_t word1, OnMessage&& onMessage) noexcept {
        if (messageTypeOf(word0) != mtData64) return false;
        const auto group = groupOf(word0);
        const auto status = static_cast<std::uint8_t>((word0 >> 20) & 0x0f);
        const auto count = static_cast<std::size_t>((word0 >> 16) & 0x0f);
        if (count > sysex7::perPacket || status > sysex7::end) return false;
        const std::array<std::uint8_t, 6> bytes{
            static_cast<std::uint8_t>((word0 >> 8) & 0x7f), static_cast<std::uint8_t>(word0 & 0x7f),
            static_cast<std::uint8_t>((word1 >> 24) & 0x7f), static_cast<std::uint8_t>((word1 >> 16) & 0x7f),
            static_cast<std::uint8_t>((word1 >> 8) & 0x7f), static_cast<std::uint8_t>(word1 & 0x7f)};
        auto& state = groups[group];
        if (status == sysex7::complete || status == sysex7::start) {
            if (status == sysex7::start && state.open) ++sequenceErrors;
            state = {};
        } else if (!state.open) {   // continue or end with nothing started
            ++sequenceErrors;
            return true;
        }
        if (status == sysex7::start || status == sysex7::continuation) state.open = true;
        if (!state.dropped) {
            if (state.size + count > Capacity) { state.dropped = true; ++overflows; }
            else for (std::size_t i = 0; i < count; ++i) state.data[state.size++] = bytes[i];
        }
        if (status == sysex7::complete || status == sysex7::end) {
            const bool keep = !state.dropped;
            const auto size = state.size;
            if (keep) onMessage(group, state.data.data(), size);
            state = {};
        }
        return true;
    }

private:
    struct State { std::array<std::uint8_t, Capacity> data{}; std::size_t size{0}; bool open{false}, dropped{false}; };
    std::array<State, 16> groups{};
};

} // namespace alien::midi2

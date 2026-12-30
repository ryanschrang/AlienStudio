#pragma once
// C10 / PARITY-41 first slice: Universal MIDI Packet (UMP) parse and route.
// Header-only, real-time-safe (no heap, locks, or logging). Decodes MIDI 1.0 and
// MIDI 2.0 channel-voice UMPs and can downscale MIDI 2.0 values to MIDI 1.0
// status/data triples for the existing live input path. Device I/O, SysEx7/8
// payloads, clip sequencing, and high-res plugin delivery stay for later slices.
#include <array>
#include <cstddef>
#include <cstdint>

namespace alien::midi2 {

inline constexpr std::uint8_t mtUtility = 0x0;
inline constexpr std::uint8_t mtSystem = 0x1;
inline constexpr std::uint8_t mtMidi1ChannelVoice = 0x2;
inline constexpr std::uint8_t mtData64 = 0x3;
inline constexpr std::uint8_t mtMidi2ChannelVoice = 0x4;
inline constexpr std::uint8_t mtData128 = 0x5;

// Word count for one complete UMP by message-type nibble (UMP Format 1.0 table).
inline constexpr std::size_t wordCount(std::uint8_t messageType) noexcept {
    switch (messageType & 0x0f) {
    case 0x0: case 0x1: case 0x2: case 0x6: case 0x7: return 1;
    case 0x3: case 0x4: case 0x8: case 0x9: case 0xa: return 2;
    case 0xb: case 0xc: return 3;
    default: return 4; // 0x5, 0xd, 0xe, 0xf
    }
}

inline constexpr std::uint8_t messageTypeOf(std::uint32_t word0) noexcept {
    return static_cast<std::uint8_t>((word0 >> 28) & 0x0f);
}

inline constexpr std::uint8_t groupOf(std::uint32_t word0) noexcept {
    return static_cast<std::uint8_t>((word0 >> 24) & 0x0f);
}

// MMA-style 16-bit velocity → 7-bit: zero stays zero; non-zero maps to 1..127.
inline constexpr int scale16To7(std::uint16_t value) noexcept {
    if (value == 0) return 0;
    const int scaled = static_cast<int>((static_cast<std::uint32_t>(value) + 0x0100u) >> 9);
    return scaled < 1 ? 1 : (scaled > 127 ? 127 : scaled);
}

// Top 7 bits of a 32-bit MIDI 2.0 data field.
inline constexpr int scale32To7(std::uint32_t value) noexcept {
    return static_cast<int>((value >> 25) & 0x7f);
}

// Top 14 bits of a 32-bit pitch-bend field (MIDI 1.0 centre 0x2000 ↔ 0x80000000).
inline constexpr int scale32To14(std::uint32_t value) noexcept {
    return static_cast<int>((value >> 18) & 0x3fff);
}

enum class Kind : std::uint8_t {
    none = 0,
    utility,
    system,
    midi1ChannelVoice,
    midi2ChannelVoice,
    data,
    reserved
};

struct Packet {
    Kind kind{Kind::none};
    std::uint8_t messageType{};
    std::uint8_t group{};
    std::uint8_t status{};       // MIDI 1.0: full status byte; MIDI 2.0: opcode in high nibble sense (0x80..0xef style via opcode<<4|channel stored separately)
    std::uint8_t channel{};      // 0..15
    std::uint8_t opcode{};       // MIDI 2.0 channel-voice opcode 0x0..0xf (or MIDI 1.0 status & 0xf0)>>4
    std::uint8_t index{};        // note / CC index / etc.
    std::uint8_t detail{};       // attribute type, option flags, data2 for MIDI 1.0
    std::uint16_t value16{};     // note velocity, etc.
    std::uint32_t value32{};     // pressure / CC / pitch-bend / program bank packing
    std::uint8_t wordCount{};
    std::array<std::uint32_t, 4> words{};
};

struct Midi1Message {
    int status{-1};
    int data1{};
    int data2{};
    bool valid{false};
};

inline Kind classify(std::uint8_t messageType) noexcept {
    switch (messageType & 0x0f) {
    case mtUtility: return Kind::utility;
    case mtSystem: return Kind::system;
    case mtMidi1ChannelVoice: return Kind::midi1ChannelVoice;
    case mtMidi2ChannelVoice: return Kind::midi2ChannelVoice;
    case mtData64: case mtData128: return Kind::data;
    default: return Kind::reserved;
    }
}

// Parse one complete packet starting at words[0]. Needs at least wordCount(mt) words.
// Returns false when the buffer is short or the first word is unusable.
inline bool parse(const std::uint32_t* words, std::size_t available, Packet& out) noexcept {
    out = {};
    if (words == nullptr || available == 0) return false;
    const auto mt = messageTypeOf(words[0]);
    const auto count = wordCount(mt);
    if (available < count) return false;
    out.messageType = mt;
    out.group = groupOf(words[0]);
    out.kind = classify(mt);
    out.wordCount = static_cast<std::uint8_t>(count);
    for (std::size_t i = 0; i < count; ++i) out.words[i] = words[i];

    if (mt == mtMidi1ChannelVoice) {
        out.status = static_cast<std::uint8_t>((words[0] >> 16) & 0xff);
        out.channel = static_cast<std::uint8_t>(out.status & 0x0f);
        out.opcode = static_cast<std::uint8_t>((out.status >> 4) & 0x0f);
        out.index = static_cast<std::uint8_t>((words[0] >> 8) & 0xff);
        out.detail = static_cast<std::uint8_t>(words[0] & 0xff);
        out.value16 = out.detail;
        return out.status >= 0x80 && out.status <= 0xef;
    }

    if (mt == mtMidi2ChannelVoice) {
        out.opcode = static_cast<std::uint8_t>((words[0] >> 20) & 0x0f);
        out.channel = static_cast<std::uint8_t>((words[0] >> 16) & 0x0f);
        out.status = static_cast<std::uint8_t>((out.opcode << 4) | out.channel);
        out.index = static_cast<std::uint8_t>((words[0] >> 8) & 0xff);
        out.detail = static_cast<std::uint8_t>(words[0] & 0xff);
        out.value32 = words[1];
        if (out.opcode == 0x8 || out.opcode == 0x9)
            out.value16 = static_cast<std::uint16_t>((words[1] >> 16) & 0xffff);
        return true;
    }

    if (mt == mtSystem) {
        out.status = static_cast<std::uint8_t>((words[0] >> 16) & 0xff);
        out.index = static_cast<std::uint8_t>((words[0] >> 8) & 0xff);
        out.detail = static_cast<std::uint8_t>(words[0] & 0xff);
        return out.status >= 0xf0;
    }

    return out.kind != Kind::none;
}

// Downscale a channel-voice packet to one MIDI 1.0 triple. Program changes with
// bank-valid set also need separate CC0/CC32 emits — use routeMidi1() for that.
inline Midi1Message toMidi1(const Packet& packet) noexcept {
    Midi1Message m{};
    if (packet.kind == Kind::midi1ChannelVoice) {
        m.status = packet.status;
        m.data1 = packet.index;
        m.data2 = packet.detail;
        m.valid = true;
        return m;
    }
    if (packet.kind != Kind::midi2ChannelVoice) return m;

    const int ch = packet.channel & 0x0f;
    switch (packet.opcode) {
    case 0x8: // note off
        m = {0x80 | ch, packet.index & 0x7f, scale16To7(packet.value16), true};
        return m;
    case 0x9: { // MIDI 2.0 note-on with velocity 0 is still a note start; MIDI 1.0 0x90/vel0 is note-off.
        int vel = scale16To7(packet.value16);
        if (vel == 0) vel = 1;
        m = {0x90 | ch, packet.index & 0x7f, vel, true};
        return m;
    }
    case 0xa: // poly pressure
        m = {0xa0 | ch, packet.index & 0x7f, scale32To7(packet.value32), true};
        return m;
    case 0xb: // control change (7-bit index path only in this slice)
        if (packet.index > 127) return m;
        m = {0xb0 | ch, packet.index, scale32To7(packet.value32), true};
        return m;
    case 0xc: // program change (bank handled by routeMidi1)
        m = {0xc0 | ch, static_cast<int>((packet.value32 >> 24) & 0x7f), 0, true};   // program: bits 31-24 of the second word
        return m;
    case 0xd: // channel pressure
        m = {0xd0 | ch, scale32To7(packet.value32), 0, true};
        return m;
    case 0xe: { // pitch bend
        const int bend = scale32To14(packet.value32);
        m = {0xe0 | ch, bend & 0x7f, (bend >> 7) & 0x7f, true};
        return m;
    }
    default:
        return m; // per-note / registered controllers: later slice
    }
}

// Emit zero or more MIDI 1.0 triples for a packet. Program change with bank-valid
// (detail bit 0) emits CC0, CC32, then program change in that order.
template<class Emit>
void routeMidi1(const Packet& packet, Emit&& emit) noexcept {
    if (packet.kind == Kind::midi2ChannelVoice && packet.opcode == 0xc) {
        const int ch = packet.channel & 0x0f;
        if ((packet.detail & 0x01) != 0) {
            const int bankMsb = static_cast<int>((packet.value32 >> 8) & 0xff);
            const int bankLsb = static_cast<int>(packet.value32 & 0xff);
            emit(0xb0 | ch, 0, bankMsb & 0x7f);
            emit(0xb0 | ch, 32, bankLsb & 0x7f);
        }
        emit(0xc0 | ch, static_cast<int>((packet.value32 >> 24) & 0x7f), 0);
        return;
    }
    if (packet.kind == Kind::system) {
        // Single-byte real-time and common statuses that the live pipe already understands.
        if (packet.status == 0xf8 || packet.status == 0xfa || packet.status == 0xfb || packet.status == 0xfc)
            emit(packet.status, 0, 0);
        return;
    }
    // Registered and assignable controllers become the MIDI 1.0 RPN / NRPN sequences, 14 bits of the value.
    // Relative and per-note controllers have no MIDI 1.0 form and are dropped.
    if (packet.kind == Kind::midi2ChannelVoice && (packet.opcode == 0x2 || packet.opcode == 0x3)) {
        const int status = 0xb0 | (packet.channel & 0x0f);
        const bool registered = packet.opcode == 0x2;
        const int value = scale32To14(packet.value32);
        emit(status, registered ? 101 : 99, packet.index & 0x7f);
        emit(status, registered ? 100 : 98, packet.detail & 0x7f);
        emit(status, 6, (value >> 7) & 0x7f);
        emit(status, 38, value & 0x7f);
        return;
    }
    const auto m = toMidi1(packet);
    if (m.valid) emit(m.status, m.data1, m.data2);
}

// Walk a word stream; for each complete packet call `onPacket`, and also route
// channel-voice / selected system messages through `onMidi1(status, d1, d2)`.
// A complete-but-invalid packet (bad MIDI 1.0 status, etc.) is skipped by its
// UMP word count so later packets in the same buffer still run.
template<class OnPacket, class OnMidi1>
std::size_t route(const std::uint32_t* words, std::size_t count, OnPacket&& onPacket, OnMidi1&& onMidi1) noexcept {
    if (words == nullptr || count == 0) return 0;
    std::size_t i = 0, packets = 0;
    while (i < count) {
        Packet packet{};
        if (!parse(words + i, count - i, packet)) {
            const auto need = wordCount(messageTypeOf(words[i]));
            if (count - i < need) break; // truncated packet — wait for more words
            i += need;                   // skip a complete but rejected packet
            continue;
        }
        onPacket(packet);
        routeMidi1(packet, onMidi1);
        i += packet.wordCount;
        ++packets;
    }
    return packets;
}

// Builders for tests and future device adapters (host byte order = native uint32 words).
inline constexpr std::uint32_t midi1Word(std::uint8_t group, std::uint8_t status,
                                         std::uint8_t data1, std::uint8_t data2) noexcept {
    return (std::uint32_t{mtMidi1ChannelVoice} << 28)
        | (static_cast<std::uint32_t>(group & 0x0f) << 24)
        | (static_cast<std::uint32_t>(status) << 16)
        | (static_cast<std::uint32_t>(data1) << 8)
        | static_cast<std::uint32_t>(data2);
}

inline constexpr std::uint32_t midi2Word0(std::uint8_t group, std::uint8_t opcode, std::uint8_t channel,
                                          std::uint8_t index, std::uint8_t detail) noexcept {
    return (std::uint32_t{mtMidi2ChannelVoice} << 28)
        | (static_cast<std::uint32_t>(group & 0x0f) << 24)
        | (static_cast<std::uint32_t>(opcode & 0x0f) << 20)
        | (static_cast<std::uint32_t>(channel & 0x0f) << 16)
        | (static_cast<std::uint32_t>(index) << 8)
        | static_cast<std::uint32_t>(detail);
}

inline constexpr std::uint32_t systemWord(std::uint8_t group, std::uint8_t status,
                                          std::uint8_t data1 = 0, std::uint8_t data2 = 0) noexcept {
    return (std::uint32_t{mtSystem} << 28)
        | (static_cast<std::uint32_t>(group & 0x0f) << 24)
        | (static_cast<std::uint32_t>(status) << 16)
        | (static_cast<std::uint32_t>(data1) << 8)
        | static_cast<std::uint32_t>(data2);
}

} // namespace alien::midi2

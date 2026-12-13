#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace alien::mcu {

// Mackie Control (Universal) wire format.
// https://github.com/NicoG60/TouchMCU/blob/main/doc/mackie_control_protocol.md
inline constexpr int stripCount = 8;
inline constexpr int masterStrip = stripCount;
inline constexpr int lastPosition = 0x3fff;
inline constexpr std::uint8_t soloFirst = 0x08, muteFirst = 0x10, selectFirst = 0x18, touchFirst = 0x68;
inline constexpr std::uint8_t bankLeft = 0x2e, bankRight = 0x2f, channelLeft = 0x30, channelRight = 0x31;
inline constexpr std::uint8_t stop = 0x5d, play = 0x5e, record = 0x5f;
inline constexpr std::uint8_t panFirst = 0x10, ringFirst = 0x30;
inline constexpr std::array<std::uint8_t, 7> deviceQuery{0xf0, 0, 0, 0x66, 0x14, 0, 0xf7};
using Midi = std::array<std::uint8_t, 3>;
using LcdText = std::array<std::uint8_t, 7>;
using Track = std::uint64_t;

inline bool isPortName(std::string name) {
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (name.find("xt") != std::string::npos || name.find("hui") != std::string::npos) return false;
    return name.find("mackie control") != std::string::npos || name == "mcu" || name.starts_with("mcu pro");
}

inline bool isSystemMessage(std::span<const std::uint8_t> message, std::uint8_t command, std::size_t length) {
    return length >= 7 && message.size() == length && message.back() == 0xf7 && message[5] == command
        && std::equal(deviceQuery.begin(), deviceQuery.begin() + 5, message.begin())
        && std::all_of(message.begin() + 6, message.end() - 1, [](auto value) { return value <= 127; });
}

inline std::optional<std::array<std::uint8_t, 18>> connectionReply(std::span<const std::uint8_t> message) {
    if (!isSystemMessage(message, 0x01, 18)) return std::nullopt;
    std::array<std::uint8_t, 18> reply{};
    std::copy(message.begin(), message.end(), reply.begin());
    reply[5] = 0x02;
    const int a = message[13], b = message[14], c = message[15], d = message[16];
    reply[13] = static_cast<std::uint8_t>((a + (b ^ 0x0a) - d) & 0x7f);
    reply[14] = static_cast<std::uint8_t>(((c >> 4) ^ (a + d)) & 0x7f);
    reply[15] = static_cast<std::uint8_t>(((d - (c << 2)) ^ (a | b)) & 0x7f);
    reply[16] = static_cast<std::uint8_t>((b - c + (0xf0 ^ (d << 4))) & 0x7f);
    return reply;
}

inline double faderGain(int position, double maxGain) noexcept {
    const double unit = std::clamp(position, 0, lastPosition) / static_cast<double>(lastPosition);
    return maxGain * unit * unit;
}
inline int faderPosition(double gain, double maxGain) noexcept {
    if (!std::isfinite(gain)) return 0;
    return static_cast<int>(std::lround(lastPosition * std::sqrt(std::clamp(gain / maxGain, 0.0, 1.0))));
}
inline Midi faderMessage(int strip, int position) noexcept {
    return {static_cast<std::uint8_t>(0xe0 + strip), static_cast<std::uint8_t>(position & 0x7f),
            static_cast<std::uint8_t>(position >> 7)};
}
inline Midi led(int note, bool on) noexcept {
    return {0x90, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(on ? 127 : 0)};
}

inline LcdText lcdText(std::string_view text) {
    LcdText result{};
    result.fill(' ');
    std::size_t index = 0;
    for (unsigned char c : text) {
        if (index == result.size() - 1) break; // The last character is the gutter between two strips.
        if ((c & 0xc0) == 0x80) continue;      // A UTF-8 continuation byte is part of the previous character.
        result[index++] = c >= 32 && c <= 126 ? c : '?';
    }
    return result;
}
inline std::array<std::uint8_t, 15> lcdMessage(int strip, bool secondLine, const LcdText& text) {
    std::array<std::uint8_t, 15> bytes{0xf0, 0, 0, 0x66, 0x14, 0x12};
    bytes[6] = static_cast<std::uint8_t>(strip * 7 + (secondLine ? 56 : 0));
    std::copy(text.begin(), text.end(), bytes.begin() + 7);
    bytes.back() = 0xf7;
    return bytes;
}

struct Strip {
    Track id{};
    std::string name;
    std::string level;
    double gain{}, pan{};
    bool muted{}, soloed{}, selected{};
};
struct Transport { bool playing{}, recording{}, countIn{}; };
struct Action {
    enum Kind { fader, master, pan, mute, solo, select, start, stop, record } kind{};
    Track track{};
    int value{};
    std::uint64_t gesture{};
    bool operator==(const Action&) const = default;
};

// Deliver the latest move for each fader per UI tick. Flush before buttons and encoders to preserve edit order.
class ActionBatch {
public:
    template <class Perform>
    void push(const Action& action, Perform& perform) {
        if (action.kind != Action::fader && action.kind != Action::master) {
            flush(perform);
            perform(action);
            return;
        }
        for (auto& pending : faders) {
            if (!pending || pending->gesture == action.gesture) {
                pending = action;
                return;
            }
        }
        flush(perform);
        faders.front() = action;
    }

    template <class Perform>
    void flush(Perform& perform) {
        for (auto& pending : faders) {
            if (pending) perform(*pending);
            pending.reset();
        }
    }
private:
    std::array<std::optional<Action>, stripCount + 1> faders{};
};

class Mixer {
public:
    void reset() noexcept {
        firstTrack = trackCount = 0;
        releaseControls();
    }
    void releaseControls() noexcept {
        held.fill({});
        buttons.fill(false);
        invalidateFeedback();
    }
    void invalidateFeedback() noexcept { last = {}; transportLeds.fill(-1); }
    int trackOffset() const noexcept { return firstTrack; }
    void resize(int tracks) noexcept {
        trackCount = std::max(tracks, 0);
        firstTrack = std::min(firstTrack, lastTrack());
    }

    template <class ResolveTrack>
    std::optional<Action> handle(Midi midi, ResolveTrack resolveTrack, bool allowUntouchedFader = false) {
        const auto [status, number, value] = midi;
        if (number > 127 || value > 127) return std::nullopt;
        if (status >= 0xe0 && status <= 0xe0 + masterStrip) {
            const int strip = status - 0xe0;
            const auto& touch = held[strip];
            if (!touch.gesture) {
                if (!allowUntouchedFader || strip == masterStrip) return std::nullopt;
                const auto track = trackAt(strip, resolveTrack);
                if (!track) return std::nullopt;
                return Action{Action::fader, track, number + value * 128, track | (std::uint64_t{1} << 63)};
            }
            if (strip != masterStrip && !touch.track) return std::nullopt;
            return Action{strip == masterStrip ? Action::master : Action::fader, touch.track, number + value * 128, touch.gesture};
        }
        if (status == 0xb0 && number >= panFirst && number < panFirst + stripCount) {
            const auto track = trackAt(number - panFirst, resolveTrack);
            const int delta = (value & 0x40) ? -(value & 0x3f) : value;
            if (track && delta) return Action{Action::pan, track, delta};
            return std::nullopt;
        }
        if (status != 0x90 && status != 0x80) return std::nullopt;
        const bool pressed = status == 0x90 && value != 0;
        if (number >= touchFirst && number <= touchFirst + masterStrip) {
            const int strip = number - touchFirst;
            auto& touch = held[strip];
            if (pressed && !touch.gesture)
                touch = {strip == masterStrip ? 0 : trackAt(strip, resolveTrack), ++nextGesture};
            if (!pressed && touch.gesture) {
                touch = {};
                last[strip].position = -1;
            }
            return std::nullopt;
        }
        auto& wasPressed = buttons[number];
        if (wasPressed == pressed) return std::nullopt;
        wasPressed = pressed;
        if (!pressed) return std::nullopt;
        switch (number) {
        case bankLeft: moveBank(-stripCount); return std::nullopt;
        case bankRight: moveBank(stripCount); return std::nullopt;
        case channelLeft: moveBank(-1); return std::nullopt;
        case channelRight: moveBank(1); return std::nullopt;
        case play: return Action{Action::start};
        case stop: return Action{Action::stop};
        case record: return Action{Action::record};
        default: break;
        }
        if (number >= soloFirst && number < selectFirst + stripCount) {
            const auto track = trackAt((number - soloFirst) % stripCount, resolveTrack);
            if (track)
                return Action{number < muteFirst ? Action::solo : number < selectFirst ? Action::mute : Action::select, track};
        }
        return std::nullopt;
    }

    template <class ReadStrip, class Send>
    void refresh(ReadStrip readStrip, double masterGain, double maxMasterGain, Transport transport, Send send) {
        for (int strip = 0; strip < stripCount; ++strip) {
            const int row = firstTrack + strip;
            const Strip state = row < trackCount ? readStrip(row) : Strip{};
            updateFader(strip, faderPosition(state.gain, 2.0), send);
            auto& cache = last[strip];
            change(cache.mute, static_cast<int>(state.muted), led(muteFirst + strip, state.muted), send);
            change(cache.solo, static_cast<int>(state.soloed), led(soloFirst + strip, state.soloed), send);
            change(cache.select, static_cast<int>(state.selected), led(selectFirst + strip, state.selected), send);
            const int ring = state.id ? 1 + static_cast<int>(std::lround((std::clamp(state.pan, -1.0, 1.0) + 1.0) * 5.0)) : 0;
            change(cache.pan, ring, Midi{0xb0, static_cast<std::uint8_t>(ringFirst + strip), static_cast<std::uint8_t>(ring)}, send);
            const auto name = lcdText(state.name), level = lcdText(state.level);
            change(cache.name, name, lcdMessage(strip, false, name), send);
            change(cache.level, level, lcdMessage(strip, true, level), send);
        }
        updateFader(masterStrip, faderPosition(masterGain, maxMasterGain), send);
        const bool stopped = !transport.playing && !transport.countIn;
        change(transportLeds[0], static_cast<int>(transport.playing), led(play, transport.playing), send);
        change(transportLeds[1], static_cast<int>(stopped), led(stop, stopped), send);
        const bool recording = transport.recording || transport.countIn;
        change(transportLeds[2], static_cast<int>(recording), led(record, recording), send);
    }

private:
    struct Touch { Track track{}; std::uint64_t gesture{}; };
    struct Feedback {
        int position{-1}, mute{-1}, solo{-1}, select{-1}, pan{-1};
        LcdText name{}, level{};
    };
    int lastTrack() const noexcept { return std::max(0, trackCount - 1); }
    void moveBank(int offset) noexcept {
        if (std::any_of(held.begin(), held.begin() + stripCount, [](const auto& touch) { return touch.gesture != 0; })) return;
        const int candidate = firstTrack + offset;
        if (candidate <= lastTrack()) firstTrack = std::max(0, candidate);
    }
    template <class ResolveTrack>
    Track trackAt(int strip, ResolveTrack& resolveTrack) const {
        const int row = firstTrack + strip;
        return row < trackCount ? resolveTrack(row) : Track{};
    }
    template <class Value, class Packet, class Send>
    static void change(Value& previous, const Value& value, const Packet& packet, Send& send) {
        if (previous == value) return;
        send(packet);
        previous = value;
    }
    template <class Send>
    void updateFader(int strip, int position, Send& send) {
        if (!held[strip].gesture) change(last[strip].position, position, faderMessage(strip, position), send);
    }

    int firstTrack{}, trackCount{};
    std::uint64_t nextGesture{};
    std::array<Touch, stripCount + 1> held{};
    std::array<bool, 128> buttons{};
    std::array<Feedback, stripCount + 1> last{};
    std::array<int, 3> transportLeds{-1, -1, -1};
};

} // namespace alien::mcu

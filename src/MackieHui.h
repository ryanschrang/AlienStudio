#pragma once

#include "MackieControl.h"
#include <utility>

namespace alien::hui {

// HUI wire reference: https://forum.bome.com/uploads/short-url/aX7AWqj6FpgMiEMQi0kACDDTSSi.pdf
inline constexpr mcu::Midi ping{0x90, 0, 0}, pingReply{0x90, 0, 127};
inline constexpr int bankZone = 0x0a, encoderZone = 0x0b, transportZone = 0x0e;

inline bool isPortName(std::string name, bool flkey) {
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (flkey)
        return name.find("flkey 2") != std::string::npos
            && (name.find("daw") != std::string::npos || name.find("midiin2") != std::string::npos
                || name.find("midiout2") != std::string::npos);
    return name == "hui" || name.find("baby hui") != std::string::npos
        || (name.find("mackie") != std::string::npos && name.find("hui") != std::string::npos);
}

inline int mixerNote(int zone, int port) {
    if (zone < mcu::stripCount) {
        constexpr std::array notes{mcu::touchFirst, mcu::selectFirst, mcu::muteFirst, mcu::soloFirst};
        if (port < static_cast<int>(notes.size())) return notes[static_cast<std::size_t>(port)] + zone;
    } else if (zone == bankZone) {
        constexpr std::array notes{mcu::channelLeft, mcu::bankLeft, mcu::channelRight, mcu::bankRight};
        if (port < static_cast<int>(notes.size())) return notes[static_cast<std::size_t>(port)];
    } else if (zone == transportZone && port >= 3 && port <= 5) {
        return mcu::stop + port - 3;
    }
    return -1;
}

class Input {
public:
    void reset() { *this = {}; }
    bool panEnabled() const { return panMode; }

    template<class ResolveTrack>
    std::optional<mcu::Action> handle(mcu::Midi bytes, mcu::Mixer& mixer, ResolveTrack&& resolve, bool flkey) {
        if (bytes == pingReply) return {};
        const auto [status, cc, value] = bytes;
        if (status != 0xb0 || cc > 127 || value > 127) { zone.reset(); return {}; }
        if (cc == 0x0f) {
            zone = value;
            return {};
        }

        const auto selected = std::exchange(zone, std::nullopt);
        if (cc == 0x2f && selected && (value & 0x38) == 0) {
            const int port = value & 7;
            const bool pressed = (value & 0x40) != 0;
            if (*selected == encoderZone && pressed) {
                // V-Pots also carry send and routing edits. Only pan is supported in this profile.
                panMode = port == 2;
                mixer.invalidateFeedback();
                return {};
            }
            const int note = mixerNote(*selected, port);
            if (note < 0) return {};
            const int before = mixer.trackOffset();
            if (*selected < mcu::stripCount && port == 0)
                upper[static_cast<std::size_t>(*selected)].reset();
            const auto action = mixer.handle({0x90, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(pressed ? 127 : 0)}, resolve);
            if (before != mixer.trackOffset()) upper = {};
            return action;
        }
        if (cc < mcu::stripCount) {
            upper[cc] = value;
        } else if (cc >= 0x20 && cc < 0x20 + mcu::stripCount) {
            const int strip = cc - 0x20;
            const auto high = std::exchange(upper[static_cast<std::size_t>(strip)], std::nullopt);
            if (high) return mixer.handle({static_cast<std::uint8_t>(0xe0 + strip), value, *high}, resolve, flkey);
        } else if (panMode && cc >= 0x40 && cc < 0x40 + mcu::stripCount) {
            return mixer.handle({0xb0, static_cast<std::uint8_t>(mcu::panFirst + cc - 0x40),
                                 static_cast<std::uint8_t>(value ^ 0x40)}, resolve);
        }
        return {};
    }

private:
    std::optional<std::uint8_t> zone;
    std::array<std::optional<std::uint8_t>, mcu::stripCount> upper{};
    bool panMode{true};
};

template<class Send>
void feedback(mcu::Midi bytes, bool motorFaders, bool panEnabled, Send&& send) {
    const auto [status, number, value] = bytes;
    if (status >= 0xe0 && status < 0xe0 + mcu::stripCount) {
        if (!motorFaders) return;
        const int strip = status - 0xe0;
        send(mcu::Midi{0xb0, static_cast<std::uint8_t>(strip), value});
        send(mcu::Midi{0xb0, static_cast<std::uint8_t>(0x20 + strip), number});
    } else if (status == 0xb0 && number >= mcu::ringFirst && number < mcu::ringFirst + mcu::stripCount) {
        if (panEnabled) send(mcu::Midi{0xb0, static_cast<std::uint8_t>(0x10 + number - mcu::ringFirst), value});
    } else if (status == 0x90) {
        int zone = -1, port = 0;
        if (number >= mcu::soloFirst && number < mcu::selectFirst + mcu::stripCount) {
            zone = (number - mcu::soloFirst) % mcu::stripCount;
            port = number < mcu::muteFirst ? 3 : number < mcu::selectFirst ? 2 : 1;
        } else if (number >= mcu::stop && number <= mcu::record) {
            zone = transportZone;
            port = 3 + number - mcu::stop;
        }
        if (zone < 0) return;
        send(mcu::Midi{0xb0, 0x0c, static_cast<std::uint8_t>(zone)});
        send(mcu::Midi{0xb0, 0x2c, static_cast<std::uint8_t>(port | (value ? 0x40 : 0))});
    }
}

} // namespace alien::hui

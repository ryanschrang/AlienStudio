#pragma once

#include "LaunchpadX.h"

namespace alien::push2 {

// Ableton Push 2 in User mode, translated to and from the Launchpad X Session numbering so both grids share
// one banking and LED model: https://github.com/Ableton/push-interface
using Midi = launchpad_x::Midi;
using SysEx = launchpad_x::SysEx;

inline bool isUserPortName(std::string name) {
    std::transform(name.begin(), name.end(), name.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    // Windows labels the Live port "Ableton Push 2" and the User port MIDIIN2/MIDIOUT2.
    return name.find("push 2") != std::string::npos
        && (name.find("midiin2") != std::string::npos || name.find("midiout2") != std::string::npos
            || name.find("user port") != std::string::npos);
}

constexpr SysEx userMode(bool enabled) noexcept {
    return {0xf0, 0x00, 0x21, 0x1d, 0x01, 0x01, 0x0a, static_cast<std::uint8_t>(enabled), 0xf7};
}

inline constexpr std::uint8_t firstPad = 36, lastPad = 99;   // bottom left to top right, row by row
inline constexpr std::uint8_t firstScene = 36, lastScene = 43;   // scene CCs, bottom to top
inline constexpr std::uint8_t arrowLeft = 44, arrowRight = 45, arrowUp = 46, arrowDown = 47;

// A pad, scene button or arrow as the Launchpad message it stands for; anything else is not ours.
inline std::optional<Midi> toSession(Midi midi) noexcept {
    const auto [status, number, value] = midi;
    if (status == 0x90 && number >= firstPad && number <= lastPad) {
        const int pad = number - firstPad;
        return Midi{status, static_cast<std::uint8_t>((pad / 8 + 1) * 10 + pad % 8 + 1), value};
    }
    if (status != 0xb0) return std::nullopt;
    if (number >= firstScene && number <= lastScene)
        return Midi{status, launchpad_x::sceneButton(lastScene - number), value};
    switch (number) {
    case arrowLeft: return Midi{status, launchpad_x::left, value};
    case arrowRight: return Midi{status, launchpad_x::right, value};
    case arrowUp: return Midi{status, launchpad_x::up, value};
    case arrowDown: return Midi{status, launchpad_x::down, value};
    default: return std::nullopt;
    }
}

// An LED update from the Session model (only pads, scene buttons and arrows) as Push 2 numbers and palette.
inline Midi toDevice(Midi midi) noexcept {
    using State = launchpad_x::ClipState;
    constexpr std::uint8_t blue = 125, green = 126, red = 127, darkGray = 124, dimWhite = 16;
    constexpr std::uint8_t pulseQuarter = 0x99;   // note on, MIDI channel 10
    const auto [status, number, value] = midi;
    if (status == 0x90) {
        const auto note = static_cast<std::uint8_t>(firstPad + (number / 10 - 1) * 8 + number % 10 - 1);
        if (value == launchpad_x::colour(State::queued)) return {pulseQuarter, note, green};
        const std::uint8_t shade = value == launchpad_x::colour(State::ready) ? blue
            : value == launchpad_x::colour(State::playing) ? green
            : value == launchpad_x::colour(State::offline) ? red : 0;
        return {status, note, shade};
    }
    const auto lit = [value](std::uint8_t shade) { return value != 0 ? shade : std::uint8_t{0}; };
    switch (number) {
    case launchpad_x::left: return {status, arrowLeft, lit(dimWhite)};
    case launchpad_x::right: return {status, arrowRight, lit(dimWhite)};
    case launchpad_x::up: return {status, arrowUp, lit(dimWhite)};
    case launchpad_x::down: return {status, arrowDown, lit(dimWhite)};
    default: return {status, static_cast<std::uint8_t>(firstScene - 1 + number / 10), lit(darkGray)};
    }
}

} // namespace alien::push2

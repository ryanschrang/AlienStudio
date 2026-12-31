#pragma once
// INST-08 item A: EQ, compressor, reverb and delay. The values are first drafts that nobody has judged by ear.
#include "StockPresetTypes.h"

namespace alien::stock_presets {
namespace core {
inline constexpr Value lowCutAndAir[]{{"lowFreq", 90}, {"lowGain", -12}, {"highFreq", 10000}, {"highGain", 4}};
inline constexpr Value warmLows[]{{"lowFreq", 180}, {"lowGain", 3.5f}, {"highFreq", 8000}, {"highGain", -1}};
inline constexpr Value lessMud[]{{"m1Freq", 300}, {"m1Gain", -4}, {"m1Q", 1.4f}};
inline constexpr Value presenceBoost[]{{"m2Freq", 3500}, {"m2Gain", 3.5f}, {"m2Q", 0.9f}, {"highFreq", 8000}, {"highGain", 1}};

inline constexpr Value vocalLevelling[]{{"threshold", -24}, {"ratio", 3}, {"attack", 8}, {"release", 150}, {"knee", 9}, {"makeup", 5}};
inline constexpr Value drumPunch[]{{"threshold", -18}, {"ratio", 4}, {"attack", 30}, {"release", 60}, {"knee", 3}, {"makeup", 4}};
inline constexpr Value busGlue[]{{"threshold", -16}, {"ratio", 1.8f}, {"attack", 30}, {"release", 200}, {"knee", 8}, {"makeup", 2}};
inline constexpr Value parallelSmash[]{{"threshold", -36}, {"ratio", 12}, {"attack", 1}, {"release", 80}, {"knee", 0}, {"makeup", 10}, {"mix", 0.35f}};

inline constexpr Value smallRoom[]{{"size", 0.25f}, {"damping", 0.5f}, {"width", 0.7f}, {"preDelay", 5}, {"mix", 0.18f}};
inline constexpr Value vocalPlate[]{{"size", 0.55f}, {"damping", 0.2f}, {"width", 1}, {"preDelay", 30}, {"mix", 0.22f}};
inline constexpr Value largeHall[]{{"size", 0.85f}, {"damping", 0.45f}, {"width", 1}, {"preDelay", 40}, {"mix", 0.28f}};
inline constexpr Value darkWash[]{{"size", 0.92f}, {"damping", 0.85f}, {"width", 1}, {"preDelay", 20}, {"mix", 0.4f}};

// division: 0 1/16, 1 1/8 triplet, 2 1/8, 3 1/8 dotted, 4 1/4
inline constexpr Value slapback[]{{"time", 110}, {"sync", 0}, {"feedback", 0.1f}, {"tone", 6000}, {"mix", 0.25f}};
inline constexpr Value eighthPingPong[]{{"sync", 1}, {"division", 2}, {"pingPong", 1}, {"feedback", 0.4f}, {"tone", 9000}, {"mix", 0.28f}};
inline constexpr Value dottedEighth[]{{"sync", 1}, {"division", 3}, {"feedback", 0.42f}, {"tone", 8000}, {"mix", 0.26f}};
inline constexpr Value darkQuarter[]{{"sync", 1}, {"division", 4}, {"feedback", 0.55f}, {"tone", 2200}, {"mix", 0.3f}};
} // namespace core

using L = locale::Id;
inline constexpr std::array<Preset, 16> corePresets{{
    {"eq", "low-cut-and-air", L::fxpEqLowCutAir, L::fxpEqLowCutAirTip, core::lowCutAndAir},
    {"eq", "warm-lows", L::fxpEqWarmLows, L::fxpEqWarmLowsTip, core::warmLows},
    {"eq", "less-mud", L::fxpEqLessMud, L::fxpEqLessMudTip, core::lessMud},
    {"eq", "presence-boost", L::fxpEqPresence, L::fxpEqPresenceTip, core::presenceBoost},
    {"compressor", "vocal-levelling", L::fxpCompVocal, L::fxpCompVocalTip, core::vocalLevelling},
    {"compressor", "drum-punch", L::fxpCompPunch, L::fxpCompPunchTip, core::drumPunch},
    {"compressor", "bus-glue", L::fxpCompGlue, L::fxpCompGlueTip, core::busGlue},
    {"compressor", "parallel-smash", L::fxpCompSmash, L::fxpCompSmashTip, core::parallelSmash},
    {"reverb", "small-room", L::fxpReverbRoom, L::fxpReverbRoomTip, core::smallRoom},
    {"reverb", "vocal-plate", L::fxpReverbPlate, L::fxpReverbPlateTip, core::vocalPlate},
    {"reverb", "large-hall", L::fxpReverbHall, L::fxpReverbHallTip, core::largeHall},
    {"reverb", "dark-wash", L::fxpReverbDarkWash, L::fxpReverbDarkWashTip, core::darkWash},
    {"delay", "slapback", L::fxpDelaySlapback, L::fxpDelaySlapbackTip, core::slapback},
    {"delay", "eighth-ping-pong", L::fxpDelayPingPong, L::fxpDelayPingPongTip, core::eighthPingPong},
    {"delay", "dotted-eighth", L::fxpDelayDotted, L::fxpDelayDottedTip, core::dottedEighth},
    {"delay", "dark-quarter", L::fxpDelayDarkQuarter, L::fxpDelayDarkQuarterTip, core::darkQuarter},
}};
} // namespace alien::stock_presets

#pragma once
// INST-08 item B, dynamics: limiter, gate, transient, de-esser, multiband, drum bus and soft clipper.
// The values are first drafts that nobody has judged by ear.
#include "StockPresetTypes.h"

namespace alien::stock_presets {
namespace dynamics {
inline constexpr Value safetyCeiling[]{{"ceiling", -1}, {"release", 100}, {"truePeak", 1}};
inline constexpr Value loudMaster[]{{"gain", 6}, {"ceiling", -1}, {"release", 120}, {"truePeak", 1}};
inline constexpr Value peakCatcher[]{{"ceiling", -3}, {"release", 40}};
inline constexpr Value drumTightener[]{{"threshold", -30}, {"range", -40}, {"attack", 0.1f}, {"hold", 30}, {"release", 90}};
inline constexpr Value vocalFloor[]{{"threshold", -48}, {"range", -18}, {"attack", 2}, {"hold", 150}, {"release", 250}};
inline constexpr Value sidechainChop[]{{"threshold", -30}, {"range", -80}, {"attack", 0.5f}, {"hold", 10}, {"release", 40}};
inline constexpr Value moreAttack[]{{"attack", 5}};
inline constexpr Value lessRoom[]{{"sustain", -6}, {"output", 1}};
inline constexpr Value fatDrums[]{{"attack", 3}, {"sustain", 4}, {"output", -2}};
inline constexpr Value deEssGentle[]{{"frequency", 6000}, {"threshold", -24}, {"reduction", 4}};
inline constexpr Value deEssStrong[]{{"frequency", 5500}, {"threshold", -32}, {"reduction", 10}};
inline constexpr Value gentleMaster[]{{"lowThreshold", -18}, {"midThreshold", -20}, {"highThreshold", -22}, {"ratio", 1.8f}, {"attack", 30}, {"release", 200}, {"output", 1}};
inline constexpr Value tameLows[]{{"lowThreshold", -28}, {"midThreshold", -6}, {"highThreshold", -6}, {"ratio", 4}, {"attack", 20}, {"release", 150}};
inline constexpr Value brightControl[]{{"lowThreshold", -6}, {"midThreshold", -10}, {"highThreshold", -32}, {"ratio", 3}, {"attack", 3}, {"release", 80}};
inline constexpr Value punchyKit[]{{"drive", 6}, {"crunch", 0.25f}, {"threshold", -14}, {"ratio", 4}, {"attack", 20}, {"release", 90}, {"transients", 0.45f}, {"boomHz", 70}, {"boomDb", 2}, {"output", -2}};
inline constexpr Value crunchyKit[]{{"drive", 14}, {"crunch", 0.8f}, {"threshold", -18}, {"ratio", 5}, {"attack", 5}, {"release", 70}, {"output", -6}};
inline constexpr Value bigLowEnd[]{{"drive", 5}, {"crunch", 0.2f}, {"threshold", -12}, {"ratio", 3}, {"attack", 25}, {"release", 120}, {"boomHz", 55}, {"boomDb", 7}, {"output", -4}};
inline constexpr Value masterShave[]{{"drive", 2}, {"ceiling", -0.5f}};
inline constexpr Value drumClip[]{{"drive", 9}, {"ceiling", -3}, {"output", -1}};
} // namespace dynamics

inline constexpr std::array<Preset, 19> dynamicsPresets{{
    {"limiter", "safety-ceiling", locale::Id::fxpLimiterSafety, locale::Id::fxpLimiterSafetyTip, dynamics::safetyCeiling},
    {"limiter", "loud-master", locale::Id::fxpLimiterLoud, locale::Id::fxpLimiterLoudTip, dynamics::loudMaster},
    {"limiter", "track-peak-catcher", locale::Id::fxpLimiterCatcher, locale::Id::fxpLimiterCatcherTip, dynamics::peakCatcher},
    {"gate", "drum-tightener", locale::Id::fxpGateDrums, locale::Id::fxpGateDrumsTip, dynamics::drumTightener},
    {"gate", "vocal-noise-floor", locale::Id::fxpGateVocal, locale::Id::fxpGateVocalTip, dynamics::vocalFloor},
    {"gate", "sidechain-chop", locale::Id::fxpGateChop, locale::Id::fxpGateChopTip, dynamics::sidechainChop},
    {"transient", "more-attack", locale::Id::fxpTransientAttack, locale::Id::fxpTransientAttackTip, dynamics::moreAttack},
    {"transient", "less-room", locale::Id::fxpTransientLessRoom, locale::Id::fxpTransientLessRoomTip, dynamics::lessRoom},
    {"transient", "fat-drums", locale::Id::fxpTransientFat, locale::Id::fxpTransientFatTip, dynamics::fatDrums},
    {"deesser", "gentle", locale::Id::fxpDeEsserGentle, locale::Id::fxpDeEsserGentleTip, dynamics::deEssGentle},
    {"deesser", "strong", locale::Id::fxpDeEsserStrong, locale::Id::fxpDeEsserStrongTip, dynamics::deEssStrong},
    {"multiband", "gentle-master", locale::Id::fxpMultibandMaster, locale::Id::fxpMultibandMasterTip, dynamics::gentleMaster},
    {"multiband", "tame-lows", locale::Id::fxpMultibandLows, locale::Id::fxpMultibandLowsTip, dynamics::tameLows},
    {"multiband", "bright-control", locale::Id::fxpMultibandBright, locale::Id::fxpMultibandBrightTip, dynamics::brightControl},
    {"drumbus", "punchy-kit", locale::Id::fxpDrumBusPunchy, locale::Id::fxpDrumBusPunchyTip, dynamics::punchyKit},
    {"drumbus", "crunchy", locale::Id::fxpDrumBusCrunchy, locale::Id::fxpDrumBusCrunchyTip, dynamics::crunchyKit},
    {"drumbus", "big-low-end", locale::Id::fxpDrumBusLowEnd, locale::Id::fxpDrumBusLowEndTip, dynamics::bigLowEnd},
    {"softclip", "master-shave", locale::Id::fxpSoftClipShave, locale::Id::fxpSoftClipShaveTip, dynamics::masterShave},
    {"softclip", "drum-clip", locale::Id::fxpSoftClipDrums, locale::Id::fxpSoftClipDrumsTip, dynamics::drumClip},
}};
} // namespace alien::stock_presets

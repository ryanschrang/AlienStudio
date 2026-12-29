#pragma once
// INST-08 item D, colour and space: filter, saturator, overdrive, cabinet, bit crusher, vinyl, imager, echo, grain delay and beat repeat.
// The values are first drafts that nobody has judged by ear.
#include "StockPresetTypes.h"

namespace alien::stock_presets {
namespace colour {
// character and cab are the positions in the effect's own lists. interval: 1 is 1/16, 2 is 1/8, 3 is 1/8 triplet.
inline constexpr Value telephone[]{{"mode", 2}, {"cutoff", 1500}, {"resonance", 1.1f}};
inline constexpr Value nextRoom[]{{"mode", 0}, {"slope", 1}, {"cutoff", 450}, {"resonance", 0.7f}};
inline constexpr Value rumbleCut[]{{"mode", 1}, {"slope", 1}, {"cutoff", 80}, {"resonance", 0.7f}};
inline constexpr Value gentleWarmth[]{{"drive", 4}, {"character", 1}, {"tone", 12000}, {"mix", 0.6f}, {"output", -1}};
inline constexpr Value tapeGlue[]{{"drive", 8}, {"character", 0}, {"tone", 9000}, {"output", -3}};
inline constexpr Value hardDrive[]{{"drive", 22}, {"character", 2}, {"tone", 8000}, {"output", -9}};
inline constexpr Value edgeOfBreakup[]{{"drive", 8}, {"tone", 7000}, {"dynamics", 0.7f}, {"output", -2}};
inline constexpr Value crunch[]{{"drive", 18}, {"tone", 5500}, {"dynamics", 0.4f}, {"output", -6}};
inline constexpr Value fullDrive[]{{"drive", 32}, {"tone", 4500}, {"dynamics", 0.15f}, {"output", -10}};
inline constexpr Value cleanCombo[]{{"drive", 6}, {"character", 0}, {"cab", 0}, {"tone", 0.6f}};
inline constexpr Value crunchStack[]{{"drive", 20}, {"character", 1}, {"cab", 2}, {"tone", 0.55f}, {"output", -4}};
inline constexpr Value hotLead[]{{"drive", 30}, {"character", 2}, {"cab", 1}, {"tone", 0.65f}, {"output", -7}};
inline constexpr Value twelveBit[]{{"bits", 12}, {"reduction", 2}, {"mix", 1}};
inline constexpr Value eightBit[]{{"bits", 8}, {"reduction", 5}, {"mix", 1}};
inline constexpr Value loFiBlend[]{{"bits", 7}, {"reduction", 8}, {"mix", 0.35f}};
inline constexpr Value oldRecord[]{{"wow", 0.25f}, {"flutter", 0.15f}, {"noise", 0.3f}, {"mix", 0.6f}};
inline constexpr Value warped[]{{"wow", 0.85f}, {"flutter", 0.45f}, {"noise", 0.12f}, {"mix", 0.8f}};
inline constexpr Value mono[]{{"width", 0}};
inline constexpr Value slightlyWider[]{{"width", 1.25f}};
inline constexpr Value extraWide[]{{"width", 1.7f}, {"output", -1}};
inline constexpr Value tapeEcho[]{{"time", 320}, {"feedback", 0.4f}, {"hpHz", 150}, {"lpHz", 4500}, {"modRate", 0.8f}, {"modDepth", 0.25f}, {"spread", 0.3f}, {"mix", 0.3f}};
inline constexpr Value dubEcho[]{{"time", 480}, {"feedback", 0.68f}, {"hpHz", 300}, {"lpHz", 2500}, {"modRate", 0.3f}, {"modDepth", 0.2f}, {"spread", 0.5f}, {"mix", 0.35f}};
inline constexpr Value wideWobble[]{{"time", 260}, {"feedback", 0.45f}, {"hpHz", 120}, {"lpHz", 8000}, {"modRate", 2.2f}, {"modDepth", 0.6f}, {"spread", 1}, {"mix", 0.3f}};
inline constexpr Value shimmer[]{{"size", 90}, {"pitch", 12}, {"density", 0.8f}, {"mix", 0.3f}};
inline constexpr Value cloud[]{{"size", 140}, {"pitch", 0}, {"density", 1}, {"mix", 0.45f}};
inline constexpr Value octaveDown[]{{"size", 80}, {"pitch", -12}, {"density", 0.7f}, {"mix", 0.4f}};
inline constexpr Value eighthFill[]{{"interval", 2}, {"gate", 0.8f}, {"variation", 0}, {"mix", 0.6f}};
inline constexpr Value stutter[]{{"interval", 1}, {"gate", 0.6f}, {"variation", 0}, {"mix", 0.7f}};
inline constexpr Value glitch[]{{"interval", 3}, {"gate", 0.5f}, {"variation", 0.75f}, {"mix", 0.5f}};
} // namespace colour

inline constexpr std::array<Preset, 29> colourPresets{{
    {"filter", "telephone", locale::Id::fxpFilterPhone, locale::Id::fxpFilterPhoneTip, colour::telephone},
    {"filter", "muffled-next-room", locale::Id::fxpFilterNextRoom, locale::Id::fxpFilterNextRoomTip, colour::nextRoom},
    {"filter", "low-cut-rumble", locale::Id::fxpFilterRumble, locale::Id::fxpFilterRumbleTip, colour::rumbleCut},
    {"saturator", "gentle-warmth", locale::Id::fxpSaturatorWarmth, locale::Id::fxpSaturatorWarmthTip, colour::gentleWarmth},
    {"saturator", "tape-style-glue", locale::Id::fxpSaturatorTape, locale::Id::fxpSaturatorTapeTip, colour::tapeGlue},
    {"saturator", "hard-drive", locale::Id::fxpSaturatorHard, locale::Id::fxpSaturatorHardTip, colour::hardDrive},
    {"overdrive", "edge-of-breakup", locale::Id::fxpOverdriveEdge, locale::Id::fxpOverdriveEdgeTip, colour::edgeOfBreakup},
    {"overdrive", "crunch", locale::Id::fxpOverdriveCrunch, locale::Id::fxpOverdriveCrunchTip, colour::crunch},
    {"overdrive", "full-drive", locale::Id::fxpOverdriveFull, locale::Id::fxpOverdriveFullTip, colour::fullDrive},
    {"cabinet", "clean-combo", locale::Id::fxpCabinetClean, locale::Id::fxpCabinetCleanTip, colour::cleanCombo},
    {"cabinet", "crunch-stack", locale::Id::fxpCabinetStack, locale::Id::fxpCabinetStackTip, colour::crunchStack},
    {"cabinet", "hot-lead", locale::Id::fxpCabinetLead, locale::Id::fxpCabinetLeadTip, colour::hotLead},
    {"bitcrusher", "12-bit-sampler", locale::Id::fxpCrusherTwelve, locale::Id::fxpCrusherTwelveTip, colour::twelveBit},
    {"bitcrusher", "8-bit-game", locale::Id::fxpCrusherEight, locale::Id::fxpCrusherEightTip, colour::eightBit},
    {"bitcrusher", "lo-fi-blend", locale::Id::fxpCrusherLoFi, locale::Id::fxpCrusherLoFiTip, colour::loFiBlend},
    {"vinyl", "old-record", locale::Id::fxpVinylOld, locale::Id::fxpVinylOldTip, colour::oldRecord},
    {"vinyl", "warped", locale::Id::fxpVinylWarped, locale::Id::fxpVinylWarpedTip, colour::warped},
    {"imager", "mono", locale::Id::fxpImagerMono, locale::Id::fxpImagerMonoTip, colour::mono},
    {"imager", "slightly-wider", locale::Id::fxpImagerWider, locale::Id::fxpImagerWiderTip, colour::slightlyWider},
    {"imager", "extra-wide", locale::Id::fxpImagerExtra, locale::Id::fxpImagerExtraTip, colour::extraWide},
    {"echo", "tape-style", locale::Id::fxpEchoTape, locale::Id::fxpEchoTapeTip, colour::tapeEcho},
    {"echo", "dub", locale::Id::fxpEchoDub, locale::Id::fxpEchoDubTip, colour::dubEcho},
    {"echo", "wide-wobble", locale::Id::fxpEchoWobble, locale::Id::fxpEchoWobbleTip, colour::wideWobble},
    {"graindelay", "shimmer", locale::Id::fxpGrainShimmer, locale::Id::fxpGrainShimmerTip, colour::shimmer},
    {"graindelay", "cloud", locale::Id::fxpGrainCloud, locale::Id::fxpGrainCloudTip, colour::cloud},
    {"graindelay", "octave-down", locale::Id::fxpGrainOctave, locale::Id::fxpGrainOctaveTip, colour::octaveDown},
    {"beatrepeat", "eighth-fill", locale::Id::fxpBeatRepeatFill, locale::Id::fxpBeatRepeatFillTip, colour::eighthFill},
    {"beatrepeat", "sixteenth-stutter", locale::Id::fxpBeatRepeatStutter, locale::Id::fxpBeatRepeatStutterTip, colour::stutter},
    {"beatrepeat", "occasional-glitch", locale::Id::fxpBeatRepeatGlitch, locale::Id::fxpBeatRepeatGlitchTip, colour::glitch},
}};
} // namespace alien::stock_presets

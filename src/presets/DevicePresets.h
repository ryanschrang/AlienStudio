#pragma once
// The factory presets of the new stock effects (docs/NEW_DEVICES_PLAN.md). The values are first drafts that nobody has
// judged by ear.
#include "StockPresetTypes.h"

namespace alien::stock_presets {
namespace device {
inline constexpr Value leyHarp[]{{"ring", 1.2f}, {"brightness", 0.85f}, {"mix", 0.3f}};
inline constexpr Value leyTemple[]{{"ring", 6}, {"brightness", 0.25f}, {"lowNote", 36}, {"span", 2}, {"mix", 0.35f}};
// tuning: 0 project scale, 1 octaves, 2 fifths
inline constexpr Value leyFifth[]{{"ring", 3}, {"brightness", 0.55f}, {"tuning", 2}, {"mix", 0.35f}};
inline constexpr Value leyFrost[]{{"brightness", 0.95f}, {"lowNote", 60}, {"drift", 0.6f}, {"mix", 0.3f}};
// sync: 0 free, 1 1 bar, 2 2 bars, 3 4 bars, 4 8 bars
inline constexpr Value vortexLift[]{{"sync", 4}, {"mix", 0.6f}};
inline constexpr Value vortexFall[]{{"direction", 1}, {"sync", 3}, {"spiral", 0.5f}, {"mix", 0.6f}};
inline constexpr Value vortexOrbit[]{{"shape", 1}, {"sync", 0}, {"speed", 0.02f}, {"focus", 0.3f}};
inline constexpr Value vortexSpin[]{{"sync", 0}, {"speed", 1.2f}, {"focus", 0.55f}, {"stereo", 0.8f}};
// length: 0 1/8, 1 1/4, 2 1/2, 3 1 bar, 4 2 bars
inline constexpr Value premonitionBreath[]{{"length", 2}, {"duck", 0.5f}, {"mix", 0.4f}};
inline constexpr Value premonitionSnare[]{{"length", 1}, {"swell", 0.9f}, {"duck", 0}, {"mix", 0.45f}};
inline constexpr Value premonitionTides[]{{"length", 4}, {"feedback", 0.4f}, {"swell", 0.3f}, {"tone", 0.6f}};
inline constexpr Value premonitionStar[]{{"length", 3}, {"octave", 0.6f}, {"mix", 0.4f}};
// voice: 0 off, then -8 to +8 scale steps, so 9 is no step
inline constexpr Value doppelTwin[]{{"voice1", 11}, {"mix", 0.4f}};
inline constexpr Value doppelChoir[]{{"voice1", 11}, {"voice2", 13}, {"voice3", 2}, {"spread", 1}, {"drift", 0.35f}, {"mix", 0.5f}};
inline constexpr Value doppelUnder[]{{"voice1", 2}, {"voice2", 5}, {"tone", 0.25f}, {"spread", 0.3f}};
inline constexpr Value doppelFlicker[]{{"voice1", 11}, {"voice2", 9}, {"drift", 0.9f}, {"lag", 0.8f}, {"glide", 90}};
// shift: 0 -12, 1 none, 2 +7, 3 +12
inline constexpr Value afterglowSunset[]{{"blur", 0.7f}, {"tilt", 0.35f}, {"mix", 0.5f}};
inline constexpr Value afterglowVapour[]{{"blur", 0.9f}, {"shimmer", 0.6f}, {"mix", 0.35f}};
inline constexpr Value afterglowCathedral[]{{"shift", 3}, {"tilt", 0.8f}, {"width", 1}, {"shimmer", 0.45f}};
inline constexpr Value afterglowHangar[]{{"shift", 0}, {"tilt", 0.2f}, {"melt", 0.35f}, {"blur", 0.75f}};
} // namespace device

using DL = locale::Id;
inline constexpr std::array<Preset, 20> devicePresets{{
    {"leylines", "harp-behind-the-drums", DL::leyHarp, DL::leyHarpTip, device::leyHarp},
    {"leylines", "temple-floor", DL::leyTemple, DL::leyTempleTip, device::leyTemple},
    {"leylines", "fifth-gate", DL::leyFifth, DL::leyFifthTip, device::leyFifth},
    {"leylines", "frost-strings", DL::leyFrost, DL::leyFrostTip, device::leyFrost},
    {"vortex", "endless-lift", DL::vortexLift, DL::vortexLiftTip, device::vortexLift},
    {"vortex", "falling-in", DL::vortexFall, DL::vortexFallTip, device::vortexFall},
    {"vortex", "slow-orbit", DL::vortexOrbit, DL::vortexOrbitTip, device::vortexOrbit},
    {"vortex", "saucer-spin", DL::vortexSpin, DL::vortexSpinTip, device::vortexSpin},
    {"premonition", "breath-before", DL::premonitionBreath, DL::premonitionBreathTip, device::premonitionBreath},
    {"premonition", "snare-omen", DL::premonitionSnare, DL::premonitionSnareTip, device::premonitionSnare},
    {"premonition", "tides", DL::premonitionTides, DL::premonitionTidesTip, device::premonitionTides},
    {"premonition", "star-echo", DL::premonitionStar, DL::premonitionStarTip, device::premonitionStar},
    {"doppelganger", "twin-from-elsewhere", DL::doppelTwin, DL::doppelTwinTip, device::doppelTwin},
    {"doppelganger", "ghost-choir", DL::doppelChoir, DL::doppelChoirTip, device::doppelChoir},
    {"doppelganger", "under-the-floor", DL::doppelUnder, DL::doppelUnderTip, device::doppelUnder},
    {"doppelganger", "flicker", DL::doppelFlicker, DL::doppelFlickerTip, device::doppelFlicker},
    {"afterglow", "hold-the-sunset", DL::afterglowSunset, DL::afterglowSunsetTip, device::afterglowSunset},
    {"afterglow", "vapour-trail", DL::afterglowVapour, DL::afterglowVapourTip, device::afterglowVapour},
    {"afterglow", "ice-cathedral", DL::afterglowCathedral, DL::afterglowCathedralTip, device::afterglowCathedral},
    {"afterglow", "low-hum-from-the-hangar", DL::afterglowHangar, DL::afterglowHangarTip, device::afterglowHangar},
}};
} // namespace alien::stock_presets

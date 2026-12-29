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
} // namespace device

using DL = locale::Id;
inline constexpr std::array<Preset, 4> devicePresets{{
    {"leylines", "harp-behind-the-drums", DL::leyHarp, DL::leyHarpTip, device::leyHarp},
    {"leylines", "temple-floor", DL::leyTemple, DL::leyTempleTip, device::leyTemple},
    {"leylines", "fifth-gate", DL::leyFifth, DL::leyFifthTip, device::leyFifth},
    {"leylines", "frost-strings", DL::leyFrost, DL::leyFrostTip, device::leyFrost},
}};
} // namespace alien::stock_presets

#pragma once
// The factory presets of the new stock instruments (docs/NEW_DEVICES_PLAN.md). The values are first drafts that nobody
// has judged by ear.
#include "StockPresetTypes.h"

namespace alien::stock_presets {
namespace instrument {
inline constexpr Value whistlerUpper[]{{"glide", 140}, {"static", 0.3f}, {"space", 0.45f}, {"release", 600}};
inline constexpr Value whistlerSaucer[]{{"glide", 450}, {"vibratoRate", 6}, {"vibratoDepth", 0.8f}, {"colour", 0.2f}, {"space", 0.35f}};
inline constexpr Value whistlerClean[]{{"glide", 40}, {"static", 0}, {"colour", 0}, {"vibratoDepth", 0.1f}, {"space", 0}};
inline constexpr Value whistlerLost[]{{"fall", 7}, {"static", 0.85f}, {"colour", 0.45f}, {"attack", 120}, {"space", 0.6f}};
} // namespace instrument

using IL = locale::Id;
inline constexpr std::array<Preset, 4> instrumentPresets{{
    {"whistler", "upper-atmosphere", IL::whistlerUpper, IL::whistlerUpperTip, instrument::whistlerUpper},
    {"whistler", "saucer-theme", IL::whistlerSaucer, IL::whistlerSaucerTip, instrument::whistlerSaucer},
    {"whistler", "clean-signal", IL::whistlerClean, IL::whistlerCleanTip, instrument::whistlerClean},
    {"whistler", "lost-transmission", IL::whistlerLost, IL::whistlerLostTip, instrument::whistlerLost},
}};
} // namespace alien::stock_presets

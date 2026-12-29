#pragma once
#include "StockPresetTypes.h"

// INST-08 item B, dynamics: limiter, gate, transient, de-esser, multiband, drum bus, soft clipper.
// Empty until that item lands. Every name and tooltip is already in UiLocale.h: add one Preset per line below
// (see CorePresets.h) and change the array size. Nothing else needs editing.
// effect id, preset id, locale::Id of the name (its tooltip is the same id plus "Tip"):
//   limiter     safety-ceiling       fxpLimiterSafety
//   limiter     loud-master          fxpLimiterLoud
//   limiter     track-peak-catcher   fxpLimiterCatcher
//   gate        drum-tightener       fxpGateDrums
//   gate        vocal-noise-floor    fxpGateVocal
//   gate        sidechain-chop       fxpGateChop
//   transient   more-attack          fxpTransientAttack
//   transient   less-room            fxpTransientLessRoom
//   transient   fat-drums            fxpTransientFat
//   deesser     gentle               fxpDeEsserGentle
//   deesser     strong               fxpDeEsserStrong
//   multiband   gentle-master        fxpMultibandMaster
//   multiband   tame-lows            fxpMultibandLows
//   multiband   bright-control       fxpMultibandBright
//   drumbus     punchy-kit           fxpDrumBusPunchy
//   drumbus     crunchy              fxpDrumBusCrunchy
//   drumbus     big-low-end          fxpDrumBusLowEnd
//   softclip    master-shave         fxpSoftClipShave
//   softclip    drum-clip            fxpSoftClipDrums
namespace alien::stock_presets {
inline constexpr std::array<Preset, 0> dynamicsPresets{};
} // namespace alien::stock_presets

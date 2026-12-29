#pragma once
#include "StockPresetTypes.h"

// INST-08 item C, modulation and pitch: chorus, phaser, flanger, auto pan, auto filter, ring modulator, frequency shifter.
// Empty until that item lands. Every name and tooltip is already in UiLocale.h: add one Preset per line below
// (see CorePresets.h) and change the array size. Nothing else needs editing.
// effect id, preset id, locale::Id of the name (its tooltip is the same id plus "Tip"):
//   chorus      subtle-widener       fxpChorusWidener
//   chorus      80s-synth            fxpChorusEighties
//   chorus      deep-swirl           fxpChorusSwirl
//   phaser      slow-sweep           fxpPhaserSlow
//   phaser      funk-guitar          fxpPhaserFunk
//   phaser      intense              fxpPhaserIntense
//   flanger     gentle               fxpFlangerGentle
//   flanger     jet                  fxpFlangerJet
//   autopan     slow-drift           fxpAutoPanDrift
//   autopan     tremolo              fxpAutoPanTremolo
//   autopan     fast-ping            fxpAutoPanPing
//   autofilter  slow-sweep           fxpAutoFilterSlow
//   autofilter  wobble               fxpAutoFilterWobble
//   autofilter  fast-rhythmic        fxpAutoFilterRhythm
//   ringmod     robot-voice          fxpRingModRobot
//   ringmod     metallic-bell        fxpRingModBell
//   freqshift   slight-detune        fxpFreqShiftDetune
//   freqshift   alien-voice          fxpFreqShiftAlien
namespace alien::stock_presets {
inline constexpr std::array<Preset, 0> modulationPresets{};
} // namespace alien::stock_presets

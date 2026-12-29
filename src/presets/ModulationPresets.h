#pragma once
// INST-08 item C, modulation and pitch: chorus, phaser, flanger, auto pan, auto filter, ring modulator and frequency shifter.
// The values are first drafts that nobody has judged by ear.
#include "StockPresetTypes.h"

namespace alien::stock_presets {
namespace modulation {
// shape: 0 sine, 1 triangle. filter mode: 0 low-pass, 1 high-pass, 2 band-pass; slope: 1 is 24 dB/oct.
inline constexpr Value subtleWidener[]{{"rate", 0.35f}, {"depth", 0.25f}, {"mix", 0.3f}};
inline constexpr Value eightiesSynth[]{{"rate", 0.9f}, {"depth", 0.6f}, {"mix", 0.5f}};
inline constexpr Value deepSwirl[]{{"rate", 0.25f}, {"depth", 0.95f}, {"mix", 0.5f}};
inline constexpr Value phaserSlow[]{{"rate", 0.12f}, {"depth", 0.8f}, {"feedback", 0.3f}, {"mix", 0.5f}};
inline constexpr Value phaserFunk[]{{"rate", 1.6f}, {"depth", 0.65f}, {"feedback", 0.45f}, {"mix", 0.5f}};
inline constexpr Value phaserIntense[]{{"rate", 0.6f}, {"depth", 1}, {"feedback", 0.75f}, {"mix", 0.5f}};
inline constexpr Value flangerGentle[]{{"rate", 0.15f}, {"depth", 0.45f}, {"feedback", 0.2f}, {"mix", 0.4f}};
inline constexpr Value flangerJet[]{{"rate", 0.1f}, {"depth", 0.95f}, {"feedback", 0.75f}, {"mix", 0.5f}};
inline constexpr Value panDrift[]{{"rate", 0.15f}, {"depth", 0.55f}, {"phase", 180}, {"shape", 0}};
inline constexpr Value tremolo[]{{"rate", 5}, {"depth", 0.6f}, {"phase", 0}, {"shape", 0}};
inline constexpr Value fastPing[]{{"rate", 6}, {"depth", 0.85f}, {"phase", 180}, {"shape", 1}};
inline constexpr Value filterSlow[]{{"mode", 0}, {"cutoff", 900}, {"resonance", 1.4f}, {"rate", 0.12f}, {"depth", 2.5f}, {"shape", 0}};
inline constexpr Value wobble[]{{"mode", 0}, {"slope", 1}, {"cutoff", 500}, {"resonance", 3}, {"rate", 3}, {"depth", 2}, {"shape", 0}};
inline constexpr Value fastRhythm[]{{"mode", 2}, {"cutoff", 1200}, {"resonance", 2.5f}, {"rate", 8}, {"depth", 1.5f}, {"shape", 1}, {"mix", 0.8f}};
inline constexpr Value robotVoice[]{{"frequency", 55}, {"width", 0.2f}, {"mix", 0.85f}};
inline constexpr Value metallicBell[]{{"frequency", 620}, {"fine", 7}, {"width", 1}, {"mix", 0.6f}};
inline constexpr Value slightDetune[]{{"fs_shift", 0}, {"fs_fine", 1.5f}, {"fs_spread", 1}, {"fs_mix", 0.5f}};
inline constexpr Value alienVoice[]{{"fs_shift", 140}, {"fs_spread", 0.3f}, {"fs_mix", 0.75f}};
} // namespace modulation

inline constexpr std::array<Preset, 18> modulationPresets{{
    {"chorus", "subtle-widener", locale::Id::fxpChorusWidener, locale::Id::fxpChorusWidenerTip, modulation::subtleWidener},
    {"chorus", "80s-synth", locale::Id::fxpChorusEighties, locale::Id::fxpChorusEightiesTip, modulation::eightiesSynth},
    {"chorus", "deep-swirl", locale::Id::fxpChorusSwirl, locale::Id::fxpChorusSwirlTip, modulation::deepSwirl},
    {"phaser", "slow-sweep", locale::Id::fxpPhaserSlow, locale::Id::fxpPhaserSlowTip, modulation::phaserSlow},
    {"phaser", "funk-guitar", locale::Id::fxpPhaserFunk, locale::Id::fxpPhaserFunkTip, modulation::phaserFunk},
    {"phaser", "intense", locale::Id::fxpPhaserIntense, locale::Id::fxpPhaserIntenseTip, modulation::phaserIntense},
    {"flanger", "gentle", locale::Id::fxpFlangerGentle, locale::Id::fxpFlangerGentleTip, modulation::flangerGentle},
    {"flanger", "jet", locale::Id::fxpFlangerJet, locale::Id::fxpFlangerJetTip, modulation::flangerJet},
    {"autopan", "slow-drift", locale::Id::fxpAutoPanDrift, locale::Id::fxpAutoPanDriftTip, modulation::panDrift},
    {"autopan", "tremolo", locale::Id::fxpAutoPanTremolo, locale::Id::fxpAutoPanTremoloTip, modulation::tremolo},
    {"autopan", "fast-ping", locale::Id::fxpAutoPanPing, locale::Id::fxpAutoPanPingTip, modulation::fastPing},
    {"autofilter", "slow-sweep", locale::Id::fxpAutoFilterSlow, locale::Id::fxpAutoFilterSlowTip, modulation::filterSlow},
    {"autofilter", "wobble", locale::Id::fxpAutoFilterWobble, locale::Id::fxpAutoFilterWobbleTip, modulation::wobble},
    {"autofilter", "fast-rhythmic", locale::Id::fxpAutoFilterRhythm, locale::Id::fxpAutoFilterRhythmTip, modulation::fastRhythm},
    {"ringmod", "robot-voice", locale::Id::fxpRingModRobot, locale::Id::fxpRingModRobotTip, modulation::robotVoice},
    {"ringmod", "metallic-bell", locale::Id::fxpRingModBell, locale::Id::fxpRingModBellTip, modulation::metallicBell},
    {"freqshift", "slight-detune", locale::Id::fxpFreqShiftDetune, locale::Id::fxpFreqShiftDetuneTip, modulation::slightDetune},
    {"freqshift", "alien-voice", locale::Id::fxpFreqShiftAlien, locale::Id::fxpFreqShiftAlienTip, modulation::alienVoice},
}};
} // namespace alien::stock_presets

#pragma once
// INST-08 item H: factory sound names as shown. The English name (SynthEngine.h, MidiFxPresets.h) stays the stored key.
#include "../MidiFxPresets.h"
#include "../SynthEngine.h"
#include "../UiLocale.h"

namespace alien::preset_names {
using L = locale::Id;
inline constexpr std::array<locale::Id, presetNames.size()> synth{{
    L::synNameLeadSaw, L::synNameBassSquare, L::synNamePluckSine, L::synNameSubBass, L::synNameAcidBass,
    L::synNameSoftPad, L::synNameStrings, L::synNameBrass, L::synNameSquareLead, L::synNameOrgan,
    L::synNameElectricKeys, L::synNameBell, L::synNameFMElectricPiano, L::synNameFMBell, L::synNameFMBass,
    L::synNameWTSweepPad, L::synNameWTDigitalLead, L::synNameWTGrowlBass, L::synNameMarimba,
    L::synNameVibraphone, L::synNameStruckGlass, L::synNameHandDrum, L::synNameDrumKick, L::synNameDrumSnare,
    L::synNameDrumClosedHat, L::synNameDrumOpenHat, L::synNameDrumClap, L::synNameDrumTom,
    L::synNameAdditiveOrgan, L::synNameAdditiveGlassPad, L::synNameAdditiveBrightKeys,
    L::synNameAdditiveHollowLead, L::synNameNylonGuitar, L::synNameHarp, L::synNamePluckedBass,
    L::synNameBowedCello, L::synNameMPEBreathPad, L::synNameMPEFMVoice, L::synNameMPEBowedSwell,
    L::synNameMPEPressLead, L::synNameMPEMorphPad, L::synNameMPESlideKeys, L::synNameMPEDualLead,
    L::synNameLayerWideSaw, L::synNameStringPiano, L::synNameStiffWire, L::synNameDrumRim,
    L::synNameDrumCowbell, L::synNameConcertPiano, L::synNameMPEBowedViolin, L::synNamePWMLead,
    L::synNamePWMBass, L::synNamePWMPad, L::synNameUnisonLead, L::synNameUnisonBass, L::synNameUnisonPad,
    L::synNameEDMSupersawLead, L::synNameEDMPluck, L::synNameFutureBassChords, L::synNameTranceGatePad,
    L::synNameReeseBass, L::synName808Bass, L::synNameDeepHouseBass, L::synNameDonkBass, L::synNamePopKeys,
    L::synNamePopSynthBrass, L::synNameBigRoomKick, L::synNameTrap808Kick, L::synNameEDMClap,
    L::synNameTrapHat, L::synNameFM6TinePiano, L::synNameFM6TowerBell, L::synNameFM6SlapBass,
    L::synNameFM6DrawbarOrgan, L::synNameFM4Brass,
}};
inline constexpr std::array<locale::Id, 8> midiFx{{
    L::mfxNameMajorTriad, L::mfxNameMinor7thStabs, L::mfxNameOctaveDoubler, L::mfxNameUpArpeggio116,
    L::mfxNameChordArpeggio2Octaves, L::mfxNameKeepInCMinor, L::mfxNameStaccato, L::mfxNameLooseAndHuman,
}};

// Both indexes must be in range.
inline juce::String synthName(int preset) { return locale::tr(synth[static_cast<std::size_t>(preset)]); }
inline juce::String midiFxName(int factory) { return locale::tr(midiFx[static_cast<std::size_t>(factory)]); }
} // namespace alien::preset_names

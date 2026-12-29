#pragma once
// The factory drum kits: Starter Pack one-shots laid out on pads 1 to 16. Pads 1 to 4 are kick, snare, closed hat
// and open hat (not in the percussion kit), so the hat choke pair on pads 3 and 4 keeps working. An empty entry
// clears its pad. Loading a kit is one command batch, so one Undo step (ProjectController::loadDrumKit).
#include "UiLocale.h"
#include <juce_core/juce_core.h>
#include <array>

namespace alien::drum_kits {

inline constexpr int padCount = 16;

struct Kit {
    locale::Id name;
    std::array<const char*, padCount> pads;   // paths under the pack's Drums folder; null = an empty pad
};

inline constexpr std::array<Kit, 5> kits{{
    {locale::Id::drumKitAcoustic, {"Kicks/Kick", "Snares/Snare", "Hats/Hat Closed", "Hats/Hat Open", "Hats/Hat Pedal",
        "Toms/Tom High", "Toms/Tom Low", "Cymbals/Crash", "Cymbals/Ride"}},
    {locale::Id::drumKitEdm, {"Kicks/Big Room Kick", "Snares/EDM Snare", "Hats/EDM Hat Closed", "Hats/EDM Hat Open",
        "Claps/EDM Clap", "Percussion/EDM Shaker", "Cymbals/Crash"}},
    {locale::Id::drumKitTrap, {"Kicks/Trap Kick", "Snares/Trap Snare", "Hats/Trap Hat", nullptr, "Kicks/808 Kick",
        "Claps/Finger Snap"}},
    {locale::Id::drumKitPopHouse, {"Kicks/Pop Kick", "Snares/Pop Snare", "Hats/Hat Closed Soft", "Hats/Hat Half Open",
        "Kicks/House Kick", "Claps/Tight Clap"}},
    {locale::Id::drumKitPercussion, {"Percussion/Conga", "Percussion/Tumba", "Percussion/Bongo High", "Percussion/Bongo Low",
        "Percussion/Agogo High", "Percussion/Agogo Low", "Percussion/Shaker", "Percussion/Tambourine",
        "Percussion/Cowbell", "Percussion/Claves"}},
}};

// The kit's file for a pad, under the pack at `root`; an empty File where the pad is left clear.
inline juce::File padFile(const Kit& kit, int pad, const juce::File& root) {
    const auto* path = kit.pads[static_cast<std::size_t>(pad)];
    return path == nullptr ? juce::File{} : root.getChildFile("Drums").getChildFile(juce::String(path) + ".wav");
}

// Whether every sample of the kit is there; a missing pack or file refuses the whole kit.
inline bool available(const Kit& kit, const juce::File& root) {
    for (int p = 0; p < padCount; ++p)
        if (const auto file = padFile(kit, p, root); file != juce::File{} && !file.existsAsFile()) return false;
    return true;
}

} // namespace alien::drum_kits

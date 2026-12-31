#pragma once
#include "DrumKits.h"

// INST-08 (item I): the factory kits name real Starter Pack files, load as one Undo step and refuse without the pack.
static void drumKitTests() {
    const auto pack = juce::File(__FILE__).getParentDirectory().getSiblingFile("content").getChildFile("Starter Pack");
    for (const auto& kit : alien::drum_kits::kits) require(alien::drum_kits::available(kit, pack), "every kit sample ships with the pack");

    ToneEngine engine; alien::ProjectController c(engine); alien::command::routeDrumPadEdits(c);
    const auto wait = [&c] {
        for (int i = 0; i < 800 && c.isBusy(); ++i) pump(10);
        require(!c.isBusy(), "kit load completes");
    };
    c.loadDrumKit(0, 0, pack.getSiblingFile("no such pack")); wait();
    require(c.document().tracks[0].drumPaths[0].isEmpty(), "a missing pack changes nothing");
    c.loadDrumKit(0, 0, pack); wait();
    const auto acoustic = c.document().tracks[0].drumPaths;
    require(juce::File(acoustic[0]).getFileName() == "Kick.wav" && juce::File(acoustic[8]).getFileName() == "Ride.wav"
        && acoustic[9].isEmpty() && c.document().tracks[0].drumAssets[0] != nullptr, "the kit fills its pads");
    c.loadDrumKit(2, 0, pack); wait();
    require(juce::File(c.document().tracks[0].drumPaths[0]).getFileName() == "Trap Kick.wav"
        && c.document().tracks[0].drumPaths[3].isEmpty() && c.document().tracks[0].drumPaths[8].isEmpty(), "a smaller kit clears the rest");
    c.undo();
    require(c.document().tracks[0].drumPaths == acoustic, "one Undo restores the previous kit");
}

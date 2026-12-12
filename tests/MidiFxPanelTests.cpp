// MIDI FX rack panel: edits become whole-chain commands, the rows follow the document, and a numbers-only change
// keeps the same controls.
#include "MidiFxPanel.h"
#include <iostream>

namespace {
int failures = 0;
void check(bool ok, const char* what) { if (!ok) { ++failures; std::cerr << "FAIL: " << what << '\n'; } }
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    using namespace alien;
    MidiFxPanel panel;
    panel.setSize(700, 300);

    int calls = 0, lastTrack = -1;
    midifx::ChainSettings last;
    std::array<midifx::ChainSettings, midiFxTracks> doc{};
    panel.onChainChanged = [&](int track, const midifx::ChainSettings& chain) {
        ++calls; lastTrack = track; last = chain;
        doc[static_cast<std::size_t>(track)] = chain;   // the document accepts it ...
        panel.setChains(doc);                           // ... and the panel is told
    };

    check(panel.rowCount() == 0, "starts empty");
    check(panel.addEffect(midifx::Kind::chord) && panel.rowCount() == 1, "adding shows a row");
    check(lastTrack == 0 && last.count == 1 && last.devices[0].kind == midifx::Kind::chord, "add sends the chain for track 1");
    panel.addEffect(midifx::Kind::arpeggiator);
    panel.addEffect(midifx::Kind::scale);
    check(panel.rowCount() == 3, "three rows");
    check(panel.moveEffect(2, 0) && last.devices[0].kind == midifx::Kind::scale && last.devices[2].kind == midifx::Kind::arpeggiator,
          "moving reorders the chain");
    check(!panel.moveEffect(0, 3), "moving past the end is refused");
    check(panel.setEnabled(1, false) && !last.devices[1].enabled && last.count == 3, "bypass keeps the device");
    const int before = calls;
    check(panel.setParam(1, 0, 5.0f) && last.devices[1].param[0] == 5.0f, "a number is set");
    check(calls == before + 1, "one edit is one command");
    check(panel.setParam(1, 0, 99.0f) && last.devices[1].param[0] == 10.0f && last.valid(),
          "an out-of-range number is brought into range, never sent invalid");
    check(!panel.setParam(1, 3, 1.0f), "a parameter the device lacks is refused");
    check(!panel.setParam(7, 0, 1.0f), "a missing device is refused");
    check(panel.removeEffect(0) && panel.rowCount() == 2 && last.count == 2, "removing drops the row");

    panel.showTrack(3);
    check(panel.rowCount() == 0 && panel.shownTrack() == 3, "another track has its own chain");
    panel.addEffect(midifx::Kind::pitch);
    check(lastTrack == 3 && doc[0].count == 2 && doc[3].count == 1, "edits go to the shown track only");
    check(panel.addEffect(midifx::Kind::noteEcho) && panel.setParam(1, 3, -7.0f) && last.devices[1].param[3] == -7.0f
          && last.devices[1].param[0] == 3.0f && last.valid(), "Note Echo shows and edits all four of its numbers");
    check(panel.removeEffect(1) && doc[3].count == 1, "and goes again");

    // The document changes under the panel (undo): rows follow.
    panel.showTrack(0);
    auto undone = doc;
    undone[0] = midifx::ChainSettings{};
    panel.setChains(undone);
    check(panel.rowCount() == 0, "undo clears the rows");

    for (int i = 0; i < midifx::maxDevices; ++i) check(panel.addEffect(midifx::Kind::velocity), "fill");
    check(!panel.addEffect(midifx::Kind::velocity), "a ninth device is refused");
    check(panel.idealHeight() > 0, "has a height");

    check(midiFxParamText(midifx::info(midifx::Kind::chord).param[0], 1) == "Minor", "labelled choice reads as its name");
    check(midiFxParamText(midifx::info(midifx::Kind::pitch).param[0], -7) == "-7", "plain number reads as a number");

    // Presets: built in, saved in a folder, loaded onto any track with fresh ids, and bad ones refused.
    for (const auto& factory : midifx_presets::factoryPresets())
        check(!factory.chain.empty() && factory.chain.valid(), "every built-in preset is a valid chain");
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-fx-presets", "", false);
    panel.setPresetFolder(folder);
    panel.showTrack(5);
    panel.addEffect(midifx::Kind::chord);
    panel.addEffect(midifx::Kind::pitch);
    const auto original = panel.chain(5);
    check(!panel.savePreset(""), "a preset needs a name");
    check(!panel.savePreset("NUL"), "a reserved device name is refused");
    check(panel.savePreset("My: chain"), "a chain is saved as a preset");
    const auto saved = midifx_presets::list(folder);
    check(saved.size() == 1 && saved[0].name == "My_ chain" && saved[0].file.existsAsFile(), "the preset is a file in the folder, named safely");
    panel.showTrack(6);
    check(!panel.savePreset("Empty"), "an empty chain is not saved");
    check(panel.applyPreset(saved[0]) && panel.chain(6).count == 2 && panel.chain(6).devices[0].kind == midifx::Kind::chord
          && panel.chain(6).devices[1].kind == midifx::Kind::pitch && panel.chain(6).devices[1].param == original.devices[1].param,
          "loading puts the saved chain on another track");
    check(panel.chain(5) == original, "the track it came from is unchanged");
    // Loading onto a track that has a chain: the new devices share no id with the old ones.
    const auto oldChain = panel.chain(6);
    check(panel.applyPreset({"Major triad", {}, 0}) && panel.chain(6).count == 1
          && panel.chain(6).indexOfId(oldChain.devices[0].id) < 0 && panel.chain(6).indexOfId(oldChain.devices[1].id) < 0,
          "a loaded preset's devices get ids the old chain's lanes cannot follow");
    check(panel.chain(6).valid(), "the loaded chain is valid");
    // A bad file leaves the chain alone.
    const auto junk = folder.getChildFile("junk.midifxpreset");
    check(junk.replaceWithText("{\"format\":\"alien-midi-fx-preset\",\"version\":1,\"devices\":[{\"kind\":\"nope\"}]}"), "write a bad preset");
    const auto keep = panel.chain(6);
    check(!panel.applyPreset({"junk", junk, -1}) && panel.chain(6) == keep, "an invalid preset is refused and changes nothing");
    check(junk.replaceWithText("not json") && !panel.applyPreset({"junk", junk, -1}) && panel.chain(6) == keep, "a file that is not a preset is refused");
    check(!panel.applyPreset({"gone", folder.getChildFile("gone.midifxpreset"), -1}) && panel.chain(6) == keep, "a missing preset is refused");
    check(panel.deletePreset(saved[0]) && midifx_presets::list(folder).size() == 1, "a saved preset can be deleted");
    folder.deleteRecursively();

    // Commit to clip: the button asks the owner to commit the shown track, once.
    {
        int asked = -1, times = 0;
        check(!panel.commitShown(), "with nobody listening the commit button does nothing");
        panel.onCommitToClip = [&](int t) { asked = t; ++times; };
        panel.showTrack(3);
        check(panel.commitShown() && asked == 3 && times == 1, "the commit button names the shown track");
        panel.onCommitToClip = {};
    }

    if (failures == 0) std::cout << "MidiFxPanelTests passed\n";
    return failures == 0 ? 0 : 1;
}

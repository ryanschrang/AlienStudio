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

    if (failures == 0) std::cout << "MidiFxPanelTests passed\n";
    return failures == 0 ? 0 : 1;
}

// REQ-40: the chord pads window: its pads name the chords of the key, and presses and number keys reach the engine.
#include "ChordPadsPanel.h"
#include "CircleOfFifths.h"
#include <cstdlib>
#include <iostream>
#include <set>
#include <utility>
#include <vector>

using namespace alien;

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    chord_pads::State state;
    ProjectMusicalScale project{true, 7, ScaleType::major};
    std::vector<std::pair<int, float>> sent;
    std::set<int> down;
    chord_pads::State last;
    {
        chord_pads::Panel::Host host;
        host.project = [&] { return project; };
        host.changed = [&](const chord_pads::State& s) { last = s; };
        host.pad = [&](int note, float velocity) { sent.push_back({note, velocity}); };
        host.keyDown = [&](int code) { return down.count(code) != 0; };
        chord_pads::Panel panel(host, state);
        require(panel.padText(0).startsWith("G\n") && panel.padText(1).startsWith("Am\n") && panel.padText(4).startsWith("D\n"),
                "the pads name the chords of the project key");
        panel.press(0, true);
        panel.press(0, true);
        panel.press(0, false);
        require(sent.size() == 2 && sent[0].first == 67 && sent[0].second > 0.0f && sent[1] == std::make_pair(67, 0.0f), "one press, one release");
        sent.clear();
        down.insert('3');
        panel.keyStateChanged(true);
        down.clear();
        panel.keyStateChanged(false);
        require(sent.size() == 2 && sent[0].first == 71 && sent[1].second == 0.0f, "key 3 holds the third pad");
        sent.clear();
        panel.press(1, true);
        project = {true, 0, ScaleType::naturalMinor};
        panel.refresh();
        require(sent.size() == 2 && sent[1].second == 0.0f && panel.padText(0).startsWith("Cm\n"), "a new key releases the pads and renames them");
        state.sevenths = true;
        panel.refresh();
        require(panel.padText(0).startsWith("Cm7\n"), "sevenths");
        state.keys = true;
    }
    require(!state.keys && !last.keys, "closing the window turns one-key chords off");
    require(chord_pads::scaleFor({13, false, false, true, 0, 0}, {}) == ProjectMusicalScale({true, 0, ScaleType::naturalMinor}), "a chosen minor key");
    {   // REQ-34: the circle of fifths lights the key's chords and names the one clicked.
        CircleOfFifths circle({true, 0, ScaleType::major});
        require(circle.isHome(0, false) && circle.inKey(1, false) && circle.inKey(0, true) && !circle.inKey(3, false), "C major's chords are lit");
        int index = -1; bool minor = true;
        require(circle.chordAt({150.0f, 20.0f}, index, minor) && index == 0 && !minor, "the top outer wedge is C");
        require(circle.chordAt({150.0f, 70.0f}, index, minor) && minor && CircleOfFifths::rootAt(index, minor) == 9, "inside it, A minor");
        require(!circle.chordAt({150.0f, 150.0f}, index, minor), "the middle is nothing");
    }
    std::cout << "PASS: chord pads window\n";
    return 0;
}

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
    {   // REQ-44: pads of one's own, saved as a bank and moved into another key.
        const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienChordBanks", "", false);
        chord_pads::State own;
        std::vector<std::pair<int, float>> played;
        ProjectMusicalScale key{true, 0, ScaleType::major};
        chord_pads::Panel::Host host;
        host.project = [&] { return key; };
        host.changed = [](const chord_pads::State&) {};
        host.pad = [&](int note, float velocity) { played.push_back({note, velocity}); };
        host.bankFolder = folder;
        chord_pads::Panel panel(host, own);
        panel.setPadChord(1, 10, ChordType::dominant9);
        require(own.bank && panel.padText(1).startsWith("A#9\n") && panel.padText(0).startsWith("C\n"),
                "one pad changes; the rest keep the chords of the key");
        panel.press(1, true);
        panel.press(1, false);
        require(played.size() == 2 && played[0].first == 1 && played[1] == std::make_pair(1, 0.0f), "a bank's pad sends its number");
        require(panel.saveCurrentBank() && music::savedChordBanks(folder).size() == 1, "the bank is a file");
        const auto file = music::savedChordBanks(folder)[0];
        panel.useKeyChords();
        require(!own.bank && panel.padText(1).startsWith("Dm\n"), "back to the chords of the key");
        key = {true, 2, ScaleType::major};
        panel.refresh();
        require(panel.loadBank(file) && panel.padText(0).startsWith("D\n") && panel.padText(1).startsWith("C9\n"),
                "a saved bank moves into the project's key");
        const auto broken = folder.getChildFile("broken.alienbank");
        broken.replaceWithText("{\"format\":\"alien-chord-bank\",\"version\":1,\"chords\":[]}");
        require(!panel.loadBank(broken) && panel.padText(1).startsWith("C9\n"), "a bad file changes nothing");
        folder.deleteRecursively();
    }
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

// UISCALE-08: the coordinators split out of MainComponent.h.
//
// Each coordinator is built here from the parts it names (the project controller, the engine, a panel) and a
// Host of plain callbacks, with no main window, audio device or file dialog. The tests drive the part of the
// main timer each one took over and the actions it answers, and check what it asks of its host.
#include "coordinators/PadBankCoordinator.h"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

using namespace alien;

namespace {

// A project and an engine that no audio device runs.
struct Rig {
    std::unique_ptr<ToneEngine> engine = std::make_unique<ToneEngine>();
    ProjectController controller{*engine};
    Rig() {
        engine->prepare(48000);
        controller.pushDocumentToEngine();
        controller.markAsNewBaseline();
    }
};

void padBank() {
    Rig rig;
    MidiPadBank pads;
    PadBankCoordinator bank(pads, rig.controller, *rig.engine);
    std::vector<int> routed;
    std::vector<juce::String> told;
    int launched = 0;
    bank.host.projectBusy = [] { return false; };
    bank.host.status = [&](const juce::String& text) { told.push_back(text); };
    bank.host.clipState = [](int, int) { return launchpad_x::ClipState::empty; };
    bank.host.launchSessionClip = [&](int, int) { ++launched; };
    bank.host.routeDrums = [&](int track) { routed.push_back(track); };
    bank.host.hitDrum = [](int, int) {};
    bank.host.connectMpk = bank.host.connectMpd218 = bank.host.connectFlkey = [] { return juce::String(); };

    require(!bank.windowOpen(), "the Pad Bank window is not made until it is asked for");
    bank.tick();
    require(bank.firstScene() == rig.controller.document().selectedScene, "a new project puts the first pad on the selected scene");
    require(routed.empty(), "pads that are off leave live MIDI where it was");

    pads.setMode(MidiPadBank::Mode::drums);
    bank.tick();
    require(routed.size() == 1 && routed.front() == rig.controller.document().selectedTrack,
            "drum pads send live MIDI to the selected track's drums");
    bank.tick();
    require(routed.size() == 1, "the drum route is set once per track, not on every timer tick");
    require(launched == 0 && told.empty(), "nothing is launched or reported while no pad is played");
    bank.closeWindows();
}

}  // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    padBank();
    std::cout << "CoordinatorTests: all passed\n";
    return 0;
}

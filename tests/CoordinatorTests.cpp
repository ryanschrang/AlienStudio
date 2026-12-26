// UISCALE-08: the coordinators split out of MainComponent.h.
//
// Each coordinator is built here from the parts it names (the project controller, the engine, a panel) and a
// Host of plain callbacks, with no main window, audio device or file dialog. The tests drive the part of the
// main timer each one took over and the actions it answers, and check what it asks of its host.
#include "coordinators/MacroCoordinator.h"
#include "coordinators/MasteringCoordinator.h"
#include "coordinators/MidiLearnCoordinator.h"
#include "coordinators/PadBankCoordinator.h"
#include "coordinators/PluginLibraryCoordinator.h"
#include "coordinators/RackPresetCoordinator.h"
#include <cmath>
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

void macros() {
    Rig rig;
    PluginPanel panel;
    PluginHost pluginHost(*rig.engine->plugins);
    MacroCoordinator macro(rig.controller, pluginHost, panel);
    bool busy = false;
    std::vector<bool> applied;
    int refreshed = 0;
    macro.host.projectBusy = [&] { return busy; };
    macro.host.pluginTarget = [] { return 0; };
    macro.host.pluginRackAddress = [] { return std::pair<RackStage, int>{RackStage::track, 0}; };
    macro.host.applyMacros = [&](bool all) { applied.push_back(all); };
    macro.host.refreshPlugins = [&] { ++refreshed; };
    macro.host.status = [](const juce::String&) {};
    const auto value = [&](int index) {
        return sidechain_edit::rackOf(rig.controller.document(), RackStage::track, 0)->macros[static_cast<std::size_t>(index)].value;
    };

    const float start = value(2);
    busy = true;
    macro.setMacro(2, 0.75, {});
    require(value(2) == start && applied.empty(), "a macro knob does nothing while the project is busy");

    busy = false;
    macro.setMacro(2, 0.75, {});
    require(std::abs(value(2) - 0.75f) < 1.0e-6f, "turning a macro knob sets the macro in the project");
    require(applied.size() == 1 && !applied.front(), "the running plug-ins are sent the changed macro only");
    require(refreshed == 0, "an accepted knob move does not rebuild the Plugins page");

    macro.setMacro(2, 4.0, {});
    require(std::abs(value(2) - 0.75f) < 1.0e-6f, "a value outside 0 to 1 is refused");
    require(refreshed == 1, "a refused knob move puts the page back");

    rig.controller.undo();
    require(value(2) == start, "one Undo takes the knob move back");
    require(!macro.channelMacrosOpen(), "no channel macro window was opened");
}

void midiLearn() {
    Rig rig;
    MidiLearnCoordinator learn(rig.controller, rig.engine->controllerMappings);
    const auto boundBefore = rig.controller.document().controllerMappings.size();
    int othersCancelled = 0;
    std::vector<bool> shown;
    juce::String status;
    learn.host.cancelOtherLearns = [&] { ++othersCancelled; };
    learn.host.lastTouchedParameter = [] { return std::optional<std::pair<automation::ParameterTarget, juce::String>>(); };
    learn.host.showHoverMap = [&](bool on) { shown.push_back(on); };
    learn.host.hoverStatus = [&](const juce::String& text) { status = text; };

    learn.setHoverMap(true);
    require(learn.hoverMapEnabled() && shown.size() == 1 && shown.back() && status.isNotEmpty(),
            "hover-to-map turns on in the Mixer with a line saying what to do");
    require(othersCancelled == 1, "turning hover-to-map on stops the other learns");

    learn.armPluginMidiLearn(7);
    require(!learn.hoverMapEnabled() && !shown.back() && status.isEmpty(), "arming a plug-in's Learn turns hover-to-map off");
    require(othersCancelled == 2, "arming a plug-in's Learn stops the other learns");
    require(learn.pluginLearnArmedFor(7) && !learn.pluginLearnArmedFor(8), "the Learn is armed for that plug-in only");
    require(learn.pluginMidiLearnStatus(7).startsWith("Touch a control"), "an armed Learn asks for a control to be touched");
    require(learn.pluginMidiLearnStatus(8).isEmpty(), "another plug-in's window shows nothing");
    learn.tick();
    require(learn.pluginLearnArmed(), "a timer tick with nothing learned leaves the Learn armed");

    learn.cancelPluginMidiLearn();
    require(!learn.pluginLearnArmed() && learn.pluginMidiLearnStatus(7) == "Learn cancelled", "cancelling says so in the plug-in's window");
    require(learn.pluginMappingOfLastTouched(7) == nullptr, "no parameter was touched, so there is no link to clear");
    require(rig.controller.document().controllerMappings.size() == boundBefore, "nothing was bound");
}

// A folder of its own for the files a coordinator keeps, removed when the test ends.
struct ScratchFolder {
    juce::File folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("AlienCoordinatorTests", {}, false);
    ScratchFolder() { folder.createDirectory(); }
    ~ScratchFolder() { folder.deleteRecursively(); }
};

void pluginLibrary() {
    Rig rig;
    ScratchFolder scratch;
    PluginPanel panel;
    PluginHost pluginHost(*rig.engine->plugins);
    PluginLibraryCoordinator library(panel, pluginHost, rig.controller,
                                     {scratch.folder.getChildFile("Blocklist.xml"), scratch.folder.getChildFile("Library.xml")});
    int refreshed = 0, reloaded = 0;
    library.host.projectBusy = [] { return false; };
    library.host.refreshPlugins = [&] { ++refreshed; };
    library.host.reloadPlugins = [&] { ++reloaded; };

    require(!library.isScanning() && library.knownPlugins.getNumTypes() == 0, "the library starts empty and idle");
    require(library.projectPluginReferences().empty(), "a new project names no plug-in files");
    library.allowBlockedPlugin(-1);
    require(reloaded == 0, "with nothing blocked, allowing every plug-in reloads nothing");
    library.recheckBlockedPlugins();
    require(reloaded == 0, "without the safety check there is nothing to check again");

    const bool before = library.scansAtStartup();
    panel.setStartupScanEnabled(!before);
    library.handleScanCommand(ScanCommand::toggleStartupScan);
    require(library.scansAtStartup() == !before, "the Plugins page's startup-scan switch is kept by the library");

    library.handleScanCommand(ScanCommand::retryFailed);
    require(!library.isScanning(), "no plug-in has failed, so Retry starts no scan");
    require(refreshed == 0, "nothing changed the known list");
    library.shutdown();
}

void masteringTools() {
    Rig rig;
    PluginPanel panel;
    juce::ThreadPool pool{1};
    MasteringCoordinator master(*rig.engine, rig.controller, panel, pool);
    bool busy = false;
    int exports = 0, captured = 0, restored = 0;
    std::vector<juce::String> song;
    master.host.projectBusy = [&] { return busy; };
    master.host.exportForAnalysis = [&](const juce::File&) { ++exports; };
    master.host.capturePlugins = [&] { ++captured; };
    master.host.restorePlugins = [&] { ++restored; };
    master.host.songStatus = [&](const juce::String& text) { song.push_back(text); };
    master.host.deviceRate = [] { return 48000.0; };
    master.wire();

    master.showMasteringSettings();
    require(!master.referenceLoaded(), "a new project has no reference track");
    master.tickSpectrum();   // Master FX is not on screen: nothing is analysed

    auto next = rig.controller.document().mastering;
    next.level = reference::Match::asIs;
    require(master.commitMasteringSettings(next), "the mastering settings change as a command");
    require(rig.controller.document().mastering.level == reference::Match::asIs, "the project holds the new reference level");
    require(rig.controller.undo(), "the change is one Undo step");
    require(rig.controller.document().mastering.level == reference::Match::mix, "Undo puts the reference level back");
    master.showMasteringSettings();

    busy = true;
    master.analyseAndMaster();
    require(exports == 0, "the assistant does not start while the project is busy");
    busy = false;
    master.analyseAndMaster();
    require(exports == 1, "the assistant asks its host for the render it listens to");

    master.finishMasteringAnalysis(false, "disk full", std::nullopt, {});
    require(song.size() == 1 && song.back().contains("disk full"), "a failed analysis is told on the Song view too");
    master.finishMasteringAnalysis(true, {}, std::nullopt, {});
    require(song.size() == 2 && captured == 0 && restored == 0, "a silent Song adds no chain");
    require(!alien::mastering::hasAssistantChain(rig.controller.document()), "no mastering chain was added");
}

void rackPresets() {
    Rig rig;
    ScratchFolder scratch;
    PluginPanel panel;
    RackPresetCoordinator presets(rig.controller, panel);
    bool busy = false;
    int captured = 0, restored = 0, refreshed = 0, macrosSent = 0;
    presets.host.projectBusy = [&] { return busy; };
    presets.host.pluginTarget = [] { return 0; };
    presets.host.pluginRackAddress = [] { return std::pair<RackStage, int>{RackStage::track, 0}; };
    presets.host.capturePluginsForSave = presets.host.capturePlugins = [&] { ++captured; };
    presets.host.restorePlugins = [&] { ++restored; };
    presets.host.applyMacros = [&](bool) { ++macrosSent; };
    presets.host.refreshPlugins = [&] { ++refreshed; };

    require(!presets.plugStudioOpen(), "Plug Studio is not made until it is asked for");
    const bool couldUndo = rig.controller.canUndo();

    busy = true;
    require(presets.insertUserDevice({}).isNotEmpty(), "a busy project refuses a user device and says why");
    require(refreshed == 0 && captured == 0, "a refused device touches nothing");
    busy = false;

    const auto file = scratch.folder.getChildFile("not a preset.alienrack");
    file.replaceWithText("this is not a rack preset");
    presets.loadRackPreset(file);
    require(captured == 0 && restored == 0 && refreshed == 0 && macrosSent == 0, "a file that is not a preset changes nothing");
    require(rig.controller.canUndo() == couldUndo, "the project is as it was");

    require(presets.insertUserDevice({}).isNotEmpty(), "an empty device is refused with a reason");
    require(macrosSent == 0, "a refused device sends no macro values");
    require(rig.controller.canUndo() == couldUndo, "an empty device leaves the project as it was");
}

}  // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    padBank();
    macros();
    midiLearn();
    pluginLibrary();
    masteringTools();
    rackPresets();
    std::cout << "CoordinatorTests: all passed\n";
    return 0;
}

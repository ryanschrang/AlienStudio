// What the custom-painted editors tell a screen reader (UISCALE-03): the shared AccessibleCanvas helper, then the
// Arrangement timeline, the piano roll, the channel rack grid and the step note grid. Each must have a role, a
// name and a value that follows its selection, cursor or focused row, and must not announce a moving playhead.
// No window or screen reader is needed: the handler is made the way JUCE makes it and read directly.
#include "CommandEngine.h"
#include "PlaceSongClipFixture.h"
#include "AccessibleCanvas.h"
#include "ChannelRackView.h"
#include "PianoRollEditor.h"
#include "StepSequencerView.h"
#include "TimelineView.h"
#include <cstdlib>
#include <iostream>
#include <memory>

using namespace alien;

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

// What a screen reader is given for `component`: its handler, made as JUCE makes it.
struct Seen {
    std::unique_ptr<juce::AccessibilityHandler> handler;
    explicit Seen(juce::Component& component) : handler(component.createAccessibilityHandler()) {
        require(handler != nullptr, "the editor makes an accessibility handler");
    }
    juce::String value() const {
        auto* v = handler->getValueInterface();
        require(v != nullptr, "the handler has a value");
        return v->getCurrentValueAsString();
    }
};

// The checks every editor must pass before its own.
static void requireNamed(juce::Component& component, ui::AccessibleCanvas& canvas, const char* title) {
    Seen seen(component);
    require(seen.handler->getRole() == juce::AccessibilityRole::group, "the editor is a group");
    require(seen.handler->getTitle() == title, "the editor has its name");
    require(seen.handler->getHelp().isNotEmpty(), "the editor has help text");
    require(!seen.handler->isIgnored(), "the editor is not hidden from screen readers");
    require(seen.handler->getValueInterface() != nullptr && seen.handler->getValueInterface()->isReadOnly(), "the value is read-only");
    require(seen.value().isNotEmpty() && seen.value() == canvas.accessibleValue(), "the value is the editor's summary");
}

// ---- the shared helper -----------------------------------------------------------------------------------
struct Probe final : juce::Component, ui::AccessibleCanvas {
    int selected{};
    int playhead{-1};
    Probe() { describeCanvas(*this, "Probe", "Help for the probe."); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return makeCanvasHandler(*this); }
    juce::String accessibleSummary() const override { return ui::spokenCount(selected, "note", "notes") + " selected"; }
    juce::String accessibleTransientDetail() const override { return playhead >= 0 ? "Playing step " + juce::String(playhead + 1) : juce::String(); }
    void select(int count) { selected = count; summaryMayHaveChanged(*this); }
    void touch() { summaryMayHaveChanged(*this); }
    void rename(const juce::String& title, juce::AccessibilityRole role) { describeCanvas(*this, title, {}, role); }
};

static void helperChecks() {
    require(ui::spokenNumber(5.0) == "5" && ui::spokenNumber(5.5) == "5.5" && ui::spokenNumber(5.25) == "5.25", "whole numbers are spoken without decimals");
    require(ui::spokenNumber(4.999999) == "5" && ui::spokenNumber(std::nan("")) == "0", "numbers are rounded, and a bad one is zero");
    require(ui::spokenCount(0, "clip", "clips") == "no clips" && ui::spokenCount(1, "clip", "clips") == "1 clip"
            && ui::spokenCount(3, "clip", "clips") == "3 clips", "a count is spoken with its noun");

    Probe probe;
    requireNamed(probe, probe, "Probe");
    require(probe.getHelpText() == "Help for the probe." && probe.canvasRole() == juce::AccessibilityRole::group, "the helper names the component");
    Seen seen(probe);
    require(seen.value() == "no notes selected", "the value is the summary");
    require(probe.summaryAnnouncements() == 0, "nothing is announced before anything changes");
    probe.touch();
    require(probe.summaryAnnouncements() == 1, "the first summary is announced once");
    probe.touch(); probe.touch();
    require(probe.summaryAnnouncements() == 1, "an unchanged summary is not announced again");
    probe.select(3);
    require(probe.summaryAnnouncements() == 2 && seen.value() == "3 notes selected", "a changed summary is announced and read");
    probe.playhead = 4;
    probe.touch();
    require(probe.summaryAnnouncements() == 2, "the transient detail alone is never announced");
    require(seen.value() == "3 notes selected. Playing step 5", "but it is read with the value");
    // An empty help keeps the help there was; the role can be chosen.
    probe.rename("Renamed", juce::AccessibilityRole::table);
    require(probe.getTitle() == "Renamed" && probe.getHelpText() == "Help for the probe.", "an empty help keeps the old help");
    require(Seen(probe).handler->getRole() == juce::AccessibilityRole::table, "the role is the one asked for");
}

// ---- the four editors --------------------------------------------------------------------------------------
static void timelineChecks() {
    auto engine = std::make_unique<ToneEngine>();
    ProjectController controller{*engine};
    engine->prepare(48000);
    engine->patternMode.store(2); engine->bpm.store(120); engine->setActiveTracks(4);
    controller.pushDocumentToEngine();
    auto view = std::make_unique<TimelineView>(controller);
    view->setSize(1200, 640);
    auto& c = view->timelineCanvas();
    requireNamed(c, c, "Arrangement timeline");

    PianoRollPattern notes; notes.loopSteps = 16; notes.add(60, 0, 1);
    require(test::setNotes(controller, 0, 0, notes), "write a clip");
    std::uint32_t clip = 0;
    require(test::placeSongClip(controller, 0, 0, 0, &clip) && clip != 0, "place the clip");
    view->refresh();

    Seen seen(c);
    const auto before = seen.value();
    require(before.contains("no clips selected") && before.contains("bar 1.1"), "it starts with nothing selected at bar 1");
    const int announced = c.summaryAnnouncements();
    c.setSelection({clip});
    require(seen.value() != before && seen.value().contains("1 clip selected"), "selecting a clip changes the value");
    require(c.summaryAnnouncements() == announced + 1, "and is announced once");
    c.setCursor(timeline::ticksPerBar * 4, false);
    require(seen.value().contains("bar 5.1") && c.summaryAnnouncements() == announced + 2, "moving the edit cursor is read and announced");
    const auto row = seen.value();
    c.setFocusRow(1);
    require(seen.value() != row && c.summaryAnnouncements() == announced + 3, "focusing another row is read and announced");
    c.clearSelection();
    require(seen.value().contains("no clips selected"), "clearing the selection is read");

    const int quiet = c.summaryAnnouncements();
    const auto still = c.accessibleSummary();
    for (int i = 0; i < 8; ++i) c.setPlayhead(timeline::ticksPerBar * 2 + i * 240);
    require(c.summaryAnnouncements() == quiet && c.accessibleSummary() == still, "a moving playhead is not announced");
    require(seen.value().contains("Playing at bar 3"), "the playhead is still read with the value");
    c.setPlayhead(-1);
    require(!seen.value().contains("Playing"), "and is not read when stopped");
}

static void pianoRollChecks() {
    auto editor = std::make_unique<PianoRollEditor>();
    editor->setSize(900, 520);
    requireNamed(*editor, *editor, "Piano roll");
    Seen seen(*editor);
    require(seen.value().startsWith("No notes"), "an empty clip says so");

    PianoRollPattern p; p.loopSteps = 16;
    const auto c = p.add(60, 0, 4), e = p.add(64, 4, 4);
    p.add(67, 8, 4);
    editor->setPattern(p);
    const auto none = seen.value();
    require(none.contains("0 of 3 notes selected"), "it counts the notes and the selected ones");
    const int announced = editor->summaryAnnouncements();
    const std::uint32_t one[]{e};
    editor->setSelection(one);
    require(seen.value() != none && seen.value().contains("1 of 3 notes selected") && seen.value().contains("at step 5"),
            "selecting a note changes the value and names where it is");
    require(editor->summaryAnnouncements() == announced + 1, "and is announced once");
    const std::uint32_t two[]{c, e};
    editor->setSelection(two);
    require(seen.value().contains("2 of 3 notes selected") && editor->summaryAnnouncements() == announced + 2, "a larger selection is read and announced");
    editor->setSelection(two);
    require(editor->summaryAnnouncements() == announced + 2, "the same selection again is not announced");
    editor->setInsertionStep(8.0);
    require(seen.value().contains("edit cursor at step 9") && editor->summaryAnnouncements() == announced + 3, "moving the edit cursor is read and announced");

    const int quiet = editor->summaryAnnouncements();
    for (int i = 0; i < 8; ++i) editor->setPlayheadStep(2.0 + i * 0.25);
    require(editor->summaryAnnouncements() == quiet, "a moving playhead is not announced");
    require(seen.value().contains("Playing step 4"), "the playhead is still read with the value");
}

static void channelRackChecks() {
    auto engine = std::make_unique<ToneEngine>();
    ProjectController controller{*engine};
    engine->prepare(48000);
    controller.pushDocumentToEngine();
    auto view = std::make_unique<ChannelRackView>(controller);
    view->setSize(1180, 640);
    view->refresh();
    auto& grid = view->rackGrid();
    require(controller.channelRack().channelCount >= 2, "the new project has at least two channels");
    requireNamed(grid, grid, "Channel rack grid");

    Seen seen(grid);
    const auto stepOn = [&] {
        const auto& rack = controller.channelRack();
        return rack.pattern(rack.selectedPattern).steps[0][0].on;
    };
    grid.selectChannel(0);
    const auto first = seen.value();
    const bool wasOn = stepOn();
    require(first.contains("step 1") && first.endsWith(wasOn ? "on" : "off"), "it names the channel, the cursor step and whether it is on");
    const int announced = grid.summaryAnnouncements();
    grid.selectChannel(1);
    require(seen.value() != first && grid.summaryAnnouncements() == announced + 1, "selecting another channel changes the value and is announced once");
    grid.extendSelection(0);
    require(seen.value().contains("2 channels selected") && grid.summaryAnnouncements() == announced + 2, "a multi-channel selection is read and announced");
    grid.selectChannel(0);
    require(seen.value() == first, "back on the first channel it reads as before");
    require(test::run(controller, {command::SetRackStep{controller.channelRack().selectedPattern, 0, 0, !wasOn}}, "Toggle step"), "toggle a step");
    grid.refresh();
    require(stepOn() != wasOn && seen.value() != first && seen.value().endsWith(wasOn ? "off" : "on"), "a step toggled under the cursor is read");

    const int quiet = grid.summaryAnnouncements();
    for (int i = 0; i < 8; ++i) grid.setPlayhead(i);
    require(grid.summaryAnnouncements() == quiet, "a moving playhead is not announced");
    require(seen.value().contains("Playing step 8"), "the playhead is still read with the value");
}

static void stepNoteGridChecks() {
    auto engine = std::make_unique<ToneEngine>();
    ProjectController controller{*engine};
    engine->prepare(48000);
    controller.pushDocumentToEngine();
    auto view = std::make_unique<StepSequencerView>(controller);
    view->setSize(1180, 640);
    view->refresh();
    auto& grid = view->noteGrid();
    requireNamed(grid, grid, "Step note grid");

    Seen seen(grid);
    const auto start = seen.value();
    const int step = grid.cursorStep();
    const int announced = grid.summaryAnnouncements();
    require(grid.keyPressed(juce::KeyPress(step < StepNoteGrid::stepCount - 1 ? juce::KeyPress::rightKey : juce::KeyPress::leftKey)), "an arrow moves the cursor");
    require(grid.cursorStep() != step && seen.value() != start, "moving the cursor changes the value");
    require(seen.value().startsWith("Step " + juce::String(grid.cursorStep() + 1) + ", "), "the value names the cursor's step");
    require(grid.summaryAnnouncements() == announced + 1, "and is announced once");
    const auto row = seen.value();
    require(grid.keyPressed(juce::KeyPress(juce::KeyPress::pageUpKey)), "Page Up moves the cursor an octave");
    require(seen.value() != row && grid.summaryAnnouncements() == announced + 2, "moving to another pitch is read and announced");

    const int quiet = grid.summaryAnnouncements();
    for (int i = 0; i < 8; ++i) grid.setPlayhead(i);
    require(grid.summaryAnnouncements() == quiet, "a moving playhead is not announced");
    require(seen.value().contains("Playing step 8"), "the playhead is still read with the value");
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    helperChecks();
    timelineChecks();
    pianoRollChecks();
    channelRackChecks();
    stepNoteGridChecks();
    std::cout << "Accessible canvas tests passed\n";
    return 0;
}

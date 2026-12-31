// Step entry driven through its real mouse and key handlers: drawing, erasing, pitch and velocity drags, the
// velocity lane, key snapping, the keyboard cursor, Undo and audition, over the project's step loop and over a
// clip in the clip editor (REQ-38). No audio device or window is needed. Pass a folder as the first argument to
// also write a screenshot of the page there.
#include "NoteEditorView.h"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <utility>
#include <vector>

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

using namespace alien;

static const juce::ModifierKeys leftButton(juce::ModifierKeys::leftButtonModifier);
static const juce::ModifierKeys rightButton(juce::ModifierKeys::rightButtonModifier);
static const juce::ModifierKeys shiftDrag(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
static const juce::ModifierKeys altDrag(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);

static juce::MouseEvent mouse(juce::Component& c, juce::Point<int> p, juce::ModifierKeys mods, bool dragged = false) {
    const auto now = juce::Time::getCurrentTime();
    const auto pf = p.toFloat();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pf, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, pf, now, 1, dragged);
}

struct Rig {
    std::unique_ptr<ToneEngine> engine = std::make_unique<ToneEngine>();
    ProjectController controller{*engine};
    StepSequencerView view{controller};
    StepNoteGrid& grid{view.noteGrid()};
    std::vector<std::pair<int, float>> heard;

    Rig() {
        engine->prepare(48000);
        controller.pushDocumentToEngine();
        for (const int s : {0, 4, 8, 12}) require(controller.setStepOn(s, true), "the loop an older project holds");
        controller.markAsNewBaseline();
        view.setSize(1180, 640);
        view.refresh();
        grid.onAudition = [this](int pitch, float velocity) { heard.emplace_back(pitch, velocity); };
    }
    const StepSequence& steps() const { return controller.document().steps; }
    bool on(int s) const { return steps().on[static_cast<std::size_t>(s)]; }
    int pitch(int s) const { return steps().pitch[static_cast<std::size_t>(s)]; }
    int velocity(int s) const { return steps().velocity[static_cast<std::size_t>(s)]; }
    juce::Point<int> cell(int s, int p) const { return grid.cellBounds(s, p).getCentre(); }
    void stroke(juce::Point<int> from, std::initializer_list<juce::Point<int>> via, juce::ModifierKeys mods = leftButton) {
        grid.mouseDown(mouse(grid, from, mods));
        auto last = from;
        for (const auto& p : via) { grid.mouseDrag(mouse(grid, p, mods, true)); last = p; }
        grid.mouseUp(mouse(grid, last, mods));
    }
    bool key(int code, int mods = 0) { return grid.keyPressed(juce::KeyPress(code, juce::ModifierKeys(mods), 0)); }
    int heldNotes() const {
        int held = 0;
        for (const auto& [p, v] : heard) held += v > 0.0f ? 1 : -1;
        return held;
    }
};

static void geometryChecks() {
    Rig rig;
    require(rig.grid.getWidth() > 900 && rig.grid.getHeight() > 400, "the grid fills the page");
    require(rig.grid.cellBounds(0, 57).getHeight() >= 12, "a note row is tall enough to hit");
    require(rig.grid.cellBounds(0, 57).getY() > rig.grid.cellBounds(0, 58).getY(), "higher notes are higher up");
    require(rig.grid.cellBounds(15, 57).getRight() <= rig.grid.getWidth(), "all 16 steps fit");
    require(rig.grid.velocityBounds(0).getY() > rig.grid.cellBounds(0, rig.grid.lowestPitch()).getBottom(), "the velocity lane is below the notes");
    require(rig.grid.getLocalBounds().contains(rig.cell(0, 57)), "the pattern's notes are in view when the page opens");
    for (const int wanted : {-20, 400}) {
        rig.grid.setLowestPitch(wanted);
        require(rig.grid.lowestPitch() >= 0 && rig.grid.lowestPitch() + rig.grid.visiblePitches() <= 128, "scrolling stays inside the MIDI range");
    }
}

static void drawAndEraseChecks() {
    Rig rig;
    const auto before = rig.controller.document();
    // A fast drag across the row skips cells; every step between still gets its note.
    rig.stroke(rig.cell(1, 60), {rig.cell(7, 66)});
    for (int s = 1; s <= 7; ++s) require(rig.on(s) && rig.pitch(s) == 59 + s, "a drag draws a line of notes without gaps");
    require(rig.engine->steps[3].load() && rig.engine->stepPitches[3].load() == 62, "the engine plays what was drawn");
    require(rig.controller.undo() && sameContent(before, rig.controller.document()), "a whole stroke is one Undo step");
    require(rig.heldNotes() == 0 && !rig.heard.empty(), "drawing auditions and releases every note");

    require(rig.on(0) && rig.pitch(0) == 57 && rig.on(4), "the loop's notes");
    rig.stroke(rig.cell(0, 57), {rig.cell(4, 57)});
    require(!rig.on(0) && !rig.on(4), "a press on a note erases, and the drag keeps erasing");
    require(rig.controller.undo() && rig.on(0) && rig.on(4), "erasing is one Undo step");

    rig.stroke(rig.cell(8, 66), {rig.cell(12, 50)}, rightButton);
    require(!rig.on(8) && !rig.on(12), "a right-drag erases whatever the row");

    rig.stroke(rig.cell(0, 64), {});
    require(rig.on(0) && rig.pitch(0) == 64, "a step holds one note: a new row moves it");
}

static void pitchAndVelocityDragChecks() {
    Rig rig;
    const int row = rig.grid.cellBounds(0, 57).getHeight();
    const auto start = rig.cell(0, 57);
    rig.stroke(start, {start.translated(0, -3 * row)}, shiftDrag);
    require(rig.on(0) && rig.pitch(0) == 60, "Shift-drag up transposes the note");
    require(rig.controller.undo() && rig.pitch(0) == 57, "the transpose is one Undo step");

    const int was = rig.velocity(0);
    rig.stroke(start, {start.translated(0, 20), start.translated(0, 40)}, altDrag);
    require(rig.velocity(0) == was - 40 && rig.pitch(0) == 57, "Alt-drag down lowers the velocity and leaves the pitch");
    require(rig.controller.undo() && rig.velocity(0) == was, "the velocity drag is one Undo step");

    const auto top = rig.grid.velocityBounds(0);
    const auto other = rig.grid.velocityBounds(4);
    rig.stroke({top.getCentreX(), top.getY()}, {{other.getCentreX(), other.getBottom()}});
    require(rig.velocity(0) == 127 && rig.velocity(4) == 1, "the lane draws velocities across steps");
    require(rig.velocity(1) == was && !rig.on(1), "steps that are off are left alone");
    rig.stroke(top.getCentre(), {}, rightButton);
    require(rig.velocity(0) == 102, "a right-click resets a velocity");
}

static void scaleChecks() {
    Rig rig;
    require(command::CommandEngine(rig.controller).execute(command::SetProjectScale{0, static_cast<int>(ScaleType::major)}).changed, "set C major");
    rig.view.refresh();
    rig.stroke(rig.cell(1, 61), {});
    require(rig.pitch(1) == 60, "with Snap to key on, C sharp lands on C");
    rig.grid.setSnap(false);
    rig.stroke(rig.cell(2, 61), {});
    require(rig.pitch(2) == 61, "with Snap to key off the grid is chromatic");
}

static void keyboardChecks() {
    Rig rig;
    require(rig.grid.cursorStep() == 0 && rig.grid.cursorPitch() == 57, "the cursor starts on the first note");
    require(rig.key(juce::KeyPress::rightKey) && rig.key(juce::KeyPress::upKey) && rig.grid.cursorStep() == 1 && rig.grid.cursorPitch() == 58, "arrows move the cursor");
    require(rig.key(juce::KeyPress::returnKey) && rig.on(1) && rig.pitch(1) == 58, "Enter adds a note");
    require(rig.key(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier) && rig.pitch(1) == 59 && rig.grid.cursorPitch() == 59, "Shift+Up raises it");
    require(rig.key(juce::KeyPress::returnKey) && !rig.on(1), "Enter again removes it");
    rig.key(juce::KeyPress::returnKey);
    require(rig.key(juce::KeyPress::deleteKey) && !rig.on(1), "Delete removes it");
    for (int i = 0; i < 40; ++i) rig.key(juce::KeyPress::leftKey);
    require(rig.grid.cursorStep() == 0, "the cursor stops at the first step");
    for (int i = 0; i < 200; ++i) rig.key(juce::KeyPress::upKey);
    require(rig.grid.cursorPitch() == 127 && rig.grid.lowestPitch() + rig.grid.visiblePitches() == 128, "the view follows the cursor");
    require(!rig.key('Z', juce::ModifierKeys::commandModifier) && !rig.key(juce::KeyPress::upKey, juce::ModifierKeys::commandModifier),
            "Ctrl shortcuts pass through");
}

static void busyAndKeyboardColumnChecks() {
    Rig rig;
    const auto before = rig.controller.document();
    rig.controller.setExternalBusy(true);
    rig.stroke(rig.cell(1, 60), {rig.cell(3, 60)});
    rig.key(juce::KeyPress::returnKey);
    rig.controller.setExternalBusy(false);
    require(sameContent(before, rig.controller.document()) && rig.heldNotes() == 0, "a busy project changes nothing and leaves no note held");

    rig.heard.clear();
    rig.stroke(rig.grid.keyBounds(60).getCentre(), {});
    require(rig.heard.size() == 2 && rig.heard[0].first == 60 && rig.heard[0].second > 0.0f && rig.heard[1].second == 0.0f
            && sameContent(before, rig.controller.document()), "a key on the keyboard plays its note and edits nothing");
}

// REQ-38: the clip editor's Steps mode edits the clip the piano roll shows.
struct ClipRig {
    std::unique_ptr<ToneEngine> engine = std::make_unique<ToneEngine>();
    ProjectController controller{*engine};
    PianoRollEditor roll;
    NoteEditorView view{controller, roll};
    StepNoteGrid& grid{view.stepView().noteGrid()};
    int edits{}, commits{};

    ClipRig() {
        engine->prepare(48000);
        controller.pushDocumentToEngine();
        controller.markAsNewBaseline();
        view.setSize(1180, 700);
        roll.onChange = [this] { ++edits; };
        roll.onEditCommitted = [this] { ++commits; };
        PianoRollPattern empty;
        empty.loopSteps = 40;
        roll.setPattern(empty);
        edits = 0;
    }
    juce::Point<int> cell(int s, int p) const { return grid.cellBounds(s, p).getCentre(); }
    void stroke(juce::Point<int> from, std::initializer_list<juce::Point<int>> via, juce::ModifierKeys mods = leftButton) {
        grid.mouseDown(mouse(grid, from, mods));
        auto last = from;
        for (const auto& p : via) { grid.mouseDrag(mouse(grid, p, mods, true)); last = p; }
        grid.mouseUp(mouse(grid, last, mods));
    }
    const std::vector<PianoRollNote>& notes() const { return roll.getPattern().notes; }
    const PianoRollNote* at(double start, int pitch) const {
        for (const auto& n : notes()) if (std::abs(n.startStep - start) < 1.0e-9 && n.pitch == pitch) return &n;
        return nullptr;
    }
};

static void newProjectChecks() {
    ClipRig rig;
    require(!rig.view.hasLoop() && !rig.view.showsSteps() && rig.roll.isVisible(), "a new project has no step loop and opens on Notes");
    rig.view.showSteps();
    require(rig.view.showsSteps() && !rig.view.editsLoop() && !rig.roll.isVisible() && rig.view.stepView().isVisible(), "Steps shows the clip as a step grid");
}

static void clipStepChecks() {
    ClipRig rig;
    rig.view.showSteps();
    rig.grid.setLowestPitch(52);
    rig.stroke(rig.cell(1, 60), {rig.cell(3, 62)});
    require(rig.notes().size() == 3 && rig.at(1, 60) && rig.at(2, 61) && rig.at(3, 62), "a drag writes the clip's notes");
    require(rig.commits == 1 && rig.edits > 0, "one stroke is one edit of the clip");
    require(rig.roll.canUndo(), "and the roll can undo it");

    rig.stroke(rig.cell(1, 64), {});
    require(rig.notes().size() == 3 && rig.at(1, 64) && !rig.at(1, 60), "drawing on a step with one note moves it");
    rig.stroke(rig.cell(1, 64), {});
    require(rig.notes().size() == 2 && !rig.at(1, 64), "pressing a note erases it");

    const int row = rig.grid.cellBounds(0, 61).getHeight();
    rig.stroke(rig.cell(2, 61), {rig.cell(2, 61).translated(0, -2 * row)}, shiftDrag);
    require(rig.at(2, 63) && !rig.at(2, 61), "Shift-drag transposes the clip's note");
    const float was = rig.at(2, 63)->velocity;
    rig.stroke(rig.cell(2, 63), {rig.cell(2, 63).translated(0, 40)}, altDrag);
    require(rig.at(2, 63)->velocity < was, "Alt-drag lowers its velocity");

    rig.grid.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
    require(!rig.at(2, 63), "Delete erases the step under the cursor");

    rig.view.showBar(2);
    require(rig.view.shownBar() == 2 && rig.grid.getTooltip().isEmpty(), "the last bar is shown");
    rig.grid.setLowestPitch(52);
    rig.stroke(rig.cell(0, 60), {});
    require(rig.at(32, 60), "the third bar's first step is step 33 of the clip");
    const auto count = rig.notes().size();
    rig.stroke(rig.cell(12, 60), {});
    require(rig.notes().size() == count, "a step past the end of the loop takes no note");

    rig.roll.setLocked(true);
    rig.stroke(rig.cell(1, 60), {});
    require(rig.notes().size() == count, "a locked clip is not edited");
}

// A step holding a chord keeps it: drawing adds a note instead of moving one.
static void chordStepChecks() {
    ClipRig rig;
    PianoRollPattern chord;
    require(chord.add(60, 0.0, 4.0, 0.8f) != 0 && chord.add(64, 0.0, 4.0, 0.8f) != 0, "a chord");
    rig.roll.setPattern(chord);
    rig.view.showSteps();
    rig.grid.setLowestPitch(52);
    rig.stroke(rig.cell(0, 67), {});
    require(rig.notes().size() == 3 && rig.at(0, 60) && rig.at(0, 64) && rig.at(0, 67), "the chord gains a note");
    rig.stroke(rig.cell(0, 64), {});
    require(rig.notes().size() == 2 && !rig.at(0, 64) && rig.at(0, 60)->lengthSteps == 4.0, "erasing one leaves the others as they were");
}

// An older project's step loop is still there to edit, and plays on its own.
static void stepLoopChecks() {
    ClipRig rig;
    int targets = 0;
    rig.view.onTargetChanged = [&] { ++targets; };
    require(rig.controller.setStepOn(0, true), "an older project's loop");
    rig.view.projectChanged(ChangeSet(Change::steps));
    require(rig.view.hasLoop(), "the loop is offered");
    rig.view.showSteps();
    require(!rig.view.editsLoop() && targets == 1, "Steps starts on the clip");
    rig.view.editLoop(true);
    require(rig.view.editsLoop() && rig.grid.editsLoop() && targets == 2, "the loop can be chosen, and the host is told");
    rig.grid.setLowestPitch(52);
    rig.stroke(rig.cell(1, 60), {});
    require(rig.controller.document().steps.on[1] && rig.controller.document().steps.pitch[1] == 60 && rig.notes().empty(), "the loop is edited, not the clip");
    rig.view.showClip();
    require(!rig.view.editsLoop() && targets == 3, "opening a clip goes back to the clip");
    rig.view.showNotes();
    require(!rig.view.showsSteps() && rig.roll.isVisible(), "and Notes shows the roll");
}

static void writePng(juce::Component& view, const juce::File& file) {
    file.deleteFile();
    juce::FileOutputStream out(file);
    require(out.openedOk() && juce::PNGImageFormat().writeImageToStream(view.createComponentSnapshot(view.getLocalBounds()), out), "screenshot written");
}

// steps.png is the new project's page (the manual's picture); steps-melody.png shows a key, a melody and the playhead.
static void screenshot(const juce::File& folder) {
    Rig rig;
    writePng(rig.view, folder.getChildFile("steps.png"));
    command::CommandEngine(rig.controller).execute(command::SetProjectScale{9, static_cast<int>(ScaleType::naturalMinor)});
    rig.stroke(rig.cell(1, 60), {rig.cell(3, 64)});
    rig.stroke(rig.cell(9, 67), {rig.cell(11, 62)});
    rig.view.refresh();
    rig.view.setPlayhead(5);
    writePng(rig.view, folder.getChildFile("steps-melody.png"));
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    geometryChecks();
    drawAndEraseChecks();
    pitchAndVelocityDragChecks();
    scaleChecks();
    keyboardChecks();
    busyAndKeyboardColumnChecks();
    newProjectChecks();
    clipStepChecks();
    chordStepChecks();
    stepLoopChecks();
    if (argc > 1) screenshot(juce::File(juce::String::fromUTF8(argv[1])));
    std::cout << "StepSequencerViewTests passed\n";
    return 0;
}

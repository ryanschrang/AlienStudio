// Piano-roll pitch rows (PROD-06, part 2): All, Used and Scale rows, scale shading shared by keys and rows, and
// drawing, dragging, auditioning and arrow keys landing on the right pitches when rows are hidden. Hiding rows never
// changes a note.
#include "PianoRollEditor.h"
#include "PianoRollPitchRows.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <vector>

using namespace alien;

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}
static juce::MouseEvent mouse(juce::Component& c, juce::Point<float> p) {
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                            1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, p, now, 1, false);
}
// A 900 x 520 editor: 24 rows from y 68, 326 px tall; a 16-step loop over 810 px from x 64.
constexpr float rowHeight = 326.0f / 24.0f, stepWidth = 810.0f / 16.0f;
// The centre of screen row (0 is the top) at step.
static juce::Point<float> cell(int screenRow, float step) { return {64.0f + step * stepWidth, 68.0f + (screenRow + 0.5f) * rowHeight}; }
static juce::Point<float> key(int screenRow) { return {30.0f, cell(screenRow, 0).y}; }

static void rowLists() {
    std::bitset<128> used;
    require(pitchRows(PitchView::all, used, {}).count == 128, "All shows every pitch");
    require(pitchRows(PitchView::used, used, {}).count == 128, "Used with no notes shows every pitch rather than none");
    used.set(60); used.set(64); used.set(67); used.set(61);
    const auto inUse = pitchRows(PitchView::used, used, {});
    require(inUse.count == 4 && inUse.pitches[0] == 60 && inUse.pitches[3] == 67, "Used shows only the pitches notes use, lowest first");
    require(inUse.rowOf(64) == 2 && inUse.rowOf(62) == -1 && inUse.rowAtOrAbove(62) == 2, "rows are found by pitch");
    const ScaleSettings cMajor{0, ScaleType::major};
    const auto scale = pitchRows(PitchView::scale, used, cMajor);
    require(scale.count == 75 + 1 && scale.rowOf(61) >= 0 && scale.rowOf(63) == -1 && scale.rowOf(62) >= 0,
            "Scale shows the scale's notes, and a note outside the scale keeps its row");
    require(scaleRole(60, cMajor) == ScaleRole::root && scaleRole(62, cMajor) == ScaleRole::tone && scaleRole(61, cMajor) == ScaleRole::outside
            && scaleRole(57, {9, ScaleType::naturalMinor}) == ScaleRole::root, "roles follow the chosen key and scale");
    std::puts("PASS: row lists for All, Used and Scale");
}

// Every note block is named, however small; the user's note colours paint it.
static void namesAndColours() {
    PianoRollEditor editor;
    editor.setSize(900, 520);
    PianoRollPattern p; p.loopSteps = 64;   // 12.7 px a step
    p.add(60, 0, 1);                        // short, with room after it
    p.add(62, 8, 1); p.add(62, 9, 1);       // back to back: no room after the first
    p.add(64, 16, 8);
    editor.setPattern(p);
    const auto named = [&](const char* message) {
        const auto labels = editor.noteLabels();
        const auto notes = editor.getPattern().notes;
        require(labels.size() == notes.size(), message);
        for (std::size_t i = 0; i < notes.size(); ++i) {
            const auto found = std::find_if(labels.begin(), labels.end(), [&](const auto& l) { return l.first == notes[i].id; });
            require(found != labels.end() && found->second.text.isNotEmpty() && found->second.fontHeight >= 6.0f, message);
        }
    };
    named("short notes are named too");
    editor.setSize(900, 300);
    named("notes on low rows are named too");

    editor.setSize(900, 520);
    PianoRollPattern one; one.loopSteps = 16; one.add(60, 0, 4);
    editor.setPattern(one);
    const juce::Point<int> inNote{juce::roundToInt(64.0f + 3.5f * stepWidth), juce::roundToInt(cell(11, 0).y)};
    const auto pixel = [&] { return editor.createComponentSnapshot(editor.getLocalBounds(), false, 1.0f).getPixelAt(inNote.x, inNote.y); };
    const auto standard = pixel();
    ui::noteColours[0] = juce::Colour(0xffd01020);
    require(pixel() == juce::Colour(0xffd01020), "a C takes the colour chosen for C");
    ui::noteColours[0].reset();
    require(pixel() == standard, "the default colour comes back");
    std::puts("PASS: note names and note colours");
}

static void pitchViews() {
    PianoRollEditor editor;
    editor.setSize(900, 520);
    PianoRollPattern p; p.loopSteps = 16;
    p.add(60, 0, 2); p.add(64, 2, 2); p.add(67, 4, 2); p.add(61, 6, 2);
    editor.setPattern(p);
    const auto before = editor.getPattern();
    require(editor.getPitchView() == PitchView::all && editor.shownPitches().size() == 24 && editor.shownPitches().back() == 48,
            "All rows start at C3, as before");

    editor.setPitchView(PitchView::used);
    require(editor.shownPitches() == std::vector<int>({67, 64, 61, 60}), "Used shows the four pitches in use");
    require(samePianoRollPattern(before, editor.getPattern()), "switching rows changes no note");

    // C major: notes keep their rows, 61 included, and keys and rows share the root and scale shading.
    editor.setScaleSettings({0, ScaleType::major, false, false});
    require(editor.keyScale(60) == ScaleRole::none, "no scale shading until it is highlighted or its rows are shown");
    editor.setPitchView(PitchView::scale);
    const auto shown = editor.shownPitches();
    const auto has = [&](int pitch) { return std::find(shown.begin(), shown.end(), pitch) != shown.end(); };
    require(has(61) && !has(63) && !has(66) && has(62) && has(60), "Scale rows: C major plus the out-of-scale 61");
    require(editor.keyScale(60) == ScaleRole::root && editor.keyScale(62) == ScaleRole::tone && editor.keyScale(61) == ScaleRole::outside,
            "root, scale and outside notes are told apart");
    // Scrolling Scale rows moves through scale notes only, and a key still plays the row it shows.
    const auto bottom = editor.shownPitches().back();
    juce::MouseWheelDetails wheel{0.0f, 1.0f, false, false, false};
    editor.mouseWheelMove(mouse(editor, cell(10, 1.0f)), wheel);
    const auto scrolled = editor.shownPitches();
    require(scrolled.size() == 24 && scrolled.back() > bottom && editor.keyScale(scrolled.back()) != ScaleRole::outside,
            "the wheel scrolls up by scale rows");
    int heard = -1;
    editor.onAudition = [&](int note, float velocity) { if (velocity > 0) heard = note; };
    editor.mouseDown(mouse(editor, key(0)));
    editor.mouseUp(mouse(editor, key(0)));
    require(heard == scrolled.front(), "after scrolling, the top key plays the top row's pitch");
    editor.onAudition = nullptr;
    // The key changes: rows follow it, and the notes still are not touched.
    editor.setScaleSettings({9, ScaleType::naturalMinor, false, false});
    require(editor.keyScale(57) == ScaleRole::root && editor.keyScale(60) == ScaleRole::tone, "A minor puts the root on A");
    require(samePianoRollPattern(before, editor.getPattern()), "nor does changing the scale");

    // An empty clip in Used rows shows every row, so there is somewhere to draw.
    editor.setPitchView(PitchView::used);
    editor.clearAllNotes();
    require(editor.shownPitches().size() == 24, "Used rows of an empty clip show every pitch");
    editor.undo();
    require(editor.shownPitches() == std::vector<int>({67, 64, 61, 60}) && samePianoRollPattern(before, editor.getPattern()),
            "undo brings back the notes and their rows");
    editor.setPitchView(PitchView::all);
    require(editor.shownPitches().size() == 24 && samePianoRollPattern(before, editor.getPattern()), "and back to All");
    std::puts("PASS: All, Used and Scale rows never change notes");
}

// With hidden rows, every gesture lands on the pitch of the row under the mouse.
static void gestures() {
    PianoRollEditor editor;
    editor.setSize(900, 520);
    PianoRollPattern p; p.loopSteps = 16;
    p.add(60, 0, 2); p.add(64, 2, 2); p.add(67, 4, 2); p.add(61, 6, 2);
    editor.setPattern(p);
    editor.setPitchView(PitchView::used);
    // Four rows at the bottom of the grid: screen rows 20-23 are 67, 64, 61, 60.
    std::vector<std::pair<int, float>> heard;
    editor.onAudition = [&](int note, float velocity) { heard.emplace_back(note, velocity); };
    editor.mouseDown(mouse(editor, key(21)));
    require(!heard.empty() && heard.back().first == 64 && editor.keyLight(64).state == PianoRollEditor::KeyState::auditioned,
            "a key plays its row's pitch");
    editor.mouseUp(mouse(editor, key(21)));

    // Drawing on the 61 row makes a 61; dragging it up two rows lands on 67, across the hidden pitches.
    editor.mouseDown(mouse(editor, cell(22, 10.2f)));
    const auto drawn = editor.getSelectedIds();
    require(drawn.size() == 1 && editor.getPattern().find(drawn[0])->pitch == 61, "drawing on a row makes that row's pitch");
    const auto id = drawn[0];
    editor.mouseDrag(mouse(editor, cell(20, 10.2f)));
    require(editor.getPattern().find(id)->pitch == 67, "dragging up two rows moves to the pitch two rows up");
    editor.mouseDrag(mouse(editor, cell(23, 10.2f)));
    editor.mouseUp(mouse(editor, cell(23, 10.2f)));
    require(editor.getPattern().find(id)->pitch == 60, "and down to the bottom row");
    editor.undo();
    require(editor.getPattern().notes.size() == 4 && editor.shownPitches() == std::vector<int>({67, 64, 61, 60}), "undo takes back the drawn note");

    // A note dragged off a pitch nothing else uses leaves that row to fold away when the drag ends.
    editor.mouseDown(mouse(editor, cell(23, 0.5f)));   // the 60
    editor.mouseDrag(mouse(editor, cell(22, 0.5f)));
    editor.mouseUp(mouse(editor, cell(22, 0.5f)));
    require(editor.getPattern().notes[0].pitch == 61, "the 60 moved up a row, to 61");
    require(editor.shownPitches() == std::vector<int>({67, 64, 61}), "the empty 60 row folds away once the drag ends");
    editor.undo();

    // The marquee selects what is drawn on the rows it covers.
    editor.mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), cell(20, 0.1f),
        juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier), 1.0f, 0, 0, 0, 0,
        &editor, &editor, juce::Time::getCurrentTime(), cell(20, 0.1f), juce::Time::getCurrentTime(), 1, false));
    editor.mouseDrag(mouse(editor, cell(21, 15.0f)));
    editor.mouseUp(mouse(editor, cell(21, 15.0f)));
    std::vector<int> selected;
    for (const auto chosen : editor.getSelectedIds()) selected.push_back(editor.getPattern().find(chosen)->pitch);
    std::sort(selected.begin(), selected.end());
    require(selected == std::vector<int>({64, 67}), "a marquee over two rows selects those rows' notes");
    std::puts("PASS: drawing, dragging, selecting and auditioning with hidden rows");
}

// PARITY-06: dragging a note takes its controller lane points; points it only passes over stay.
static void controllerDrag() {
    PianoRollEditor editor;
    editor.setSize(900, 520);
    PianoRollPattern p; p.loopSteps = 16;
    p.add(60, 0, 2);   // screen row 11 of the 24 shown from 48
    p.setControllerPoint({0, 1, 10});
    p.setControllerPoint({PianoRollPattern::toTicks(4), 1, 55});
    editor.setPattern(p);
    const std::vector<MidiControllerPoint> moved{{PianoRollPattern::toTicks(4), 1, 55}, {PianoRollPattern::toTicks(8), 1, 10}};
    editor.mouseDown(mouse(editor, cell(11, 0.5f)));
    editor.mouseDrag(mouse(editor, cell(11, 4.5f)));
    editor.mouseDrag(mouse(editor, cell(11, 8.5f)));
    editor.mouseUp(mouse(editor, cell(11, 8.5f)));
    require(editor.getPattern().notes[0].startStep == 8 && editor.getPattern().controllers == moved,
            "the point follows the dragged note and the one it passed over stays");
    editor.undo();
    require(samePianoRollPattern(editor.getPattern(), p), "one undo restores the note and the points");
    // A note drawn over a point and placed by the same drag leaves the point where it was.
    editor.mouseDown(mouse(editor, cell(10, 4.2f)));
    editor.mouseDrag(mouse(editor, cell(10, 12.2f)));
    editor.mouseUp(mouse(editor, cell(10, 12.2f)));
    require(editor.getPattern().notes.size() == 2 && editor.getPattern().controllers == p.controllers,
            "placing a new note moves no points");
    std::puts("PASS: controller points follow a dragged note");
}

// Arrow keys step through the rows that are shown: in Scale rows, up from E is F, not a semitone that is hidden.
static void arrows() {
    juce::Component host;
    PianoRollEditor roll;
    host.setBounds(0, 0, 900, 520);
    host.addAndMakeVisible(roll);
    roll.setBounds(0, 0, 900, 520);
    host.addToDesktop(0);
    host.setVisible(true);
    host.getPeer()->handleFocusGain();
    roll.grabKeyboardFocus();
    for (int i = 0; i < 5 && !roll.hasKeyboardFocus(false); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    require(roll.hasKeyboardFocus(false), "the piano roll takes focus");
    PianoRollPattern p; p.loopSteps = 16;
    const auto e = p.add(64, 0, 2);
    roll.setPattern(p);
    const std::uint32_t chosen[]{e};
    roll.setSelection(chosen);
    roll.setScaleSettings({0, ScaleType::major, false, false});
    roll.setPitchView(PitchView::scale);
    require(roll.keyPressed(juce::KeyPress(juce::KeyPress::upKey)) && roll.getPattern().find(e)->pitch == 65, "up from E is F");
    require(roll.keyPressed(juce::KeyPress(juce::KeyPress::upKey)) && roll.getPattern().find(e)->pitch == 67, "up from F skips F#");
    roll.setPitchView(PitchView::all);
    require(roll.keyPressed(juce::KeyPress(juce::KeyPress::upKey)) && roll.getPattern().find(e)->pitch == 68, "with All rows up is a semitone");
    roll.undo(); roll.undo(); roll.undo();
    require(roll.getPattern().find(e)->pitch == 64, "each step undoes");
    host.removeFromDesktop();
    std::puts("PASS: arrow keys step through the shown rows");
}

// The Piano Roll relabels itself in Spanish and back, menus included.
static void spanishLabels() {
    const auto holds = [](const juce::Component& parent, const juce::String& text) {
        for (auto* child : parent.getChildren())
            if (auto* button = dynamic_cast<juce::Button*>(child); button != nullptr && button->getButtonText() == text) return true;
        return false;
    };
    const auto lists = [](const juce::PopupMenu& menu, const juce::String& text) {
        for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();)
            if (it.getItem().text == text) return true;
        return false;
    };
    PianoRollEditor roll;
    require(holds(roll, "Load example") && lists(roll.buildEditMenu(), "Copy"), "English to start with");
    alien::locale::setLanguage(alien::locale::Language::spanish);
    roll.applyLanguage();
    require(holds(roll, "Cargar ejemplo"), "a button in Spanish");
    require(lists(roll.buildEditMenu(), "Copiar") && lists(roll.buildEditMenu(), juce::String::fromUTF8("Rueda de tono")),
            "menu items and lane names in Spanish");
    alien::locale::setLanguage(alien::locale::Language::english);
    roll.applyLanguage();
    require(holds(roll, "Load example") && lists(roll.buildEditMenu(), "Pitch Bend"), "and back to English");
    for (const auto& a : alien::locale::phrases)
        for (const auto& b : alien::locale::phrases)
            require((&a == &b) == (std::string_view(a.en) == b.en) && (&a == &b) == (std::string_view(a.es) == b.es),
                    "each wording is listed once, so it translates both ways");
    std::puts("PASS: the piano roll in Spanish");
}

// Step recording writes each chord at the cursor, moves on, and undoes a step at a time.
static void noteLanes() {
    using Lane = PianoRollEditor::NoteLane;
    constexpr int modulation = PianoRollEditor::controllerLaneFirst + 1, volume = PianoRollEditor::controllerLaneFirst + 11;
    PianoRollEditor editor;
    editor.setSize(900, 520);
    editor.setNoteLane(static_cast<Lane>(modulation));
    require(editor.addNoteLane() && editor.shownNoteLanes().size() == 2, "a second lane");
    editor.setNoteLane(static_cast<Lane>(volume));
    require(editor.shownNoteLanes()[0] == static_cast<Lane>(modulation) && editor.shownNoteLanes()[1] == static_cast<Lane>(volume), "each lane keeps its own choice");
    auto click = [&](float y) {
        const juce::Point<float> at{200.0f, y};
        editor.mouseDown(mouse(editor, at));
        editor.mouseUp(mouse(editor, at));
    };
    click(350.0f); // the upper lane
    require(editor.getNoteLane() == static_cast<Lane>(modulation), "the clicked lane becomes current");
    click(440.0f); // the lower lane
    require(editor.getNoteLane() == static_cast<Lane>(volume), "and the other");
    int one = 0, eleven = 0;
    for (const auto& point : editor.getPattern().controllers) { one += point.controller == 1; eleven += point.controller == 11; }
    require(one > 0 && eleven > 0, "each lane draws into its own controller");
    const auto kept = editor.getPattern().controllers.size();
    require(editor.removeNoteLane() && editor.shownNoteLanes().size() == 1 && editor.getNoteLane() == static_cast<Lane>(modulation), "removing the lane");
    require(editor.getPattern().controllers.size() == kept, "keeps its data");
    require(!editor.removeNoteLane(), "one lane always stays");
}

// PARITY-41: each key's pressure is a lane of its own, chosen from the lane menu and drawn like any controller.
static void keyPressureLane() {
    constexpr int controller = MidiControllerPoint::polyPressure(60);
    const auto lane = static_cast<PianoRollEditor::NoteLane>(PianoRollEditor::controllerLaneFirst + controller);
    PianoRollEditor editor;
    editor.setSize(900, 520);
    bool listed = false;
    const auto menu = editor.buildEditMenu();
    for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();)
        listed = listed || it.getItem().text == PianoRollEditor::noteLaneName(lane);
    require(listed, "the lane menu offers each key's pressure");
    editor.setNoteLane(lane);
    require(editor.getNoteLane() == lane, "choosing a key shows its lane");
    const juce::Point<float> at{200.0f, 440.0f};
    editor.mouseDown(mouse(editor, at)); editor.mouseUp(mouse(editor, at));
    const auto& points = editor.getPattern().controllers;
    require(!points.empty() && points.front().controller == controller, "drawing writes that key's pressure");
    std::puts("PASS: a key pressure lane");
}

static void controllerDrawModes() {
    using Draw = PianoRollEditor::ControllerDraw;
    constexpr int modulation = PianoRollEditor::controllerLaneFirst + 1;
    PianoRollEditor editor;
    editor.setSize(900, 520);
    PianoRollPattern p; p.loopSteps = 16;
    editor.setPattern(p);
    editor.setNoteLane(static_cast<PianoRollEditor::NoteLane>(modulation));
    const juce::Point<float> low{64.0f, 460.0f}, high{64.0f + 8 * stepWidth, 410.0f};
    auto click = [&](juce::Point<float> at) { editor.mouseDown(mouse(editor, at)); editor.mouseUp(mouse(editor, at)); };

    editor.setControllerDraw(Draw::line);
    click(low);
    require(editor.getPattern().controllers.empty(), "the first click only marks the start");
    click(high);
    const auto& line = editor.getPattern().controllers;
    require(line.size() > 8 && line.front().tick == 0 && line.back().tick == 8 * 240 && line.front().value < line.back().value,
            "the second click draws the line");
    editor.undo();
    require(editor.getPattern().controllers.empty(), "one undo removes the whole line");
    click(low);
    editor.setControllerDraw(Draw::steps);
    editor.setControllerDraw(Draw::line);
    click(high);
    require(editor.getPattern().controllers.empty(), "changing the tool forgets the start point");

    editor.setControllerDraw(Draw::steps);
    editor.mouseDown(mouse(editor, low));
    editor.mouseDrag(mouse(editor, high));
    editor.mouseUp(mouse(editor, high));
    const auto& steps = editor.getPattern().controllers;
    require(steps.size() == 9, "a step drag writes one point per grid step");
    for (const auto& point : steps) require(point.tick % 240 == 0, "on the grid");
}

static void stepRecording() {
    PianoRollEditor roll;
    PianoRollPattern p; p.loopSteps = 4;
    roll.setPattern(p);
    roll.stepNote(60, 0.5f); roll.stepNote(60, 0.0f);
    require(roll.getPattern().notes.size() == 0, "nothing is written while step recording is off");
    bool armed = false;
    roll.onStepRecordingChanged = [&armed](bool on) { armed = on; };
    roll.setStepRecording(true);
    require(armed, "turning it on says so");
    roll.stepNote(60, 0.5f); roll.stepNote(64, 0.5f); roll.stepNote(60, 0.0f);
    require(roll.getPattern().notes.size() == 0 && roll.getInsertionStep() == 0.0, "the chord waits for the last key");
    roll.stepNote(64, 0.0f);
    const double length = roll.getInsertionStep();
    require(roll.getPattern().notes.size() == 2 && length > 0.0, "both notes are written and the cursor moves on");
    roll.advanceStep(1);
    require(roll.getInsertionStep() == length * 2 || roll.getInsertionStep() == 0.0, "a rest moves on again");
    roll.advanceStep(-1);
    roll.stepNote(67, 1.0f); roll.stepNote(67, 0.0f);
    require(roll.getPattern().notes.size() == 3, "the next note goes at the cursor");
    roll.undo();
    require(roll.getPattern().notes.size() == 2, "one undo takes one step back");
    roll.undo();
    require(roll.getPattern().notes.size() == 0, "and a chord undoes whole");
    std::puts("PASS: step recording");
}

int main() {
    juce::ScopedJuceInitialiser_GUI juce;
    rowLists();
    pitchViews();
    namesAndColours();
    gestures(); controllerDrag();
    arrows();
    spanishLabels();
    noteLanes();
    keyPressureLane();
    controllerDrawModes();
    stepRecording();
    return 0;
}

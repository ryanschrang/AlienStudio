#include "PianoRollEditor.h"
#include <cstdlib>
#include <iostream>

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    alien::PianoRollEditor editor;
    alien::PianoRollPattern pattern;
    const auto a = pattern.add(60, 0, 2), b = pattern.add(67, 0, 2);
    const std::array ids{a, b};
    editor.setPattern(pattern);
    editor.setSelection(ids);
    int commits = 0;
    editor.onEditCommitted = [&] { ++commits; };
    editor.transposeSelectedNotes(12);
    require(commits == 1 && editor.canUndo() && editor.getPattern().find(a)->pitch == 72
        && editor.getPattern().find(b)->pitch == 79, "one transpose commits every selected note once");
    editor.undo();
    require(!editor.canUndo() && editor.canRedo() && alien::samePianoRollPattern(editor.getPattern(), pattern)
        && editor.getSelectedIds().size() == 2, "one undo restores all pitches and selection");
    editor.redo();
    require(commits == 3 && editor.getPattern().find(a)->pitch == 72, "redo restores the transposition");
    const auto edited = editor.getPattern();
    editor.transposeSelectedNotes(127);
    require(commits == 3 && alien::samePianoRollPattern(editor.getPattern(), edited),
        "out-of-range transpose publishes nothing");
    editor.undo();
    require(!editor.canUndo() && alien::samePianoRollPattern(editor.getPattern(), pattern),
        "rejected transpose creates no extra undo step");
    editor.setLocked(true);
    editor.transposeSelectedNotes(1);
    require(alien::samePianoRollPattern(editor.getPattern(), pattern) && !editor.canUndo(),
        "locked editor refuses a stale menu action");
    // MIDI-06: scale-step transpose follows the Piano Roll's scale and is one undo step.
    editor.setLocked(false);
    editor.setSelection(ids);
    const auto stepCommits = commits;
    editor.setScaleSettings({0, alien::ScaleType::major, false, false});
    editor.transposeSelectedNotesInScale(1);
    require(commits == stepCommits + 1 && editor.getPattern().find(a)->pitch == 62 && editor.getPattern().find(b)->pitch == 69
        && editor.getStatus().contains("up 1 step"), "a scale step up moves C to D and G to A in C major");
    editor.undo();
    require(alien::samePianoRollPattern(editor.getPattern(), pattern), "one undo restores the scale-step move");
    editor.setScaleSettings({9, alien::ScaleType::naturalMinor, false, false});
    editor.transposeSelectedNotesInScale(-1);
    require(editor.getPattern().find(a)->pitch == 59 && editor.getPattern().find(b)->pitch == 65,
        "in A minor, C steps down to B and G down to F");
    editor.undo();
    editor.setScaleSettings({0, alien::ScaleType::chromatic, false, false});
    const auto beforeChromatic = commits;
    editor.transposeSelectedNotesInScale(1);
    require(commits == beforeChromatic && alien::samePianoRollPattern(editor.getPattern(), pattern)
        && editor.getStatus().contains("chromatic"), "a chromatic scale explains why nothing moved");
    editor.setScaleSettings({0, alien::ScaleType::major, false, false});
    editor.setLocked(true);
    editor.transposeSelectedNotesInScale(1);
    require(alien::samePianoRollPattern(editor.getPattern(), pattern), "locked editor refuses a scale step");
    // MIDI-08 part 4: an MPE shape from the Edit menu is one undo step; Clear MPE expression takes it away again.
    editor.setLocked(false);
    editor.setSelection(ids);
    const auto shapeCommits = commits;
    require(!editor.canClearExpression(), "nothing to clear on plain notes");
    editor.applyExpressionShape(alien::ExpressionShape::swell);
    require(commits == shapeCommits + 1 && editor.getPattern().find(a)->expression.present && editor.getPattern().find(b)->expression.present
        && editor.canClearExpression() && editor.getStatus().contains("Swell"), "a swell on the selection is one edit");
    editor.clearSelectedExpression();
    require(commits == shapeCommits + 2 && !editor.getPattern().find(a)->expression.present, "clearing it is another");
    editor.undo(); editor.undo();
    require(alien::samePianoRollPattern(editor.getPattern(), pattern), "two undos restore the plain notes");
    editor.setLocked(true);
    editor.applyExpressionShape(alien::ExpressionShape::fade);
    require(alien::samePianoRollPattern(editor.getPattern(), pattern), "locked editor refuses a shape");
    // MIDI-08 part 5: the lane under the notes draws MPE expression by hand; each line is one undo step.
    editor.setLocked(false);
    editor.setSelection(std::span<const std::uint32_t>{});
    require(editor.getNoteLane() == alien::PianoRollEditor::NoteLane::velocity, "the lane starts on velocity");
    const auto laneCommits = commits;
    editor.drawExpression(0.0, 0.0, 2.0, 0.0);
    require(commits == laneCommits && alien::samePianoRollPattern(editor.getPattern(), pattern), "the velocity lane draws no expression");
    editor.setNoteLane(alien::PianoRollEditor::NoteLane::pressure);
    require(editor.getNoteLane() == alien::PianoRollEditor::NoteLane::pressure && editor.getStatus().contains("pressure"), "the lane switches to pressure");
    editor.drawExpression(0.0, 0.0, 2.0, 1.0);
    require(commits == laneCommits + 1 && editor.getPattern().find(a)->expression.present && editor.getPattern().find(b)->expression.present
        && editor.getPattern().find(a)->expression.pressure.front() == 0 && editor.getPattern().find(a)->expression.pressure.back() == 127,
        "with nothing selected a line draws onto every note under it, as one edit");
    editor.setNoteLane(alien::PianoRollEditor::NoteLane::bend);
    editor.setSelection(std::array{a});
    editor.drawExpression(0.0, 1.0, 2.0, 1.0);
    require(commits == laneCommits + 2 && editor.getPattern().find(a)->expression.bendCents.back() == alien::expressionLaneBendCents
        && editor.getPattern().find(b)->expression.bendCents.back() == 0, "with a note selected only it is drawn on");
    editor.undo(); editor.undo();
    require(alien::samePianoRollPattern(editor.getPattern(), pattern), "two undos take both lines away");
    editor.setLocked(true);
    editor.drawExpression(0.0, 1.0, 2.0, 1.0);
    require(alien::samePianoRollPattern(editor.getPattern(), pattern), "locked editor refuses to draw");
    std::cout << "Piano-roll transpose history tests passed\n";
}

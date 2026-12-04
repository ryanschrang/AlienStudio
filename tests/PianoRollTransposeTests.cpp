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
    std::cout << "Piano-roll transpose history tests passed\n";
}

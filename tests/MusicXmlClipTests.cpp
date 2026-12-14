// MusicXML clip import/export (C1): partwise note round-trips for Piano Roll clips,
// pitch/octave mapping, polyphonic voices, empty/refusal paths, and Edit menu wiring.
#include "MusicXmlClip.h"
#include "PianoRollEditor.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

using namespace alien;

static void require(bool ok, const juce::String& message) {
    if (!ok) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

static void helpers() {
    using namespace alien::musicxml;
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory);
    require(ensureMusicXmlExtension(juce::File{}) == juce::File{}, "empty file stays empty");
    require(ensureMusicXmlExtension(dir.getChildFile("Lead.musicxml")).getFileName() == "Lead.musicxml", "keeps .musicxml");
    require(ensureMusicXmlExtension(dir.getChildFile("Lead.xml")).getFileName() == "Lead.xml", "keeps .xml");
    require(ensureMusicXmlExtension(dir.getChildFile("Lead 128.5")).getFileName() == "Lead 128.5.musicxml",
            "appends .musicxml without truncating stem dots");
    require(velocityToMidi(0.0f) == 1 && velocityToMidi(1.0f) == 127
            && velocityToMidi(std::numeric_limits<float>::quiet_NaN()) == 102,
            "velocityToMidi clamps into 1..127 and handles NaN");
    require(barTicksOf(4, 4) == 3840 && barTicksOf(3, 4) == 2880 && barTicksOf(0, 4) == 0,
            "barTicksOf matches the piano-roll meter grid");
    juce::String step;
    int alter = 0, octave = 0;
    require(detail::pitchFromMidi(60, step, alter, octave) && step == "C" && alter == 0 && octave == 4,
            "MIDI 60 is C4");
    require(detail::pitchFromMidi(61, step, alter, octave) && step == "C" && alter == 1 && octave == 4,
            "MIDI 61 is C#4");
    require(detail::midiFromPitch("D", 0, 4) == 62 && detail::midiFromPitch("B", 0, 3) == 59,
            "step/octave map back to MIDI");
    std::puts("PASS: MusicXML helper conversions and extension normalization");
}

static void singleClipRoundTrip(const juce::File& root) {
    using namespace alien::musicxml;
    PianoRollPattern pat;
    pat.setLoopSteps(32); // 2 bars in 4/4
    require(pat.add(60, 0.0, 4.0, 1.0f) != 0, "C4 quarter at beat 1");
    require(pat.add(64, 4.0, 2.0, 0.5f) != 0, "E4 eighth-ish at beat 2");
    require(pat.add(67, 8.0, 4.0, 0.75f) != 0, "G4 at beat 3");
    const auto dropped = pat.add(72, 12.0, 1.0, 0.8f);
    require(dropped != 0 && pat.setProbability(dropped, 0.0f), "zero-probability note skipped");

    ClipOptions opts;
    opts.partName = "Synth Lead";
    opts.bpm = 135.0;
    opts.numerator = 3;
    opts.denominator = 4;

    const auto target = root.getChildFile("Synth Lead 128.5");
    const auto result = exportClipToFile(target, pat, opts);
    const auto finalFile = ensureMusicXmlExtension(target);
    require(result.ok && result.noteCount == 3 && finalFile.existsAsFile(), "writes MusicXML for three notes");
    require(result.lengthTicks == 3 * barTicksOf(3, 4), "pads to whole bars of 3/4");
    require(describeExport(result, target).contains("Synth Lead 128.5.musicxml"),
            "status line names the .musicxml file");

    const auto imported = read(finalFile);
    require(imported.ok() && imported.beatsPerBar == 3 && imported.beatUnit == 4,
            "importer reads meter");
    require(std::abs(imported.fileTempo - 135.0) < 0.05, "importer reports tempo without applying it");
    require(imported.notes.size() == 3, "round-trip keeps three notes");
    require(imported.notes[0].pitch == 60 && imported.notes[0].startTicks == 0
            && imported.notes[0].lengthTicks == 960 && imported.notes[0].velocity == 127,
            "first note preserves pitch, ticks, velocity");
    require(imported.notes[1].pitch == 64 && imported.notes[1].startTicks == 960
            && imported.notes[1].lengthTicks == 480 && imported.notes[1].velocity == 64,
            "second note preserves syncopation");
    require(imported.notes[2].pitch == 67 && imported.notes[2].startTicks == 1920
            && imported.notes[2].lengthTicks == 960,
            "third note preserves start and length");

    PianoRollPattern empty;
    const auto emptyTarget = root.getChildFile("Empty.musicxml");
    const auto emptyRes = exportClipToFile(emptyTarget, empty);
    require(!emptyRes.ok && !emptyTarget.exists() && emptyRes.error.contains("no notes"),
            "refuses empty clip export");
    std::puts("PASS: single clip MusicXML round-trip");
}

static void polyphonyAndChords(const juce::File& root) {
    using namespace alien::musicxml;
    PianoRollPattern pat;
    pat.setLoopSteps(16);
    // Stacked triad on beat 1 (three overlapping pitches) plus a later melody note.
    require(pat.add(60, 0.0, 4.0, 0.8f) != 0, "C");
    require(pat.add(64, 0.0, 4.0, 0.7f) != 0, "E");
    require(pat.add(67, 0.0, 4.0, 0.6f) != 0, "G");
    require(pat.add(72, 8.0, 2.0, 0.9f) != 0, "C5 later");

    const auto file = root.getChildFile("Chord.musicxml");
    require(exportClipToFile(file, pat).ok, "exports polyphonic clip");
    const auto imported = read(file);
    require(imported.ok() && imported.notes.size() == 4, "polyphony round-trips four notes");
    require(imported.notes[0].pitch == 60 && imported.notes[1].pitch == 64 && imported.notes[2].pitch == 67
            && imported.notes[0].startTicks == 0 && imported.notes[1].startTicks == 0
            && imported.notes[2].startTicks == 0,
            "triad shares onset");
    require(imported.notes[3].pitch == 72 && imported.notes[3].startTicks == 1920
            && imported.notes[3].lengthTicks == 480,
            "later melody note keeps its place");

    // External MusicXML with a <chord/> sibling still imports.
    const juce::String chordXml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<score-partwise version=\"3.1\">"
        "<part-list><score-part id=\"P1\"><part-name>Test</part-name></score-part></part-list>"
        "<part id=\"P1\"><measure number=\"1\">"
        "<attributes><divisions>960</divisions>"
        "<time><beats>4</beats><beat-type>4</beat-type></time></attributes>"
        "<note><pitch><step>C</step><octave>4</octave></pitch><duration>960</duration><voice>1</voice></note>"
        "<note><chord/><pitch><step>E</step><octave>4</octave></pitch><duration>960</duration><voice>1</voice></note>"
        "<note><pitch><step>G</step><octave>4</octave></pitch><duration>960</duration><voice>1</voice></note>"
        "</measure></part></score-partwise>";
    const auto chordClip = read(chordXml);
    require(chordClip.ok() && chordClip.notes.size() == 3
            && chordClip.notes[0].pitch == 60 && chordClip.notes[1].pitch == 64
            && chordClip.notes[0].startTicks == 0 && chordClip.notes[1].startTicks == 0
            && chordClip.notes[2].startTicks == 960 && chordClip.notes[2].pitch == 67,
            "imports MusicXML chord siblings and advances after the primary");
    std::puts("PASS: polyphonic voices and chord-element import");
}

static void refuseBadInput() {
    using namespace alien::musicxml;
    require(!read("<not-musicxml/>").ok(), "refuses non-partwise root");
    require(read("<score-timewise version=\"3.1\"/>").error.contains("timewise"),
            "refuses score-timewise with a clear reason");
    require(read("<score-partwise version=\"3.1\"><part-list/></score-partwise>").error.contains("no parts"),
            "refuses a partless score");
    require(read("<score-partwise version=\"3.1\"><part-list/><part id=\"P1\"/>"
                 "</score-partwise>").error.contains("no notes"),
            "refuses an empty part");
    std::puts("PASS: MusicXML refusal paths");
}

static void pianoRollInsertPath(const juce::File& root) {
    using namespace alien::musicxml;
    PianoRollPattern source;
    source.setLoopSteps(16);
    require(source.add(62, 2.0, 2.0, 0.8f) != 0, "source note");
    const auto file = root.getChildFile("Insert.musicxml");
    require(exportClipToFile(file, source).ok, "exports for insert test");

    PianoRollEditor editor;
    editor.setSize(800, 400);
    PianoRollPattern dest;
    dest.setLoopSteps(16);
    editor.setPattern(dest);
    editor.setInsertionStep(4.0);
    const auto clip = read(file);
    require(clip.ok(), "reads exported clip for insert");
    const auto growth = loopGrowth(clip);
    const auto result = editor.importNotes(pianoRollNotes(clip), &growth);
    require(result.changed() && result.added == 1, "importNotes adds the MusicXML note");
    require(editor.getPattern().notes.size() == 1
            && std::abs(editor.getPattern().notes[0].startStep - 6.0) < 1e-9
            && editor.getPattern().notes[0].pitch == 62,
            "MusicXML note lands at cursor + file onset");
    std::puts("PASS: MusicXML feeds the piano-roll importNotes path");
}

static void uiMenuEnablement() {
    PianoRollEditor editor;
    editor.setSize(800, 400);
    auto hasItem = [](const juce::PopupMenu& menu, int id, bool* enabledOut = nullptr) {
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) {
            if (it.getItem().itemID == id) {
                if (enabledOut != nullptr) *enabledOut = it.getItem().isEnabled;
                return true;
            }
        }
        return false;
    };
    require(!hasItem(editor.buildEditMenu(), PianoRollEditor::importMusicXmlActionId),
            "Edit menu omits Import MusicXML until wired");
    require(!hasItem(editor.buildEditMenu(), PianoRollEditor::exportMusicXmlActionId),
            "Edit menu omits Export MusicXML until wired");
    editor.onImportMusicXmlFile = [](const juce::File&) {};
    editor.onExportMusicXmlFile = [](const juce::File&) {};
    bool enabled = true;
    require(hasItem(editor.buildEditMenu(), PianoRollEditor::importMusicXmlActionId, &enabled) && enabled,
            "Import MusicXML clip... appears when wired");
    require(hasItem(editor.buildEditMenu(), PianoRollEditor::exportMusicXmlActionId, &enabled) && !enabled,
            "Export MusicXML clip... is disabled when pattern is empty");
    PianoRollPattern p;
    p.add(60, 0.0, 2.0, 0.8f);
    editor.setPattern(p);
    require(hasItem(editor.buildEditMenu(), PianoRollEditor::exportMusicXmlActionId, &enabled) && enabled,
            "Export MusicXML clip... is enabled when pattern holds notes");
    std::puts("PASS: Piano Roll MusicXML Edit menu wiring");
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("AlienStudioMusicXmlClipTests");
    root.deleteRecursively();
    require(root.createDirectory(), "creates temp test folder");
    helpers();
    singleClipRoundTrip(root);
    polyphonyAndChords(root);
    refuseBadInput();
    pianoRollInsertPath(root);
    uiMenuEnablement();
    root.deleteRecursively();
    std::puts("ALL MusicXmlClipTests passed");
    return 0;
}

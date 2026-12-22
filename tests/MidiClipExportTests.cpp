// Standard MIDI File export tests (PARITY-22): verifies Type 0 & Type 1 SMF export
// at 960 PPQ across single Piano Roll clips, Channel Rack drum/melodic patterns, and
// multi-track Song arrangements (tempo map, meter changes, markers, looped/trimmed
// regions, mute/solo/bus filtering, sub-range shifting, and UI menu integration).
#include "MidiClipExport.h"
#include "MidiClipImport.h"
#include "RackGrooveImport.h"
#include "PianoRollEditor.h"
#include "ApplicationToolbar.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

using namespace alien;

static void require(bool ok, const juce::String& message) {
    if (!ok) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

static juce::MidiFile readRawMidi(const juce::File& file, int* outType = nullptr) {
    juce::MidiFile midi;
    juce::FileInputStream in(file);
    require(in.openedOk(), "opens exported MIDI file " + file.getFullPathName());
    require(midi.readFrom(in, false, outType), "parses exported MIDI file " + file.getFileName());
    return midi;
}

static juce::String trackNameOf(const juce::MidiMessageSequence& seq) {
    for (const auto* ev : seq)
        if (ev->message.isTrackNameEvent()) return ev->message.getTextFromTextMetaEvent();
    return {};
}

static void pureHelpers() {
    using namespace alien::midi_export;
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory);
    require(ensureMidiExtension(juce::File{}) == juce::File{}, "empty file stays empty");
    require(ensureMidiExtension(dir.getChildFile("Lead.mid")).getFileName() == "Lead.mid", "keeps .mid");
    require(ensureMidiExtension(dir.getChildFile("Lead.midi")).getFileName() == "Lead.midi", "keeps .midi");
    require(ensureMidiExtension(dir.getChildFile("Lead.MID")).getFileName() == "Lead.MID", "keeps uppercase .MID");
    require(ensureMidiExtension(dir.getChildFile("Lead 128.5")).getFileName() == "Lead 128.5.mid",
            "appends .mid without truncating version/BPM dots in stem");
    require(velocityToMidi(0.0f) == 1 && velocityToMidi(1.0f) == 127
            && velocityToMidi(std::numeric_limits<float>::quiet_NaN()) == 102,
            "velocityToMidi clamps into 1..127 and handles NaN");
    require(tempoMicroseconds(120.0) == 500000 && std::abs(tempoMicroseconds(128.0) - 468750) <= 1,
            "tempoMicroseconds converts BPM accurately");
    std::puts("PASS: MIDI export helper conversions and extension normalization");
}

static void singleClipRoundTrip(const juce::File& root) {
    PianoRollPattern pat;
    pat.setLoopSteps(32); // 2 bars in 4/4
    require(pat.add(60, 0.0, 4.0, 1.0f) != 0, "C4 quarter note at bar 1 beat 1");
    require(pat.add(60, 4.0, 4.0, 0.5f) != 0, "C4 back-to-back legato note on beat 2");
    require(pat.add(64, 9.0, 2.5, 0.75f) != 0, "E4 syncopated note");
    const auto droppedId = pat.add(67, 12.0, 1.0, 0.8f);
    require(droppedId != 0 && pat.setProbability(droppedId, 0.0f), "zero-probability note skipped deterministically");

    const auto target = root.getChildFile("Synth Lead 128.5");
    midi_export::ClipExportOptions opts;
    opts.trackName = "Synth Lead";
    opts.bpm = 135.0;
    opts.numerator = 3;
    opts.denominator = 4;
    opts.channel = 3;
    opts.midiFileType = 0;

    const auto result = midi_export::exportClipToFile(target, pat, opts);
    const auto finalFile = midi_export::ensureMidiExtension(target);
    require(result.ok && result.format == 0 && result.trackCount == 1 && result.noteCount == 3
            && finalFile.existsAsFile(),
            "single clip writes Type 0 SMF");
    require(result.lengthTicks == 32 * PianoRollPattern::ticksPerStep, "clip length spans full 2-bar loop");
    require(midi_export::describeExport(result, target) == "Exported 3 notes to Synth Lead 128.5.mid (960 PPQ).",
            "single-track status line format");

    int rawType = -1;
    const auto raw = readRawMidi(finalFile, &rawType);
    require(rawType == 0 && raw.getTimeFormat() == 960 && raw.getNumTracks() == 1, "raw SMF Type 0 at 960 PPQ");
    const auto* tr = raw.getTrack(0);
    require(tr != nullptr && trackNameOf(*tr) == "Synth Lead", "writes track name meta event");

    // Verify NoteOff strictly precedes NoteOn at the shared tick 960 (legato C4 -> C4).
    int offIdx = -1, onIdx = -1;
    bool hasEndOfTrackAtLoop = false;
    for (int i = 0; i < tr->getNumEvents(); ++i) {
        const auto& m = tr->getEventPointer(i)->message;
        const int tick = juce::roundToInt(m.getTimeStamp());
        if (tick == 960 && m.isNoteOff() && m.getNoteNumber() == 60) offIdx = i;
        if (tick == 960 && m.isNoteOn() && m.getNoteNumber() == 60) onIdx = i;
        if (m.isEndOfTrackMetaEvent() && tick == 32 * 240) hasEndOfTrackAtLoop = true;
    }
    require(offIdx >= 0 && onIdx > offIdx, "NoteOff strictly precedes NoteOn at back-to-back boundary tick");
    require(hasEndOfTrackAtLoop, "EndOfTrack sits at pattern loop end");

    // Round-trip through Alien Studio's SMF importer with zero pairing repairs.
    const auto imported = midi_import::read(finalFile);
    require(imported.ok() && imported.filePpq == 960 && std::abs(imported.fileTempo - 135.0) < 0.05
            && imported.beatsPerBar == 3 && imported.beatUnit == 4,
            "importer reads exact PPQ, tempo, and meter");
    require(imported.retriggered == 0 && imported.unterminated == 0 && imported.zeroLength == 0 && imported.strayOffs == 0,
            "clean note-on/off pairing with zero repairs needed");
    require(imported.notes.size() == 3
            && imported.notes[0].channel == 3 && imported.notes[0].pitch == 60 && imported.notes[0].startTicks == 0 && imported.notes[0].lengthTicks == 960
            && imported.notes[1].channel == 3 && imported.notes[1].pitch == 60 && imported.notes[1].startTicks == 960 && imported.notes[1].lengthTicks == 960
            && imported.notes[2].channel == 3 && imported.notes[2].pitch == 64 && imported.notes[2].startTicks == 2160 && imported.notes[2].lengthTicks == 600,
            "round-trip preserves exact ticks, pitches, lengths, and channel");

    // Empty clip and zero-prob-only clip are refused without creating a file.
    PianoRollPattern emptyPat;
    const auto emptyTarget = root.getChildFile("Empty.mid");
    const auto emptyRes = midi_export::exportClipToFile(emptyTarget, emptyPat);
    require(!emptyRes.ok && !emptyTarget.exists() && emptyRes.error.contains("no notes"), "refuses empty clip export");

    // Note sanitization trims overlaps cleanly.
    std::vector<midi_export::ExportNote> overlapping{
        {1, 60, 0, 1000, 100},
        {1, 60, 0, 400, 80},
        {1, 60, 480, 500, 110},
        {1, 60, 1200, 0, 100}
    };
    midi_export::sanitizeNotes(overlapping);
    require(overlapping.size() == 2 && overlapping[0].lengthTicks == 480 && overlapping[1].startTicks == 480 && overlapping[1].lengthTicks == 500,
            "sanitizeNotes drops zero-length, deduplicates starts keeping longest, and trims overlaps");
    std::puts("PASS: single Piano Roll clip Type 0 960 PPQ export, legato ordering and import round-trip");
}

static void rackPatternExportAndRoundTrip(const juce::File& root) {
    // 1. Drum-only pattern -> Type 0 on GM channel 10, including swing, nudge, ratchet, rowLength, and rowRate.
    auto p = rack::Project::createDefault(); // Kick (0), Clap (1), Hat (2), Snare (3)
    p.renamePattern(0, "Club Beat");
    p.swing = 0.5f; // +60 ticks on odd steps
    p.setStepOn(0, 0, 0, true);
    p.setStepField(0, 0, 0, rack::StepField::velocity, 120);
    p.setStepOn(0, 0, 8, true);
    p.setStepOn(0, 3, 4, true);
    p.setStepField(0, 3, 4, rack::StepField::nudge, 25); // +60 ticks
    p.setStepField(0, 3, 4, rack::StepField::ratchet, 2); // 2 hits spaced 120 ticks apart
    p.setStepOn(0, 2, 1, true); // odd step -> +60 ticks swing
    p.setRowLength(0, 2, 4);   // 4-step hat row repeating at steps 1, 5, 9, 13
    p.setStepOn(0, 1, 0, true);
    p.setRowRate(0, 1, 2);     // 2x rate -> 2 hits per pattern step -> every even pattern step, 2 sub-hits (120 ticks apart)
    p.setStepField(0, 1, 1, rack::StepField::velocity, 90);
    // Keep only step 0 on Clap by clearing sub-step on step 1 -> step (step=0 -> sub 0 uses idx 0 [on], sub 1 uses idx 1 [off])
    // Set step 1 on row to off; wait: row length is 16, only step 0 is on -> hits at pattern step 0 (pass 0..?)!
    // At 2x: pattern step n=0 -> idx 0 (on) & idx 1 (off); pattern step n=8 (idx 16 >= own? no own=16): no hit. Good!

    const auto drumFile = root.getChildFile("ClubBeat.mid");
    const auto drumRes = midi_export::exportRackPatternToFile(drumFile, p, 0, 124.0, 4, 4);
    require(drumRes.ok && drumRes.format == 0 && drumRes.trackCount == 1, "drum-only rack pattern exports as Type 0 SMF");

    int rawType = -1;
    const auto raw = readRawMidi(drumFile, &rawType);
    require(rawType == 0 && raw.getTimeFormat() == 960 && trackNameOf(*raw.getTrack(0)) == "Club Beat", "drum SMF metadata matches");

    const auto grooveClip = midi_import::read(drumFile);
    require(grooveClip.ok() && grooveClip.drums() && std::abs(grooveClip.fileTempo - 124.0) < 0.05,
            "drum export parses as pure GM ch. 10 drum groove");
    // Verify Kick step 0 (0), Snare step 4 ratchet (+60 ticks = 1020 and 1140), Hat odd step 1 swung (240 + 60 = 300), rowLength repeat at step 5 swung (1200 + 60 = 1260).
    auto hasNote = [&](int pitch, int tick) {
        return std::any_of(grooveClip.notes.begin(), grooveClip.notes.end(), [&](const auto& n) {
            return n.channel == 10 && n.pitch == pitch && n.startTicks == tick;
        });
    };
    require(hasNote(36, 0) && hasNote(36, 1920), "kicks land on GM pitch 36 at 0 and beat 3");
    require(hasNote(38, 1020) && hasNote(38, 1140), "snare ratchet + 25% nudge lands at ticks 1020 and 1140");
    require(hasNote(42, 300) && hasNote(42, 1260) && hasNote(42, 2220) && hasNote(42, 3180),
            "swung 4-step closed hat row repeats at 300, 1260, 2220, 3180");
    require(hasNote(39, 0), "2x clap hits on tick 0 with GM pitch 39");

    rack::Project reimportedRack = rack::Project::createDefault();
    rack_groove::Report rep;
    require(rack_groove::importGroove(reimportedRack, grooveClip, "Reimported", &rep) && rep.hits >= 8,
            "exported drum pattern round-trips cleanly back into Channel Rack via importGroove");

    // 2. Mixed drum + synth Piano Roll channel + muted channel -> Type 1 multi-track SMF.
    require(p.addChannel("Acid Synth", {}), "add synth channel");
    p.channels[4].instrumentPreset = 0;
    require(p.addChannel("Muted Bass", {}), "add muted synth channel");
    p.channels[5].instrumentPreset = 0;
    p.channels[5].mute = true;
    PianoRollPattern acidSeq;
    acidSeq.setLoopSteps(16);
    acidSeq.add(48, 0.0, 2.0, 0.9f);
    acidSeq.add(55, 8.0, 2.0, 0.85f);
    require(p.setChannelNotes(0, 4, acidSeq), "assign piano roll notes to Acid Synth");
    p.setStepOn(0, 5, 0, true); // muted, should be excluded

    const auto mixedFile = root.getChildFile("MixedPattern.mid");
    const auto mixedRes = midi_export::exportRackPatternToFile(mixedFile, p, 0, 128.0);
    require(mixedRes.ok && mixedRes.format == 1 && mixedRes.trackCount == 3,
            "mixed rack pattern writes Type 1 SMF (conductor + Drums + Acid Synth, excluding muted channel)");
    const auto mixedRaw = readRawMidi(mixedFile, &rawType);
    require(rawType == 1 && mixedRaw.getNumTracks() == 3
            && trackNameOf(*mixedRaw.getTrack(0)) == "Club Beat"
            && trackNameOf(*mixedRaw.getTrack(1)) == "Drums"
            && trackNameOf(*mixedRaw.getTrack(2)) == "Acid Synth",
            "Type 1 track names match pattern, Drums, and audible synth channel");
    std::puts("PASS: Channel Rack drum Type 0 and mixed Type 1 pattern export");
}

static void songArrangementAndSubRangeExport(const juce::File& root) {
    ProjectDocument doc = ProjectDocument::createDefault(4, 2);
    doc.bpm = 110;
    doc.tracks[0].name = "Audio Empty"; // empty/audio track must NOT consume ch 1
    doc.tracks[1].name = "Piano";
    doc.tracks[2].name = "Kit";
    doc.tracks[2].settings.instrument = 1; // drum track -> ch 10
    doc.tracks[3].name = "Muted Lead";
    doc.tracks[3].settings.mute = true;

    // Bar 0 in 3/4 (2880 ticks), Bar 2 switches to 4/4 (3840 ticks) -> Song length 4 bars = 2880*2 + 3840*2 = 13440 ticks.
    doc.timeline.lengthBars = 4;
    require(doc.timeline.setMeterChange(0, 3, 4), "set bar 0 meter to 3/4");
    require(doc.timeline.setMeterChange(2, 4, 4), "set bar 2 meter to 4/4");
    require(doc.timeline.setTempoChange(2880, 140.0), "tempo jump at bar 1");
    require(doc.timeline.setTempoChange(5760, 96.0), "tempo drop at bar 2");
    doc.timeline.markers.push_back({timeline::newId(), 2880, "Verse", 0});
    doc.timeline.markers.push_back({timeline::newId(), 5760, "Chorus", 0});

    // Track 0 has an offline audio clip (must be skipped cleanly without consuming MIDI ch 1).
    SessionClip audioClip;
    audioClip.audioFileName = "vox.wav";
    audioClip.audioFilePath = root.getChildFile("vox.wav").getFullPathName();
    doc.setClip(0, 0, audioClip);

    // Track 1 has a 1-bar MIDI clip looped across 2 bars + left-trimmed placement clip.
    auto pianoPat = std::make_shared<PianoRollPattern>();
    pianoPat->setLoopSteps(12); // 1 bar of 3/4 = 2880 ticks
    pianoPat->add(60, 0.0, 2.0, 0.8f); // tick 0 (len 480)
    pianoPat->add(67, 8.0, 2.0, 0.7f); // tick 1920 (len 480)
    SessionClip pianoCell;
    pianoCell.pattern = pianoPat;
    doc.setClip(1, 0, pianoCell);

    // Track 2 drum clip & Track 3 muted clip
    auto kitPat = std::make_shared<PianoRollPattern>();
    kitPat->setLoopSteps(16);
    kitPat->add(36, 0.0, 1.0, 1.0f);
    SessionClip kitCell;
    kitCell.pattern = kitPat;
    doc.setClip(2, 0, kitCell);
    doc.setClip(3, 0, kitCell);

    auto placePat = std::make_shared<PianoRollPattern>();
    placePat->setLoopSteps(16);
    placePat->add(72, 2.0, 2.0, 0.9f); // tick 480..960
    const auto placeId = doc.addPlacementClip(placePat, "Bridge Lead");

    auto addTrackRegion = [&](int track, int scene, std::uint64_t clipId, std::int64_t start, std::int64_t length,
                              std::int64_t offset = 0, bool muted = false) {
        timeline::Region r;
        r.id = timeline::newId();
        r.row = track;
        r.source = scene;
        r.clip = clipId;
        r.start = start;
        r.length = length;
        r.offset = offset;
        r.muted = muted;
        doc.timeline.regions.push_back(r);
    };
    addTrackRegion(0, 0, 0, 0, 2880);                        // audio clip -> skipped
    addTrackRegion(1, 0, 0, 0, 5760);                        // Piano looped 2 bars (4 notes at 0, 1920, 2880, 4800)
    addTrackRegion(1, -1, placeId.value, 5760, 960, 480);    // trimmed offset 480 -> tick 480 maps to 5760..6240
    addTrackRegion(1, 0, 0, 6720, 960, 0, true);             // muted region -> skipped
    addTrackRegion(2, 0, 0, 0, 2880);                        // Kit -> ch 10
    addTrackRegion(3, 0, 0, 0, 2880);                        // Muted track -> skipped

    // Rack lane with `1st` condition (plays on pass 0 at tick 0, skipped on pass 1 at bar 1 = tick 3840)
    auto rack = rack::Project::createDefault();
    rack.setStepOn(0, 0, 0, true);
    rack.setStepField(0, 0, 0, rack::StepField::condition, 10); // "1st"
    doc.setRack(rack);
    timeline::Region rackRegion;
    rackRegion.id = timeline::newId();
    rackRegion.row = timeline::rackRowBase;
    rackRegion.source = 0;
    rackRegion.start = 0;
    rackRegion.length = 7680; // 2 passes of 16-step pattern (0..3840, 3840..7680)
    doc.timeline.regions.push_back(rackRegion);

    // Whole song export (Type 1)
    const auto songFile = root.getChildFile("FullSong.mid");
    midi_export::SongExportOptions wholeOpts;
    wholeOpts.sequenceName = "Test Song";
    const auto wholeRes = midi_export::exportSongToFile(songFile, doc, wholeOpts);
    // Tracks: Conductor (0), Piano (1), Kit (2), Channel Rack Drums (3)
    require(wholeRes.ok && wholeRes.format == 1 && wholeRes.trackCount == 4 && wholeRes.noteCount == 7,
            "whole song Type 1 exports conductor + Piano + Kit + Channel Rack Drums with 7 notes");
    require(midi_export::describeExport(wholeRes, songFile) == "Exported 3 MIDI tracks (7 notes) to FullSong.mid (960 PPQ).",
            "multi-track status string");

    int rawType = -1;
    const auto rawSong = readRawMidi(songFile, &rawType);
    require(rawType == 1 && rawSong.getTimeFormat() == 960 && rawSong.getNumTracks() == 4, "raw Song is Type 1, 960 PPQ, 4 tracks");
    const auto* cond = rawSong.getTrack(0);
    require(trackNameOf(*cond) == "Test Song", "conductor track name set");

    int tempoEvents = 0, sigEvents = 0, markerEvents = 0;
    int bar0Sigs = 0;
    for (int i = 0; i < cond->getNumEvents(); ++i) {
        const auto& m = cond->getEventPointer(i)->message;
        const int tick = juce::roundToInt(m.getTimeStamp());
        if (m.isTempoMetaEvent()) ++tempoEvents;
        if (m.isTimeSignatureMetaEvent()) {
            ++sigEvents;
            if (tick == 0) ++bar0Sigs;
        }
        if (m.isTextMetaEvent() && m.getMetaEventType() == alien::midi_export::markerMetaType) ++markerEvents;
    }
    require(tempoEvents == 3 && sigEvents == 2 && bar0Sigs == 1 && markerEvents == 2,
            "conductor carries initial + changed tempos, deduplicated meter changes, and markers");

    // Verify Piano track received channel 1 (audio track did NOT steal ch 1!) and includes the trimmed placement note at 5760.
    const auto* pianoTrack = rawSong.getTrack(1);
    const auto* kitTrack = rawSong.getTrack(2);
    const auto* rackTrack = rawSong.getTrack(3);
    require(trackNameOf(*pianoTrack) == "Piano" && trackNameOf(*kitTrack) == "Kit" && trackNameOf(*rackTrack) == "Channel Rack Drums",
            "Track 1..3 names match document order");
    int pianoNoteOns = 0;
    bool hasBridgeAt5760 = false;
    for (int i = 0; i < pianoTrack->getNumEvents(); ++i) {
        const auto& m = pianoTrack->getEventPointer(i)->message;
        if (m.isNoteOn()) {
            ++pianoNoteOns;
            require(m.getChannel() == 1, "Piano gets channel 1 despite preceding audio track");
            if (m.getNoteNumber() == 72 && juce::roundToInt(m.getTimeStamp()) == 5760) hasBridgeAt5760 = true;
        }
    }
    require(pianoNoteOns == 5 && hasBridgeAt5760, "Piano includes looped repeats and trimmed offset placement at tick 5760");
    // Channel Rack Drums has 1 hit (condition "1st" on pass 0 only -> skipped on pass 1 at 3840).
    int rackOns = 0;
    for (int i = 0; i < rackTrack->getNumEvents(); ++i)
        if (rackTrack->getEventPointer(i)->message.isNoteOn()) ++rackOns;
    require(rackOns == 1, "Channel Rack region honors trigger condition '1st' across passes");

    // Sub-range export [2880, 6000): shifts ticks by -2880, starts at 140 BPM & 3/4 meter, drops Chorus marker at 5760 -> included (2880),
    // excludes Verse marker if outside, clamps placement note [5760, 6240) to [2880, 3120).
    const auto loopFile = root.getChildFile("LoopRange.mid");
    midi_export::SongExportOptions loopOpts;
    loopOpts.fromTick = 2880;
    loopOpts.toTick = 6000;
    const auto loopRes = midi_export::exportSongToFile(loopFile, doc, loopOpts);
    require(loopRes.ok && loopRes.noteCount == 3, "loop range captures 3 notes in [2880, 6000)");
    const auto rawLoop = readRawMidi(loopFile, &rawType);
    const auto* loopCond = rawLoop.getTrack(0);
    double loopStartBpm = 0.0;
    int loopBeats = 0, loopUnit = 0, loopTempos = 0, loopSigs = 0;
    for (int i = 0; i < loopCond->getNumEvents(); ++i) {
        const auto& m = loopCond->getEventPointer(i)->message;
        const int tick = juce::roundToInt(m.getTimeStamp());
        if (m.isTempoMetaEvent()) {
            ++loopTempos;
            if (tick == 0) loopStartBpm = 60.0 / m.getTempoSecondsPerQuarterNote();
        }
        if (m.isTimeSignatureMetaEvent()) {
            ++loopSigs;
            if (tick == 0) m.getTimeSignatureInfo(loopBeats, loopUnit);
        }
    }
    require(loopTempos == 2 && std::abs(loopStartBpm - 140.0) < 0.1 && loopSigs == 2 && loopBeats == 3 && loopUnit == 4,
            "sub-range inherits active 140 BPM and 3/4 meter at tick 0 plus in-range changes");

    // Audio-only song refuses MIDI export.
    ProjectDocument audioOnly = ProjectDocument::createDefault(2, 1);
    audioOnly.setClip(0, 0, audioClip);
    audioOnly.timeline.regions.push_back({timeline::newId(), 0, 0, 0});
    require(!midi_export::songHasExportableMidi(audioOnly), "songHasExportableMidi is false for audio-only song");
    const auto refused = midi_export::exportSongToFile(root.getChildFile("AudioOnly.mid"), audioOnly);
    require(!refused.ok && !root.getChildFile("AudioOnly.mid").exists(), "audio-only song refuses export cleanly");
    std::puts("PASS: Song arrangement Type 1, tempo/meter maps, markers, conditions and sub-range export");
}

static void uiMenuEnablementChecks() {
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
    require(!hasItem(editor.buildEditMenu(), PianoRollEditor::exportMidiActionId),
            "Edit menu omits Export MIDI clip... until onExportMidiFile is wired");
    editor.onExportMidiFile = [](const juce::File&) {};
    bool itemEnabled = true;
    require(hasItem(editor.buildEditMenu(), PianoRollEditor::exportMidiActionId, &itemEnabled) && !itemEnabled,
            "Export MIDI clip... is disabled when pattern is empty");
    PianoRollPattern p;
    p.add(60, 0.0, 2.0, 0.8f);
    editor.setPattern(p);
    require(hasItem(editor.buildEditMenu(), PianoRollEditor::exportMidiActionId, &itemEnabled) && itemEnabled,
            "Export MIDI clip... is enabled when pattern holds notes");

    ApplicationToolbar toolbar;
    ApplicationToolbar::State state;
    std::vector<int> dispatched;
    toolbar.queryState = [&] { return state; };
    toolbar.onCommand = [&](int id) { dispatched.push_back(id); };
    require(!hasItem(toolbar.getMenuForIndex(0, {}), ApplicationToolbar::exportMidi, &itemEnabled) || !itemEnabled,
            "File > Export MIDI... is disabled when song is empty");
    state.hasSong = true;
    require(hasItem(toolbar.getMenuForIndex(0, {}), ApplicationToolbar::exportMidi, &itemEnabled) && itemEnabled,
            "File > Export MIDI... is enabled when song has regions");
    toolbar.menuItemSelected(ApplicationToolbar::exportMidi, 0);
    require(dispatched == std::vector<int>{ApplicationToolbar::exportMidi},
            "File > Export MIDI... dispatches exportMidi command");
    std::puts("PASS: Piano Roll and Application Toolbar MIDI export menu wiring");
}

static void controllerClipRoundTrip(const juce::File& root) {
    PianoRollPattern pattern;
    const std::vector<MidiControllerPoint> points{{0, 1, 127}, {0, 130, 40}, {123, 64, 127}, {241, 128, 9216}, {300, 129, 77}, {488, 64, 0},
                                                  {500, MidiControllerPoint::polyPressure(60), 55}, {500, MidiControllerPoint::polyPressure(72), 99}};
    for (auto point : points) require(pattern.setControllerPoint(point), "adds a controller point");
    const auto file = root.getChildFile("Controllers.mid");
    require(midi_export::exportClipToFile(file, pattern).ok, "exports a controller-only clip");
    const auto imported = midi_import::read(file);
    require(imported.ok() && imported.notes.empty() && imported.controllers == points,
            "CC, pitch bend, channel and key pressure and program ticks and values survive a clip MIDI round trip");
}

static void songControllerRoundTrip(const juce::File& root) {
    auto doc = ProjectDocument::createDefault(2, 2);
    doc.tracks[0].name = "Hardware controls";
    doc.tracks[0].settings.instrument = 1;
    auto pattern = std::make_shared<PianoRollPattern>();
    pattern->setLoopSteps(4);
    require(pattern->setControllerPoint({100, 64, 0})
        && pattern->setControllerPoint({240, MidiControllerPoint::pitchBend, 10000})
        && pattern->setControllerPoint({900, 11, 90}), "prepare controller-only source");
    SessionClip clip;
    clip.pattern = pattern;
    doc.setClip(0, 0, clip);
    timeline::Region region;
    region.row = 0; region.source = 0; region.start = 480; region.offset = 120; region.length = 1800;
    require(doc.timeline.place(region), "place a trimmed controller-only clip in Song");

    midi_export::SongExportOptions options;
    options.fromTick = 500;
    options.toTick = 1900;
    require(midi_export::songHasExportableMidi(doc, options.fromTick, options.toTick), "a controller-only Song range is exportable");
    const auto target = root.getChildFile("Song controller range.mid");
    const auto result = midi_export::exportSongToFile(target, doc, options);
    require(result.ok && result.format == 1 && result.trackCount == 2 && result.noteCount == 0,
            "a controller-only arrangement writes a Type 1 conductor and a named track");
    const auto imported = midi_import::read(target);
    const std::vector<MidiControllerPoint> expected{{100, 128, 10000}, {760, 11, 90}, {920, 64, 0}, {1060, 128, 10000}};
    require(imported.ok() && imported.notes.empty() && imported.controllers == expected,
            "looped CC and pitch bend keep their values and exact clipped-range tick positions");
    juce::MidiFile midi;
    auto input = target.createInputStream();
    require(input != nullptr && midi.readFrom(*input) && midi.getTimeFormat() == 960, "the file uses 960 PPQ");
    const auto* controls = midi.getTrack(1);
    require(controls != nullptr && controls->getEventPointer(0)->message.getTextFromTextMetaEvent() == "Hardware controls",
            "the exported controller track keeps the Session track name");
    for (const auto* event : *controls)
        if (event->message.isController() || event->message.isPitchWheel())
            require(event->message.getChannel() == 10, "controllers use the assigned track channel");
    doc.tracks[0].settings.mute = true;
    require(!midi_export::songHasExportableMidi(doc), "a muted controller track follows the same rule as note tracks");
}

// PARITY-29: a clip with a live groove exports the notes as they play, not as written.
static void grooveExportChecks() {
    PianoRollPattern p;
    p.loopSteps = 16;
    p.add(60, 1.0, 1.0, 0.8f);
    p.groove.grid[1] = {60, 0.0};
    p.groove.timing = 100; p.groove.velocity = 0; p.groove.amount = 100;
    std::vector<midi_export::ExportNote> shifted, plain;
    midi_export::detail::collectPianoRollNotes(p, 0, 16 * 240, 0, 1, shifted);
    p.groove = {};
    midi_export::detail::collectPianoRollNotes(p, 0, 16 * 240, 0, 1, plain);
    require(shifted.size() == 1 && plain.size() == 1 && shifted[0].startTicks == plain[0].startTicks + 60 && shifted[0].lengthTicks == plain[0].lengthTicks,
            "an exported clip carries its live groove: the note starts 60 ticks late and keeps its length");
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("AlienStudioMidiExportTests", "", false);
    require(root.createDirectory().wasOk(), "creates temp directory");

    pureHelpers();
    singleClipRoundTrip(root);
    controllerClipRoundTrip(root);
    songControllerRoundTrip(root);
    rackPatternExportAndRoundTrip(root);
    songArrangementAndSubRangeExport(root);
    uiMenuEnablementChecks();
    grooveExportChecks();

    root.deleteRecursively();
    return 0;
}

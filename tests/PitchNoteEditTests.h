#pragma once
#include "PitchNotes.h"
// Note-level pitch editing (PITCH-01 part 2): the notes of a clip found, one moved by semitones, rendered into a new
// clip in the next empty cell as one Undo step. Uses toneFrequency() and sineClip() of PitchCorrectClipTests.h.

// Two notes with a short gap: `first` Hz for a second, silence for 80 ms, `second` Hz for a second (mono or stereo).
static std::shared_ptr<alien::SessionAudioClip> twoNoteClip(double first, double second, int channels) {
    const double rate = 48000.0;
    auto clip = std::make_shared<alien::SessionAudioClip>();
    clip->sampleRate = rate; clip->channels = channels;
    const std::size_t a = static_cast<std::size_t>(rate), gap = static_cast<std::size_t>(0.08 * rate);
    clip->frames = a + gap + a;
    clip->left.assign(clip->frames, 0.0f);
    for (std::size_t i = 0; i < a; ++i) clip->left[i] = static_cast<float>(0.4 * std::sin(2.0 * 3.141592653589793 * first * static_cast<double>(i) / rate));
    for (std::size_t i = 0; i < a; ++i) clip->left[a + gap + i] = static_cast<float>(0.4 * std::sin(2.0 * 3.141592653589793 * second * static_cast<double>(i) / rate));
    if (channels == 2) clip->right = clip->left;
    clip->buildWaveform();
    return clip;
}

static void pitchNoteEditChecks() {
    namespace cmd = alien::command;
    namespace pn = alien::pitch_notes;
    // Detection: two notes, A 440 (MIDI 69) and E 330 (about 64.4), bounded at the silence.
    const auto input = twoNoteClip(440.0, 330.0, 2);
    const auto notes = pn::detect(*input);
    require(notes.size() == 2, "two notes are found");
    if (notes.size() == 2) {
        require(std::abs(notes[0].midi - 69.0) < 0.1 && std::abs(notes[1].midi - (69.0 + 12.0 * std::log2(330.0 / 440.0))) < 0.1, "their pitches are read");
        require(notes[0].start < 4000 && notes[0].end > 44000 && notes[0].end < 52000 && notes[1].start > 48000 && notes[1].end > 90000, "their bounds follow the sound");
    }
    require(pn::detect(*sineClip(48000.0, 440.0, 0.01, 1)).empty(), "a clip too short for a note has none");
    {
        auto silent = sineClip(48000.0, 440.0, 1.0, 1);
        std::fill(silent->left.begin(), silent->left.end(), 0.0f);
        require(pn::detect(*silent).empty(), "silence has no notes");
    }

    // Render: the first note up two semitones (440 -> 493.88), the second untouched; same length, lined up.
    if (notes.size() == 2) {
        const std::vector<pn::Edit> edits{{notes[0].start, notes[0].end, 2.0}};
        const auto out = pn::render(*input, edits);
        require(out && out->valid() && out->frames == input->frames && out->channels == 2 && out->sampleRate == 48000.0, "the same rate, channels and length");
        const double moved = toneFrequency(*out, 12000, 36000, 0), right = toneFrequency(*out, 12000, 36000, 1), kept = toneFrequency(*out, 60000, 84000, 0);
        if (std::abs(moved - 493.88) > 4.0) std::cout << "moved note " << moved << " Hz, kept " << kept << " Hz" << std::endl;
        require(std::abs(moved - 493.88) < 4.0 && std::abs(right - 493.88) < 4.0, "the edited note is two semitones up on both sides");
        require(std::abs(kept - 330.0) < 2.0, "the other note keeps its pitch");
        // An edit that moves nothing leaves the clip as it was, sample for sample after the delay is dropped.
        const auto same = pn::render(*input, {{notes[0].start, notes[0].end, 0.0}});
        double worst = 0.0;
        for (std::size_t i = 20000; i < 30000; ++i) worst = std::max(worst, static_cast<double>(std::abs(same->left[i] - input->left[i])));
        require(same && worst < 1e-3, "a zero move changes nothing");
    }
    require(!pn::render(*input, {{0, 100, 13.0}}), "more than twelve semitones is refused");
    require(!pn::render(*input, {{0, 100, 1.0}, {50, 200, 1.0}}), "overlapping edits are refused");
    require(!pn::render(*input, {{0, input->frames + 1, 1.0}}), "an edit past the end is refused");

    // The command.
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-note-pitch-test");
    folder.deleteRecursively();
    require(cmd::installDecodedAudio(c, folder.getSiblingFile("note-pitch-source.wav"), 0, 0, input).ok, "an audio clip");
    require(commands.execute(cmd::CreateClip{0, 1}).changed, "the cell below is taken");
    c.markAsNewBaseline();
    require(!cmd::editNotePitch(c, 0, 0, folder, {{0, 100, 40.0}}).result.ok, "too large a move is refused");
    require(notes.size() == 2, "notes to edit");
    const auto made = cmd::editNotePitch(c, 0, 0, folder, {{notes[0].start, notes[0].end, -3.0}});
    const auto& d = c.document();
    require(made.result.ok && made.result.changed && made.scene == 2 && c.undoLabel() == "Edit note pitch", "the edited copy goes to the next empty cell, as one Undo step");
    const auto copy = d.clip(0, 2);
    require(copy.audio && copy.audio->frames == input->frames && std::abs(toneFrequency(*copy.audio, 12000, 36000) - 440.0 * std::exp2(-3.0 / 12.0)) < 3.0, "the copy has the note three semitones down");
    require(made.file.existsAsFile() && made.file.getParentDirectory() == folder && copy.audioFilePath == made.file.getFullPathName(), "saved as a WAV in the folder");
    require(d.clip(0, 0).audio == input, "the original is untouched");
    require(c.undo() && !d.cellClip(0, 2), "one Undo removes the copy");
    require(!cmd::editNotePitch(c, 0, 1, folder, {}).result.ok, "a MIDI clip has no audio to edit");
    folder.deleteRecursively();
    std::cout << "PASS: note-level pitch editing" << std::endl;
}

#pragma once
#include "PitchNotes.h"
// Note timing editing (PARITY-39): a note found in a clip moved earlier or later, rendered into a new clip in the next
// empty cell as one Undo step. Uses toneFrequency() of PitchCorrectClipTests.h.

// Half a second of silence, a 440 Hz note of 0.4 s, 0.5 s of silence, a 330 Hz note of 0.4 s, half a second of silence.
static std::shared_ptr<alien::SessionAudioClip> spacedNotesClip(int channels) {
    const double rate = 48000.0;
    auto clip = std::make_shared<alien::SessionAudioClip>();
    clip->sampleRate = rate; clip->channels = channels;
    clip->frames = static_cast<std::size_t>(2.3 * rate);
    clip->left.assign(clip->frames, 0.0f);
    const auto put = [&](double at, double hz) {
        const auto from = static_cast<std::size_t>(at * rate);
        for (std::size_t i = 0; i < static_cast<std::size_t>(0.4 * rate); ++i)
            clip->left[from + i] = static_cast<float>(0.4 * std::sin(2.0 * 3.141592653589793 * hz * static_cast<double>(i) / rate));
    };
    put(0.5, 440.0); put(1.4, 330.0);
    if (channels == 2) clip->right = clip->left;
    clip->buildWaveform();
    return clip;
}
static double peakBetween(const alien::SessionAudioClip& clip, std::size_t from, std::size_t to) {
    double peak = 0.0;
    for (std::size_t i = from; i < to; ++i) peak = std::max(peak, static_cast<double>(std::abs(clip.left[i])));
    return peak;
}

static void noteTimingEditChecks() {
    namespace cmd = alien::command;
    namespace pn = alien::pitch_notes;
    const auto input = spacedNotesClip(2);
    const auto notes = pn::detect(*input);
    require(notes.size() == 2, "two spaced notes are found");
    if (notes.size() != 2) return;
    const std::int64_t later = 12000;   // a quarter of a second
    // A note's bounds take in the whole sound, so an edit leaves no sliver of it behind (within 10 ms outside it).
    require(notes[0].start <= 24000 && notes[0].start >= 23520 && notes[1].start <= 67200 && notes[1].start >= 66720, "a note starts where its sound starts");
    require(notes[0].end >= 43200 && notes[0].end <= 43680 && notes[1].end >= 86400 && notes[1].end <= 86880, "and ends where it ends");
    {
        const auto moved = pn::renderTiming(*input, {{notes[0].start, notes[0].end, later}});
        require(moved && peakBetween(*moved, 0, 30000) < 1e-6, "moving a note leaves nothing of it behind");
    }

    // Render: the first note moves a quarter second later; where it was is silent, and it keeps its pitch and length.
    const auto out = pn::renderTiming(*input, {{notes[0].start, notes[0].end, later}});
    require(out && out->valid() && out->frames == input->frames && out->channels == 2 && out->sampleRate == 48000.0, "the same rate, channels and length");
    if (out) {
        require(peakBetween(*out, 24500, 27000) < 1e-6, "the place the note left is silent");
        require(peakBetween(*out, 33000, 40000) > 0.35 && std::abs(toneFrequency(*out, 33000, 40000, 0) - 440.0) < 2.0 && std::abs(toneFrequency(*out, 33000, 40000, 1) - 440.0) < 2.0, "the note sounds later at its own pitch on both sides");
        double same = 0.0;
        for (std::size_t i = notes[1].start; i < notes[1].end; ++i) same = std::max(same, static_cast<double>(std::abs(out->left[i] - input->left[i])));
        require(same == 0.0, "the other note is untouched, sample for sample");
        // A note moved earlier too, and a move of nothing changes nothing.
        const auto both = pn::renderTiming(*input, {{notes[0].start, notes[0].end, -12000}, {notes[1].start, notes[1].end, 6000}});
        require(both && peakBetween(*both, 14000, 28000) > 0.3 && peakBetween(*both, 34000, 40000) < 1e-6 && peakBetween(*both, 68500, 71500) < 1e-6 && peakBetween(*both, 76000, 80000) > 0.3, "notes can move earlier and later in one edit");
        const auto none = pn::renderTiming(*input, {{notes[0].start, notes[0].end, 0}});
        require(none && none->left == input->left && none->right == input->right, "a zero move changes nothing");
    }
    // Length: the first note half as long again, then half as long; its pitch and level stay.
    const auto length = static_cast<std::int64_t>(notes[0].end - notes[0].start);
    const auto longer = pn::renderTiming(*input, {{notes[0].start, notes[0].end, 0, length / 2}});
    require(longer && longer->frames == input->frames, "a longer note keeps the clip's length");
    if (longer) {
        const auto end = static_cast<std::size_t>(static_cast<std::int64_t>(notes[0].end) + length / 2);
        for (std::size_t at = notes[0].start + 1000; at + 2000 < end; at += 2000)
            require(peakBetween(*longer, at, at + 2000) > 0.33, "the longer note sounds all the way");
        require(std::abs(toneFrequency(*longer, notes[0].start + 1000, end - 1000, 0) - 440.0) < 3.0 && std::abs(toneFrequency(*longer, notes[0].start + 1000, end - 1000, 1) - 440.0) < 3.0, "at its own pitch on both sides");
        require(peakBetween(*longer, end + 200, notes[1].start) < 1e-6, "and stops at its new end");
        double same = 0.0;
        for (std::size_t i = notes[1].start; i < notes[1].end; ++i) same = std::max(same, static_cast<double>(std::abs(longer->left[i] - input->left[i])));
        require(same == 0.0, "the other note is untouched by a length change");
    }
    const auto shorter = pn::renderTiming(*input, {{notes[0].start, notes[0].end, 12000, -length / 2}});
    require(shorter != nullptr, "a shorter, later note renders");
    if (shorter) {
        const auto from = notes[0].start + 12000, end = from + static_cast<std::size_t>(length - length / 2);
        require(std::abs(toneFrequency(*shorter, from + 500, end - 500, 0) - 440.0) < 3.0 && peakBetween(*shorter, from + 500, end - 500) > 0.33, "it sounds in its new place");
        require(peakBetween(*shorter, notes[0].start, from) < 1e-6 && peakBetween(*shorter, end, notes[1].start) < 1e-6, "and nowhere else");
    }
    require(!pn::renderTiming(*input, {{notes[0].start, notes[0].end, 0, length + 10}}), "more than twice as long is refused");
    require(!pn::renderTiming(*input, {{notes[0].start, notes[0].end, 0, -length / 2 - 10}}), "less than half as long is refused");
    require(!pn::renderTiming(*input, {{notes[1].start, notes[1].end, 40000, static_cast<std::int64_t>(notes[1].end - notes[1].start)}}), "stretching past the end of the clip is refused");
    require(!pn::renderTiming(*input, {{notes[0].start, notes[0].end, 24000, length}, {notes[1].start, notes[1].end, 0}}), "a stretched note may not cross another moved one");

    require(!pn::renderTiming(*input, {{notes[0].start, notes[0].end, 49000}}), "more than a second is refused");
    require(!pn::renderTiming(*input, {{notes[0].start, notes[0].end, -static_cast<std::int64_t>(notes[0].start) - 1}}), "before the start of the clip is refused");
    require(!pn::renderTiming(*input, {{notes[1].start, notes[1].end, static_cast<std::int64_t>(input->frames)}}), "past the end of the clip is refused");
    require(!pn::renderTiming(*input, {{notes[0].start, notes[0].end, 40000}, {notes[1].start, notes[1].end, 0}}), "moved notes may not cross");
    require(!pn::renderTiming(*input, {{100, 50, 1}}) && !pn::renderTiming(*input, {{0, 100, 1}, {50, 200, 1}}), "empty and overlapping edits are refused");

    // The command.
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-note-timing-test");
    folder.deleteRecursively();
    require(cmd::installDecodedAudio(c, folder.getSiblingFile("note-timing-source.wav"), 0, 0, input).ok, "an audio clip");
    require(commands.execute(cmd::CreateClip{0, 1}).changed, "the cell below is taken");
    c.markAsNewBaseline();
    require(!cmd::editNoteTiming(c, 0, 0, folder, {{0, 100, 480000}}).result.ok, "too large a move is refused");
    const auto onto = cmd::editNoteTiming(c, 0, 0, folder, {{notes[0].start, notes[0].end, 44000}});
    require(!onto.result.ok && onto.result.error.contains("another note"), "a note may not land on one that stays");
    const auto grownOnto = cmd::editNoteTiming(c, 0, 0, folder, {{notes[0].start, notes[0].end, 24000, static_cast<std::int64_t>(notes[0].end - notes[0].start)}});
    require(!grownOnto.result.ok && grownOnto.result.error.contains("another note"), "a lengthened note may not land on one that stays");
    const auto made = cmd::editNoteTiming(c, 0, 0, folder, {{notes[0].start, notes[0].end, later}});
    const auto& d = c.document();
    require(made.result.ok && made.result.changed && made.scene == 2 && c.undoLabel() == "Edit note timing", "the edited copy goes to the next empty cell, as one Undo step");
    const auto copy = d.clip(0, 2);
    require(copy.audio && copy.audio->frames == input->frames && peakBetween(*copy.audio, 24500, 27000) < 1e-3 && peakBetween(*copy.audio, 33000, 40000) > 0.3, "the copy has the note a quarter second later");
    require(made.file.existsAsFile() && made.file.getParentDirectory() == folder && copy.audioFilePath == made.file.getFullPathName(), "saved as a WAV in the folder");
    require(d.clip(0, 0).audio == input, "the original is untouched");
    require(c.undo() && !d.cellClip(0, 2), "one Undo removes the copy");
    require(!cmd::editNoteTiming(c, 0, 1, folder, {}).result.ok, "a MIDI clip has no audio to edit");
    folder.deleteRecursively();
    std::cout << "PASS: note timing editing" << std::endl;
}

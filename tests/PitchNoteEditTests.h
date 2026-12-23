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

// A tone whose pitch swings `depth` semitones either way around 440 Hz, 5.5 times a second, for two seconds.
static std::shared_ptr<alien::SessionAudioClip> vibratoClip(double depth) {
    auto clip = sineClip(48000.0, 440.0, 2.0, 1);
    double phase = 0.0;
    for (std::size_t i = 0; i < clip->frames; ++i) {
        clip->left[i] = static_cast<float>(0.4 * std::sin(phase));
        phase += 2.0 * 3.141592653589793 * 440.0 * std::exp2(depth * std::sin(2.0 * 3.141592653589793 * 5.5 * static_cast<double>(i) / 48000.0) / 12.0) / 48000.0;
    }
    clip->buildWaveform();
    return clip;
}

// Half the swing of a note's pitch curve, in semitones, leaving out its first and last 50 ms.
static double curveSwing(const alien::pitch_notes::Note& note) {
    if (note.curve.size() < 30) return -1.0;
    const auto range = std::minmax_element(note.curve.begin() + 10, note.curve.end() - 10);
    return 0.5 * (*range.second - *range.first);
}

// A voice-like tone: harmonics of `f0` under a resonance (formant) at 1000 Hz.
static std::shared_ptr<alien::SessionAudioClip> formantClip(double f0) {
    auto clip = sineClip(48000.0, f0, 1.0, 1);
    for (std::size_t i = 0; i < clip->frames; ++i) {
        double sum = 0.0;
        for (int k = 1; k <= 15; ++k) sum += std::exp(-0.5 * std::pow((k * f0 - 1000.0) / 250.0, 2.0)) * std::sin(2.0 * 3.141592653589793 * k * f0 * static_cast<double>(i) / 48000.0);
        clip->left[i] = static_cast<float>(0.2 * sum);
    }
    clip->buildWaveform();
    return clip;
}

// The amplitude-weighted mean frequency of the harmonics of `f0` up to 3 kHz, between 0.25 and 0.75 seconds.
static double harmonicCentre(const alien::SessionAudioClip& clip, double f0) {
    double weighted = 0.0, total = 0.0;
    for (int k = 1; k * f0 < 3000.0; ++k) {
        double re = 0.0, im = 0.0;
        for (std::size_t i = 12000; i < 36000; ++i) {
            const double angle = 2.0 * 3.141592653589793 * k * f0 * static_cast<double>(i) / 48000.0;
            re += clip.sampleAt(0, i) * std::cos(angle); im += clip.sampleAt(0, i) * std::sin(angle);
        }
        const double size = std::hypot(re, im);
        weighted += size * k * f0; total += size;
    }
    return total > 0.0 ? weighted / total : 0.0;
}

static void pitchNoteCurveChecks() {
    namespace pn = alien::pitch_notes;
    // A wide vibrato is still one note, and its curve is kept.
    const auto wide = vibratoClip(0.8);
    const auto wideNotes = pn::detect(*wide);
    require(wideNotes.size() == 1, "a vibrato of 80 cents either way is one note");
    if (wideNotes.size() == 1) require(std::abs(curveSwing(wideNotes[0]) - 0.8) < 0.15 && std::abs(wideNotes[0].midi - 69.0) < 0.2, "the note keeps its pitch curve");

    const auto input = vibratoClip(0.4);
    const auto notes = pn::detect(*input);
    require(notes.size() == 1, "one note with vibrato");
    if (notes.size() == 1) {
        const auto depth = [&](double factor) {
            const auto out = pn::render(*input, {{notes[0].start, notes[0].end, 0.0, factor}});
            const auto found = out ? pn::detect(*out) : std::vector<pn::Note>{};
            const double swing = found.size() == 1 ? curveSwing(found[0]) : -1.0;
            if (found.size() == 1) require(std::abs(found[0].midi - 69.0) < 0.2, "changing the depth keeps the note's pitch");
            std::cout << "vibrato depth " << factor << ": swing " << swing << " st in " << found.size() << " note(s)" << std::endl;
            return swing;
        };
        const double flat = depth(0.0), doubled = depth(2.0);
        require(flat >= 0.0 && flat < 0.1, "no depth leaves the note flat");
        require(std::abs(doubled - 0.8) < 0.15, "double depth doubles the swing");
        require(!pn::render(*input, {{notes[0].start, notes[0].end, 0.0, 2.5}}) && !pn::render(*input, {{notes[0].start, notes[0].end, 0.0, -0.1}}), "depth outside 0 to 200% is refused");
    }

    // Shifting keeps the formant where it was (resampling would move it to 1335 Hz).
    const auto voice = formantClip(200.0);
    const auto shifted = pn::render(*voice, {{0, voice->frames, 5.0}});
    require(shifted != nullptr, "the voice renders");
    if (shifted) {
        const double up = 200.0 * std::exp2(5.0 / 12.0), centre = harmonicCentre(*shifted, up);
        std::cout << "formant centre " << harmonicCentre(*voice, 200.0) << " Hz before, " << centre << " Hz five semitones up" << std::endl;
        require(centre > 880.0 && centre < 1120.0, "the formant stays put");
        const auto found = pn::detect(*shifted);
        require(found.size() == 1 && std::abs(found[0].midi - (69.0 + 12.0 * std::log2(up / 440.0))) < 0.15, "and the pitch moves");
    }

    // Formants on their own: the resonance moves, the pitch and the level stay.
    const auto level = [](const alien::SessionAudioClip& clip) {
        double sum = 0.0;
        for (std::size_t i = 12000; i < 36000; ++i) sum += clip.sampleAt(0, i) * static_cast<double>(clip.sampleAt(0, i));
        return 10.0 * std::log10(sum / 24000.0);
    };
    const auto formantMove = [&](double f0, double semitones, double formant) {
        const auto from = formantClip(f0);
        const auto out = pn::render(*from, {{0, from->frames, semitones, 1.0, formant}});
        require(out != nullptr && out->frames == from->frames, "a formant move renders at the same length");
        if (!out) return;
        const double pitch = f0 * std::exp2(semitones / 12.0), wanted = 1000.0 * std::exp2(formant / 12.0);
        const double centre = harmonicCentre(*out, pitch), change = level(*out) - level(*from);
        const auto found = pn::detect(*out);
        std::cout << "formant " << formant << " st at " << f0 << " Hz moved " << semitones << " st: centre " << centre << " Hz (wanted " << wanted << "), level " << change << " dB" << std::endl;
        require(std::abs(centre / wanted - 1.0) < 0.12, "the formant moves by its own semitones");
        require(found.size() == 1 && std::abs(found[0].midi - (69.0 + 12.0 * std::log2(pitch / 440.0))) < 0.15, "and the pitch is the one asked for");
        require(std::abs(change) < 3.0, "and the level stays");
    };
    formantMove(200.0, 0.0, 5.0); formantMove(200.0, 0.0, -5.0); formantMove(130.0, 0.0, 5.0); formantMove(200.0, 4.0, -4.0); formantMove(200.0, -4.0, 4.0);
    require(!pn::render(*voice, {{0, voice->frames, 0.0, 1.0, 12.5}}) && !pn::render(*voice, {{0, voice->frames, 0.0, 1.0, std::nan("")}}), "formants past twelve semitones are refused");
    {
        const auto same = pn::render(*voice, {{0, voice->frames, 0.0, 1.0, 0.0}});
        require(same && std::equal(same->left.begin(), same->left.end(), voice->left.begin()), "no move at all leaves every sample");
        // Sound near the top of the band does not fold back down when the formants go up.
        const auto high = sineClip(48000.0, 200.0, 1.0, 1);
        for (std::size_t i = 0; i < high->frames; ++i) high->left[i] += static_cast<float>(0.2 * std::sin(2.0 * 3.141592653589793 * 17000.0 * static_cast<double>(i) / 48000.0));
        const auto up = pn::render(*high, {{0, high->frames, 0.0, 1.0, 12.0}});
        double top = 0.0;   // 17 kHz an octave up folds to 14 kHz
        for (int hz = 13000; hz <= 15000; hz += 200) {
            double re = 0.0, im = 0.0;
            for (std::size_t i = 12000; i < 36000 && up; ++i) { const double a = 2.0 * 3.141592653589793 * hz * static_cast<double>(i) / 48000.0; re += up->left[i] * std::cos(a); im += up->left[i] * std::sin(a); }
            top = std::max(top, std::hypot(re, im) / 12000.0);
        }
        std::cout << "folded top " << top << std::endl;
        require(up && top < 0.005, "nothing folds back");
    }
    std::cout << "PASS: pitch curves, vibrato depth and formants" << std::endl;
}

static void pitchNoteEditChecks() {
    pitchNoteCurveChecks();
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

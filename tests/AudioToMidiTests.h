#pragma once
#include "StreamedCopy.h"
#include "ChordDetectAudio.h"
// Audio to MIDI, melody (CONV-01 part 1): a monophonic recording's pitch becomes MIDI notes; the command writes them
// as a MIDI clip in the next empty cell of the track, as one Undo step.
static std::shared_ptr<alien::SessionAudioClip> melodyClip(double rate, const std::vector<std::tuple<double, double, double>>& parts, double vibratoCents = 0.0) {
    // parts: (frequency, start seconds, length seconds); 0 Hz is silence.
    double total = 0.0;
    for (const auto& [f, start, length] : parts) total = std::max(total, start + length);
    auto clip = std::make_shared<alien::SessionAudioClip>();
    clip->sampleRate = rate; clip->channels = 1; clip->frames = static_cast<std::size_t>(total * rate); clip->left.assign(clip->frames, 0.0f);
    double phase = 0.0;
    for (std::size_t i = 0; i < clip->frames; ++i) {
        const double t = static_cast<double>(i) / rate;
        for (const auto& [f, start, length] : parts)
            if (f > 0.0 && t >= start && t < start + length) {
                const double wobble = std::exp2(vibratoCents / 1200.0 * std::sin(2.0 * 3.141592653589793 * 5.5 * t));
                phase += 2.0 * 3.141592653589793 * f * wobble / rate;
                clip->left[i] = static_cast<float>(0.4 * std::sin(phase) + 0.15 * std::sin(2.0 * phase));
            }
    }
    clip->buildWaveform();
    return clip;
}

// A synthesized drum loop at 48 kHz: kicks on 0 and 1 s, snares on 0.5 and 1.5 s, closed hi-hats every quarter second.
static std::shared_ptr<alien::SessionAudioClip> drumLoop() {
    const double rate = 48000.0;
    auto clip = std::make_shared<alien::SessionAudioClip>();
    clip->sampleRate = rate; clip->channels = 1; clip->frames = static_cast<std::size_t>(2.0 * rate); clip->left.assign(clip->frames, 0.0f);
    std::uint32_t seed = 99;
    const auto noise = [&] { seed = seed * 1664525u + 1013904223u; return static_cast<double>(seed >> 8) / 8388608.0 - 1.0; };
    const auto add = [&](double at, double seconds, const std::function<double(double)>& voice) {
        for (std::size_t i = static_cast<std::size_t>(at * rate); i < clip->frames && i < static_cast<std::size_t>((at + seconds) * rate); ++i)
            clip->left[i] += static_cast<float>(voice(static_cast<double>(i) / rate - at));
    };
    for (const double t : {0.0, 1.0}) {   // kick: a sine falling from 150 to 50 Hz
        double phase = 0.0;
        add(t, 0.3, [&](double x) { phase += 2.0 * 3.141592653589793 * (50.0 + 100.0 * std::exp(-x / 0.03)) / rate; return 0.8 * std::exp(-x / 0.15) * std::sin(phase); });
    }
    for (const double t : {0.5, 1.5})   // snare: a noise burst and a 200 Hz body
        add(t, 0.25, [&](double x) { return std::exp(-x / 0.08) * (0.45 * noise() + 0.3 * std::sin(2.0 * 3.141592653589793 * 200.0 * x)); });
    for (int k = 0; k < 8; ++k) {   // hi-hat: twice-differenced noise (all highs), very short
        double a = 0.0, b = 0.0;
        add(k * 0.25, 0.06, [&](double x) { const double n = noise(); const double d1 = n - a; a = n; const double d2 = d1 - b; b = d1; return 0.12 * std::exp(-x / 0.02) * d2; });
    }
    clip->buildWaveform();
    return clip;
}

// C major over a low C for two bars at 120 BPM (4 s), then A minor over a low A, at 48 kHz.
static std::shared_ptr<alien::SessionAudioClip> progressionClip() {
    const double rate = 48000.0;
    auto chords = std::make_shared<alien::SessionAudioClip>();
    chords->sampleRate = rate; chords->channels = 1; chords->frames = static_cast<std::size_t>(8.0 * rate); chords->left.assign(chords->frames, 0.0f);
    const auto tone = [](int midi) { return 440.0 * std::exp2((midi - 69) / 12.0); };
    for (std::size_t i = 0; i < chords->frames; ++i) {
        const double t = static_cast<double>(i) / rate;
        double v = 0.0;
        for (const int p : t < 4.0 ? std::vector<int>{48, 60, 64, 67} : std::vector<int>{45, 57, 60, 64})
            v += 0.12 * std::sin(2.0 * 3.141592653589793 * tone(p) * t);
        chords->left[i] = static_cast<float>(v);
    }
    chords->buildWaveform();
    return chords;
}

static void audioToMidiChecks() {
    namespace a2m = alien::audio_to_midi;
    // A4 for half a second, C5 for half a second, a quarter second of silence, then E4 with a gentle vibrato.
    const auto clip = melodyClip(48000.0, {{440.0, 0.0, 0.5}, {523.25, 0.5, 0.5}, {0.0, 1.0, 0.25}, {329.63, 1.25, 0.5}}, 25.0);
    const auto notes = a2m::detect(*clip);
    if (notes.size() != 3) std::cout << "notes found: " << notes.size() << std::endl;
    require(notes.size() == 3, "three notes are found");
    if (notes.size() == 3) {
        require(notes[0].pitch == 69 && notes[1].pitch == 72 && notes[2].pitch == 64, "A4, C5 and E4");
        require(std::abs(notes[0].start - 0.0) < 0.06 && std::abs(notes[1].start - 0.5) < 0.06 && std::abs(notes[2].start - 1.25) < 0.06,
                "each starts where it was played (within 60 ms)");
        require(std::abs(notes[0].length - 0.5) < 0.1 && std::abs(notes[2].length - 0.5) < 0.1, "and lasts about as long");
    }
    require(a2m::detect(*melodyClip(44100.0, {{110.0, 0.0, 1.0}})).size() == 1 && a2m::detect(*melodyClip(44100.0, {{110.0, 0.0, 1.0}}))[0].pitch == 45,
            "a low A2 at 44.1 kHz");
    require(a2m::detect(*melodyClip(48000.0, {{0.0, 0.0, 1.0}})).empty(), "silence has no melody");
    {   // At 120 BPM a second is 8 steps; the clip is the whole bars it needs.
        bool truncated = true;
        const auto pattern = a2m::toPattern({{0.0, 0.5, 69, 0.8f}, {1.25, 0.5, 64, 0.6f}}, 120.0, truncated);
        require(!truncated && pattern.loopSteps == 16 && pattern.notes.size() == 2 && pattern.notes[0].startStep == 0.0 && pattern.notes[0].lengthSteps == 4.0
                && pattern.notes[1].startStep == 10.0, "notes land on steps at the project tempo, in a one-bar clip");
        const auto longOne = a2m::toPattern({{0.0, 0.5, 69, 0.8f}, {40.0, 0.5, 64, 0.8f}}, 120.0, truncated);
        require(truncated && longOne.loopSteps == 256 && longOne.notes.size() == 1, "past 16 bars notes are left out, and it says so");
    }

    // Drums: two kicks, two snares, and the six hi-hats not hidden under a snare's noise, each within 15 ms.
    {
        const auto hits = a2m::detectDrums(*drumLoop());
        const auto at = [&](int pitch) { std::vector<double> t; for (const auto& h : hits) if (h.pitch == pitch) t.push_back(h.start); return t; };
        const auto close = [](const std::vector<double>& got, const std::vector<double>& want) {
            if (got.size() != want.size()) return false;
            for (std::size_t i = 0; i < got.size(); ++i) if (std::abs(got[i] - want[i]) > 0.015) return false;
            return true;
        };
        const auto kicks = at(a2m::kickNote), snares = at(a2m::snareNote), hats = at(a2m::hatNote);
        if (!close(kicks, {0.0, 1.0}) || !close(snares, {0.5, 1.5}) || !close(hats, {0.0, 0.25, 0.75, 1.0, 1.25, 1.75}))
            for (const auto& h : hits) std::cout << "hit " << h.pitch << " at " << h.start << " v " << h.velocity << std::endl;
        require(close(kicks, {0.0, 1.0}), "the kicks, on time");
        require(close(snares, {0.5, 1.5}), "the snares, on time (not mistaken for hi-hats)");
        require(close(hats, {0.0, 0.25, 0.75, 1.0, 1.25, 1.75}), "the hi-hats, including those with a kick");
        require(a2m::detectDrums(*melodyClip(48000.0, {{0.0, 0.0, 1.0}})).empty(), "silence has no hits");
    }

    // Chords from audio (CONV-03 part 2): two bars of C major over a low C, then two of A minor over a low A, at 120 BPM.
    {
        const auto chords = progressionClip();
        alien::timeline::Timeline song;
        require(song.setLengthBars(8), "an eight-bar song");
        alien::timeline::Region region;
        region.start = 0; region.length = 4 * alien::timeline::ticksPerBar;
        const auto heard = alien::chord_detect::audioRegionNotes(region, *chords, song);
        require(heard.has_value() && !heard->empty(), "the audio's pitches are heard");
        const auto found = heard ? alien::chord_detect::detectRange(*heard, 0, 4 * alien::timeline::ticksPerBar, song.meterMap())
                                 : std::vector<alien::chord_detect::Chord>{};
        if (found.size() != 2) for (const auto& c : found) std::cout << "chord " << c.root << " " << static_cast<int>(c.quality) << " " << c.start << "-" << c.end << std::endl;
        require(found.size() == 2 && found[0].root == 0 && found[0].quality == alien::ChordType::major && found[0].start == 0 && found[0].end == 2 * alien::timeline::ticksPerBar
                && found[1].root == 9 && found[1].quality == alien::ChordType::minor && found[1].end == 4 * alien::timeline::ticksPerBar,
                "C major for two bars, then A minor");
        // From disk: the same notes, for a region that starts late in the clip and for one that goes round it.
        const auto same = [&](const alien::timeline::Region& r, bool good = true) {
            const auto disk = alien::chord_detect::audioRegionNotes(r, *alien::test::streamedCopy(chords, good), song);
            const auto memory = alien::chord_detect::audioRegionNotes(r, *chords, song);
            if (!disk || !memory || disk->size() != memory->size()) return false;
            for (std::size_t i = 0; i < disk->size(); ++i)
                if ((*disk)[i].start != (*memory)[i].start || (*disk)[i].pitch != (*memory)[i].pitch || (*disk)[i].velocity != (*memory)[i].velocity) return false;
            return true;
        };
        auto late = region; late.length = 2 * alien::timeline::ticksPerBar; late.audioOffset = 3.3;
        auto round = region; round.length = 8 * alien::timeline::ticksPerBar; round.loopSource = true;
        require(same(region) && same(late) && same(round), "a streamed clip gives the notes the decoded one gives");
        require(!same(region, false), "a file that cannot be read gives nothing");
        {
            alien::timeline::Timeline longSong;
            require(longSong.setLengthBars(400), "a long song");
            auto whole = round; whole.length = 400 * alien::timeline::ticksPerBar;   // 800 s at 120 BPM
            require(!alien::chord_detect::audioRegionNotes(whole, *alien::test::streamedCopy(chords), longSong), "more than ten minutes of a streamed clip is refused");
        }
        auto reversed = region; reversed.reversed = true;
        require(!alien::chord_detect::audioRegionNotes(reversed, *chords, song), "a reversed region is not read");
        require(!alien::chord_detect::audioRegionNotes(region, *melodyClip(48000.0, {{0.0, 0.0, 8.0}}), song), "silence names nothing");
    }

    // The command: the melody of the audio clip in track 1, scene 1 goes to the next empty cell.
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto path = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("audio-to-midi-test.wav");
    require(cmd::installDecodedAudio(c, path, 0, 0, clip).ok, "an audio clip");
    require(commands.execute(cmd::CreateClip{0, 1}).changed, "the cell below is taken");
    c.markAsNewBaseline();
    const auto made = cmd::audioToMidi(c, 0, 0);
    const auto& d = c.document();
    require(made.result.ok && made.result.changed && made.scene == 2 && made.notes == 3 && c.undoLabel() == "Audio to MIDI", "the melody goes to the next empty cell, as one Undo step");
    require(d.clip(0, 2).notes().notes.size() == 3 && d.clip(0, 2).notes().loopSteps == 16 && d.clip(0, 0).audio == clip, "a one-bar MIDI clip; the audio stays");
    require(c.undo() && !d.cellClip(0, 2), "one Undo removes it");
    require(!cmd::audioToMidi(c, 0, 1).result.ok, "a MIDI clip has no audio to read");
    {
        const auto drums = drumLoop();
        require(cmd::installDecodedAudio(c, path.getSiblingFile("drum-groove-test.wav"), 0, 0, drums).ok,
                "install the drum source");
        const int before = d.channelRack.patternCount;
        const auto madeGroove = cmd::drumsToRackGroove(c, d.clip(0, 0));
        require(madeGroove.ok && madeGroove.changed && d.channelRack.patternCount == before + 1
                && c.undoLabel() == "Drums to Channel Rack", "create one undoable rack groove");
        const auto& rack = d.channelRack;
        const auto& groove = rack.pattern(rack.selectedPattern);
        require(groove.length == 16 && d.clip(0, 0).audio == drums, "keep a one-bar loop and preserve the source audio");
        const auto checkRow = [&](alien::rack_groove::Role role, std::initializer_list<int> expected) {
            for (int channel = 0; channel < rack.channelCount; ++channel) {
                if (alien::rack_groove::classify(rack, channel) != static_cast<int>(role)) continue;
                std::vector<int> steps;
                for (int step = 0; step < groove.length; ++step)
                    if (groove.steps[static_cast<std::size_t>(channel)][static_cast<std::size_t>(step)].on) steps.push_back(step);
                return steps == std::vector<int>(expected);
            }
            return false;
        };
        require(checkRow(alien::rack_groove::Role::kick, {0, 8})
                && checkRow(alien::rack_groove::Role::snare, {4, 12})
                && checkRow(alien::rack_groove::Role::closedHat, {0, 2, 6, 8, 10, 14}),
                "place detected drums on the expected Rack rows and steps");
        require(c.undo() && d.channelRack.patternCount == before && d.clip(0, 0).audio == drums,
                "undo removes the groove without changing its source");
        require(!cmd::drumsToRackGroove(c, d.clip(0, 1)).ok && d.channelRack.patternCount == before,
                "a MIDI cell cannot create an audio groove");
    }
    // Chords to MIDI (CONV-01 part 3): the progression as block chords in the next empty cell of its track.
    {
        const auto progression = progressionClip();
        const auto chordPath = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("chords-to-midi-test.wav");
        require(cmd::installDecodedAudio(c, chordPath, 1, 0, progression).ok, "a progression in track 2");
        const auto made = cmd::chordsToMidi(c, 1, 0);
        const auto& p = d.clip(1, made.scene).notes();
        std::vector<int> first, second;
        for (std::size_t i = 0; i < p.notes.size(); ++i) (p.notes[i].startStep < 32.0 ? first : second).push_back(p.notes[i].pitch);
        std::sort(first.begin(), first.end()); std::sort(second.begin(), second.end());
        require(made.result.ok && made.scene == 1 && c.undoLabel() == "Chords to MIDI" && p.loopSteps == 64 && made.notes == 6,
                "a four-bar clip of six notes in the next empty cell, as one Undo step");
        require(first == std::vector<int>{48, 52, 55} && second == std::vector<int>{57, 60, 64}, "C major for two bars, then A minor, from the octave of C3");
        require(c.undo() && !d.cellClip(1, 1), "one Undo removes it");
        require(cmd::installDecodedAudio(c, chordPath.getSiblingFile("chords-to-midi-streamed.wav"), 1, 0, alien::test::streamedCopy(progression)).ok, "the progression, streamed");
        const auto streamed = cmd::chordsToMidi(c, 1, 0);
        require(streamed.result.ok && streamed.notes == 6 && c.undo(), "a streamed clip gives the same six notes");
    }
    std::cout << "PASS: audio to MIDI (melody)" << std::endl;
}

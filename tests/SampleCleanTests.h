#pragma once
#include "SampleCleanRender.h"
// REQ-20 slice 1: Clean sample. A Session audio clip rendered offline through the stock cleanup chain into a new clip
// (saved as a WAV) in the next empty cell of its track, as one Undo step. Needs sineClip() from PitchCorrectClipTests.h.

static std::shared_ptr<alien::SessionAudioClip> noisyClip(double rate, int channels) {
    // 1.5 s of a 1 kHz tone with a 30 Hz rumble and a DC offset, then 1.5 s of quiet hiss on the same offset.
    auto clip = std::make_shared<alien::SessionAudioClip>();
    clip->sampleRate = rate; clip->channels = channels; clip->frames = static_cast<std::size_t>(3.0 * rate);
    clip->left.resize(clip->frames);
    std::uint32_t seed = 12345u;
    const double twoPi = 2.0 * 3.141592653589793;
    for (std::size_t i = 0; i < clip->frames; ++i) {
        const double t = static_cast<double>(i) / rate;
        double v = 0.1;
        if (t < 1.5) v += 0.3 * std::sin(twoPi * 1000.0 * t) + 0.2 * std::sin(twoPi * 30.0 * t);
        else {
            seed = seed * 1664525u + 1013904223u;
            v += 0.002 * (static_cast<double>(seed >> 8) / 8388608.0 - 1.0);
        }
        clip->left[i] = static_cast<float>(v);
    }
    if (channels == 2) clip->right = clip->left;
    clip->buildWaveform();
    return clip;
}

// Root mean square of one channel between two frames, after removing that stretch's own mean.
static double stretchRms(const alien::SessionAudioClip& clip, std::size_t from, std::size_t to) {
    double mean = 0.0;
    for (std::size_t i = from; i < to; ++i) mean += clip.sampleAt(0, i);
    mean /= static_cast<double>(to - from);
    double sum = 0.0;
    for (std::size_t i = from; i < to; ++i) { const double v = clip.sampleAt(0, i) - mean; sum += v * v; }
    return std::sqrt(sum / static_cast<double>(to - from));
}

// Amplitude of one frequency in a stretch (a single-bin correlation).
static double binAmplitude(const alien::SessionAudioClip& clip, double hz, std::size_t from, std::size_t to) {
    double re = 0.0, im = 0.0;
    for (std::size_t i = from; i < to; ++i) {
        const double w = 2.0 * 3.141592653589793 * hz * static_cast<double>(i) / clip.sampleRate;
        re += clip.sampleAt(0, i) * std::cos(w); im += clip.sampleAt(0, i) * std::sin(w);
    }
    return 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(to - from);
}

static void sampleCleanChecks() {
    namespace cmd = alien::command;
    namespace sc = alien::sample_clean;
    // The render.
    {
        const auto input = noisyClip(48000.0, 2);
        const auto out = sc::renderClip(*input, sc::Preset::speech);
        require(out && out->valid() && out->frames == input->frames && out->channels == 2 && out->sampleRate == 48000.0, "the same rate, channels and length");
        // The offset goes: the quiet hiss no longer rides on 0.1.
        double mean = 0.0;
        for (std::size_t i = 120000; i < 140000; ++i) mean += out->sampleAt(0, i);
        mean /= 20000.0;
        require(std::abs(mean) < 0.01, "the DC offset is removed");
        // The rumble drops by at least 12 dB and the tone stays within 4 dB.
        const double rumbleBefore = binAmplitude(*input, 30.0, 24000, 72000), rumbleAfter = binAmplitude(*out, 30.0, 24000, 72000);
        require(rumbleAfter < rumbleBefore * 0.25, "the 30 Hz rumble is cut");
        const double toneBefore = binAmplitude(*input, 1000.0, 24000, 72000), toneAfter = binAmplitude(*out, 1000.0, 24000, 72000);
        require(toneAfter > toneBefore * 0.63 && toneAfter < toneBefore * 1.6, "the 1 kHz tone keeps about its level");
        // Quiet hiss under the gate threshold is turned down.
        require(stretchRms(*out, 84000, 140000) < stretchRms(*input, 84000, 140000) * 0.5, "quiet hiss between the sounds is gated");
        // Nothing leaves the ceiling (-1 dB).
        float peak = 0.0f;
        for (std::size_t i = 0; i < out->frames; ++i) peak = std::max(peak, std::max(std::abs(out->sampleAt(0, i)), std::abs(out->sampleAt(1, i))));
        require(peak <= 0.8913f, "the peak stays under the ceiling");
        // The music preset has no gate, so the hiss is not turned down.
        const auto music = sc::renderClip(*input, sc::Preset::musicGentle);
        require(music && stretchRms(*music, 84000, 140000) > stretchRms(*input, 84000, 140000) * 0.5, "Music (gentle) leaves quiet passages alone");
        // Mono stays mono; an empty clip, a clip with no rate, and one past the length budget are refused.
        const auto mono = sc::renderClip(*noisyClip(44100.0, 1), sc::Preset::vocal);
        require(mono && mono->channels == 1 && mono->right.empty(), "mono stays mono");
        alien::SessionAudioClip empty;
        require(!sc::renderClip(empty, sc::Preset::speech), "no audio, no render");
        auto longClip = std::make_shared<alien::SessionAudioClip>();
        longClip->sampleRate = 8000.0; longClip->channels = 1; longClip->frames = static_cast<std::size_t>(130.0 * 8000.0);
        longClip->left.assign(longClip->frames, 0.0f);
        require(!sc::renderClip(*longClip, sc::Preset::speech), "past two minutes is refused");
    }

    // The command.
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-sample-clean-test");
    folder.deleteRecursively();
    const auto clip = noisyClip(48000.0, 1);
    require(cmd::installDecodedAudio(c, folder.getSiblingFile("sample-clean-source.wav"), 0, 0, clip).ok, "an audio clip");
    require(commands.execute(cmd::CreateClip{0, 1}).changed, "the cell below is taken");
    c.markAsNewBaseline();
    const auto made = cmd::cleanSampleClip(c, 0, 0, folder, sc::Preset::speech);
    const auto& d = c.document();
    require(made.result.ok && made.result.changed && made.scene == 2 && c.undoLabel() == "Clean sample", "the cleaned copy goes to the next empty cell, as one Undo step");
    const auto copy = d.clip(0, 2);
    require(copy.audio && copy.audio->frames == clip->frames && copy.audio != clip, "a new clip of the same length");
    require(made.file.existsAsFile() && made.file.getParentDirectory() == folder && copy.audioFilePath == made.file.getFullPathName(), "saved as a WAV in the folder");
    require(made.file.getFileName().contains("clean") && made.file != folder.getSiblingFile("sample-clean-source.wav"), "the new file is not the source file");
    require(d.clip(0, 0).audio == clip, "the original is untouched");
    require(c.undo() && !d.cellClip(0, 2), "one Undo removes the copy");
    require(!cmd::cleanSampleClip(c, 0, 1, folder, sc::Preset::speech).result.ok, "a MIDI clip has no audio to clean");
    require(!cmd::cleanSampleClip(c, 0, 5, folder, sc::Preset::speech).result.ok, "an empty cell is refused");
    folder.deleteRecursively();
    std::cout << "PASS: clean sample" << std::endl;
}

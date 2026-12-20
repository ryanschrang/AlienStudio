#pragma once
#include "DenoiseRender.h"
// REQ-20 slice 2: profile denoise. A quiet stretch of a clip names the noise; the clip is rendered with that spectrum taken
// out into a new clip in the next empty cell, as one Undo step.

// 3 s of a 440 Hz tone (from 0.5 s on) over white noise that runs the whole time.
static std::shared_ptr<alien::SessionAudioClip> noisyToneClip(double rate, int channels) {
    auto clip = std::make_shared<alien::SessionAudioClip>();
    clip->sampleRate = rate; clip->channels = channels; clip->frames = static_cast<std::size_t>(3.0 * rate);
    clip->left.resize(clip->frames);
    std::uint32_t seed = 987654u;
    for (std::size_t i = 0; i < clip->frames; ++i) {
        seed = seed * 1664525u + 1013904223u;
        const double noise = 0.05 * (static_cast<double>(seed >> 8) / 8388608.0 - 1.0);
        const double t = static_cast<double>(i) / rate;
        clip->left[i] = static_cast<float>(noise + (t >= 0.5 ? 0.3 * std::sin(2.0 * 3.141592653589793 * 440.0 * t) : 0.0));
    }
    if (channels == 2) clip->right = clip->left;
    clip->buildWaveform();
    return clip;
}
static double denoiseRms(const alien::SessionAudioClip& clip, std::size_t from, std::size_t to) {
    double sum = 0.0;
    for (std::size_t i = from; i < to; ++i) { const double v = clip.sampleAt(0, i); sum += v * v; }
    return std::sqrt(sum / static_cast<double>(to - from));
}
static double denoiseBin(const alien::SessionAudioClip& clip, double hz, std::size_t from, std::size_t to) {
    double re = 0.0, im = 0.0;
    for (std::size_t i = from; i < to; ++i) {
        const double w = 2.0 * 3.141592653589793 * hz * static_cast<double>(i) / clip.sampleRate;
        re += clip.sampleAt(0, i) * std::cos(w); im += clip.sampleAt(0, i) * std::sin(w);
    }
    return 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(to - from);
}

static void denoiseChecks() {
    namespace cmd = alien::command;
    namespace dn = alien::denoise;
    // The render.
    {
        const auto input = noisyToneClip(48000.0, 2);
        const auto out = dn::renderClip(*input, 0, 24000, 0.6);
        require(out && out->valid() && out->frames == input->frames && out->channels == 2 && out->sampleRate == 48000.0, "the same rate, channels and length");
        const double before = denoiseRms(*input, 4800, 19200), after = denoiseRms(*out, 4800, 19200);
        if (after > before * 0.35) std::cout << "noise rms " << before << " -> " << after << std::endl;
        require(after < before * 0.35, "the noise-only stretch is at least 9 dB quieter");
        const double toneBefore = denoiseBin(*input, 440.0, 48000, 120000), toneAfter = denoiseBin(*out, 440.0, 48000, 120000);
        if (toneAfter < toneBefore * 0.85 || toneAfter > toneBefore * 1.1) std::cout << "tone " << toneBefore << " -> " << toneAfter << std::endl;
        require(toneAfter > toneBefore * 0.85 && toneAfter < toneBefore * 1.1, "the tone keeps its level");
        // Under the tone the noise is also turned down: a band away from 440 Hz.
        const double hissBefore = denoiseBin(*input, 5000.0, 48000, 120000), hissAfter = denoiseBin(*out, 5000.0, 48000, 120000);
        require(hissAfter < hissBefore + 0.001 || hissAfter < 0.01, "the hiss under the tone does not grow");
        // Silence in, silence out.
        auto silent = std::make_shared<alien::SessionAudioClip>();
        silent->sampleRate = 48000.0; silent->channels = 1; silent->frames = 48000; silent->left.assign(48000, 0.0f);
        const auto quiet = dn::renderClip(*silent, 0, 24000, 1.0);
        float peak = 0.0f;
        if (quiet) for (std::size_t i = 0; i < quiet->frames; ++i) peak = std::max(peak, std::abs(quiet->left[i]));
        require(quiet && peak < 1e-6f, "silence stays silent");
        require(!dn::renderClip(*input, 0, 2000, 0.6), "a noise stretch shorter than four frames is refused");
        require(!dn::renderClip(*input, 5000, 4000, 0.6), "a stretch that ends before it starts is refused");
        alien::SessionAudioClip empty;
        require(!dn::renderClip(empty, 0, 24000, 0.6), "no audio, no render");
        const auto mono = dn::renderClip(*noisyToneClip(44100.0, 1), 0, 22050, 0.5);
        require(mono && mono->channels == 1 && mono->right.empty(), "mono stays mono");
    }

    // The command.
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-denoise-test");
    folder.deleteRecursively();
    const auto clip = noisyToneClip(48000.0, 1);
    require(cmd::installDecodedAudio(c, folder.getSiblingFile("denoise-source.wav"), 0, 0, clip).ok, "an audio clip");
    require(commands.execute(cmd::CreateClip{0, 1}).changed, "the cell below is taken");
    c.markAsNewBaseline();
    const auto made = cmd::denoiseClip(c, 0, 0, folder, 0.0, 0.5, 0.6);
    const auto& d = c.document();
    require(made.result.ok && made.result.changed && made.scene == 2 && c.undoLabel() == "Denoise audio", "the denoised copy goes to the next empty cell, as one Undo step");
    const auto copy = d.clip(0, 2);
    require(copy.audio && copy.audio->frames == clip->frames && copy.audio != clip
            && denoiseRms(*copy.audio, 4800, 19200) < denoiseRms(*clip, 4800, 19200) * 0.35, "a new clip with the noise turned down");
    require(made.file.existsAsFile() && made.file.getParentDirectory() == folder && copy.audioFilePath == made.file.getFullPathName()
            && made.file.getFileName().contains("denoised"), "saved as a WAV in the folder");
    require(d.clip(0, 0).audio == clip, "the original is untouched");
    require(c.undo() && !d.cellClip(0, 2), "one Undo removes the copy");
    require(!cmd::denoiseClip(c, 0, 0, folder, 0.0, 0.5, 2.0).result.ok, "an amount over 1 is refused");
    require(!cmd::denoiseClip(c, 0, 0, folder, 0.4, 0.2, 0.5).result.ok, "a stretch that ends before it starts is refused");
    require(!cmd::denoiseClip(c, 0, 0, folder, 0.0, 0.01, 0.5).result.error.isEmpty(), "a stretch that is too short says so");
    require(!cmd::denoiseClip(c, 0, 1, folder, 0.0, 0.5, 0.5).result.ok, "a MIDI clip has no audio to denoise");
    folder.deleteRecursively();
    std::cout << "PASS: denoise a clip from a noise profile" << std::endl;
}

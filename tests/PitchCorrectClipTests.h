#pragma once
#include "PitchCorrectRender.h"
// Pitch-correct to the project scale (PITCH-01, first step): a Session audio clip rendered offline through the pitch
// corrector into a new clip (saved as a WAV) in the next empty cell of its track, as one Undo step.

// The frequency of a steady tone, from its rising zero crossings between two frames.
static double toneFrequency(const alien::SessionAudioClip& clip, std::size_t from, std::size_t to, int channel = 0) {
    std::vector<double> crossings;
    for (std::size_t i = from + 1; i < to && i < clip.frames; ++i) {
        const float a = clip.sampleAt(channel, i - 1), b = clip.sampleAt(channel, i);
        if (a < 0.0f && b >= 0.0f) crossings.push_back(static_cast<double>(i - 1) + a / (a - b));
    }
    if (crossings.size() < 3) return 0.0;
    return clip.sampleRate * static_cast<double>(crossings.size() - 1) / (crossings.back() - crossings.front());
}

static std::shared_ptr<alien::SessionAudioClip> sineClip(double rate, double hz, double seconds, int channels) {
    auto clip = std::make_shared<alien::SessionAudioClip>();
    clip->sampleRate = rate; clip->channels = channels; clip->frames = static_cast<std::size_t>(seconds * rate);
    clip->left.resize(clip->frames);
    for (std::size_t i = 0; i < clip->frames; ++i) clip->left[i] = static_cast<float>(0.4 * std::sin(2.0 * 3.141592653589793 * hz * static_cast<double>(i) / rate));
    if (channels == 2) clip->right = clip->left;
    clip->buildWaveform();
    return clip;
}

static void pitchCorrectClipChecks() {
    namespace cmd = alien::command;
    const std::uint16_t cMajor = 0b101010110101;   // C D E F G A B
    // The render: 455 Hz (a little sharp of A) comes out at A 440, the same length, lined up with the input.
    {
        const auto input = sineClip(48000.0, 455.0, 1.5, 2);
        const auto out = alien::pitch_correct::renderClip(*input, cMajor);
        require(out && out->valid() && out->frames == input->frames && out->channels == 2 && out->sampleRate == 48000.0, "the same rate, channels and length");
        const double left = toneFrequency(*out, 36000, 72000, 0), right = toneFrequency(*out, 36000, 72000, 1);
        if (std::abs(left - 440.0) > 3.0) std::cout << "corrected to " << left << " Hz" << std::endl;
        require(std::abs(left - 440.0) < 3.0 && std::abs(right - 440.0) < 3.0, "455 Hz is pulled to A 440 on both sides");
        // Chromatic: 455 Hz is nearer A# (466 Hz).
        const auto chromatic = alien::pitch_correct::renderClip(*input, 0x0fff);
        require(chromatic && std::abs(toneFrequency(*chromatic, 36000, 72000) - 466.16) < 4.0, "chromatic pulls it to A#");
        // A tone already in the scale keeps its pitch and level, and its start lines up with the input's (the delay is
        // dropped): before tracking has a pitch the output is the input, sample for sample.
        const auto inKey = sineClip(48000.0, 440.0, 1.0, 1);
        const auto same = alien::pitch_correct::renderClip(*inKey, cMajor);
        require(same && same->channels == 1, "mono stays mono");
        double early = 0.0, rmsIn = 0.0, rmsOut = 0.0;
        for (std::size_t i = 0; i < 400; ++i) early = std::max(early, static_cast<double>(std::abs(same->left[i] - inKey->left[i])));
        for (std::size_t i = 24000; i < 36000; ++i) { rmsIn += inKey->left[i] * inKey->left[i]; rmsOut += same->left[i] * same->left[i]; }
        require(early < 1e-4 && std::abs(toneFrequency(*same, 24000, 48000) - 440.0) < 1.0 && std::abs(std::sqrt(rmsOut / rmsIn) - 1.0) < 0.1,
                "a note in the scale keeps its pitch and level, lined up with the input");
        require(!alien::pitch_correct::renderClip(*input, 0), "no scale, no render");
    }

    // The command.
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-pitch-correct-test");
    folder.deleteRecursively();
    const auto clip = sineClip(48000.0, 455.0, 1.0, 1);
    require(cmd::installDecodedAudio(c, folder.getSiblingFile("pitch-correct-source.wav"), 0, 0, clip).ok, "an audio clip");
    require(!cmd::pitchCorrectClip(c, 0, 0, folder).result.ok, "refused while the project has no scale");
    require(commands.execute(cmd::SetProjectScale{0, 0}).changed, "C major");
    require(commands.execute(cmd::CreateClip{0, 1}).changed, "the cell below is taken");
    c.markAsNewBaseline();
    const auto made = cmd::pitchCorrectClip(c, 0, 0, folder);
    const auto& d = c.document();
    require(made.result.ok && made.result.changed && made.scene == 2 && c.undoLabel() == "Pitch-correct audio", "the corrected copy goes to the next empty cell, as one Undo step");
    const auto copy = d.clip(0, 2);
    require(copy.audio && copy.audio->frames == clip->frames && std::abs(toneFrequency(*copy.audio, 24000, 48000) - 440.0) < 3.0, "the copy plays A 440");
    require(made.file.existsAsFile() && made.file.getParentDirectory() == folder && copy.audioFilePath == made.file.getFullPathName(), "saved as a WAV in the folder");
    require(d.clip(0, 0).audio == clip, "the original is untouched");
    require(c.undo() && !d.cellClip(0, 2), "one Undo removes the copy");
    require(!cmd::pitchCorrectClip(c, 0, 1, folder).result.ok, "a MIDI clip has no audio to correct");
    folder.deleteRecursively();
    std::cout << "PASS: pitch-correct a clip to the project scale" << std::endl;
}

#pragma once
// PITCH-01 (first step): a Session audio clip pitch-corrected offline to a set of pitch classes (the project scale),
// as a new decoded clip of the same rate, channels and length. It runs the same corrector as the Pitch Correct effect
// (PitchCorrect.h) and drops its reported delay, so the result lines up with the original sample for sample.
// Message thread or a worker: it allocates.
#include "PitchCorrect.h"
#include "SessionAudioClip.h"
#include <memory>
#include <new>

namespace alien::pitch_correct {

inline std::shared_ptr<SessionAudioClip> renderClip(const SessionAudioClip& input, std::uint16_t classes, float speedMs = 0.0f) try {
    if (input.streamed() || input.keyZones || input.frames == 0 || !(input.sampleRate > 0.0) || (classes & 0x0fff) == 0) return {};
    dsp::PitchCorrector corrector;
    corrector.prepare(input.sampleRate);
    const auto latency = static_cast<std::size_t>(corrector.latencySamples());
    auto out = std::make_shared<SessionAudioClip>();
    out->sampleRate = input.sampleRate; out->channels = input.channels; out->frames = input.frames;
    out->left.assign(input.frames, 0.0f);
    if (input.channels == 2) out->right.assign(input.frames, 0.0f);
    dsp::PitchCorrector::Settings settings;
    settings.speedMs = speedMs; settings.mix = 1.0f; settings.classes = static_cast<std::uint16_t>(classes & 0x0fff);
    constexpr std::size_t block = 512;
    std::array<float, block> l{}, r{};
    // The input followed by `latency` samples of silence, so the whole clip comes out of the delay.
    const auto total = input.frames + latency;
    for (std::size_t at = 0; at < total; at += block) {
        const auto count = std::min(block, total - at);
        for (std::size_t i = 0; i < count; ++i) {
            const auto frame = at + i;
            l[i] = frame < input.frames ? input.sampleAt(0, frame) : 0.0f;
            r[i] = frame < input.frames ? input.sampleAt(1, frame) : 0.0f;
        }
        corrector.process(l.data(), r.data(), static_cast<int>(count), settings);
        for (std::size_t i = 0; i < count; ++i) {
            const auto frame = at + i;
            if (frame < latency) continue;
            const auto target = frame - latency;
            out->left[target] = l[i];
            if (input.channels == 2) out->right[target] = r[i];
        }
    }
    out->buildWaveform();
    return out;
} catch (const std::bad_alloc&) { return {}; }

} // namespace alien::pitch_correct

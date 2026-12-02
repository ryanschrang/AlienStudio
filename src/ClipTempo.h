#pragma once
// TEMPO-02: the tempo of a Session audio clip held in memory, from the same onset detector as the sample browser's
// Detect BPM (SampleTempoDetect.h). A loop cut to whole bars says more than its onsets do: when the clip is within
// 3% of a power-of-two number of bars at the detected tempo, the tempo that makes it exactly that long is used.
// Message thread or a worker; it allocates. Reads at most the first minute.
#include "SampleTempoDetect.h"
#include "SessionAudioClip.h"
#include <optional>
#include <utility>

namespace alien::clip_tempo {

struct Estimate {
    double bpm{};          // after the loop-length fit
    double detected{};     // from the onsets alone
    float confidence{};
    int bars{};            // the whole number of bars the clip was fitted to, or 0
};

// The tempo at which `seconds` is a power-of-two number of 4/4 bars, when `bpm` is within 3% of one; else `bpm`.
inline std::pair<double, int> fitToBars(double bpm, double seconds) noexcept {
    if (!(seconds > 0.0) || !(bpm > 0.0)) return {bpm, 0};
    const double bars = seconds * bpm / 240.0;
    for (int n = 1; n <= 64; n *= 2) {
        const double fitted = 240.0 * n / seconds;
        if (std::abs(bars - n) / n < 0.03 && fitted >= tempodetect::minBpm && fitted <= tempodetect::maxBpm) return {fitted, n};
    }
    return {bpm, 0};
}

inline std::optional<Estimate> estimate(const SessionAudioClip& clip) try {
    if (clip.streamed() || clip.keyZones || clip.frames == 0 || !(clip.sampleRate >= 1000.0)) return {};
    const auto frames = std::min<std::size_t>(clip.frames, static_cast<std::size_t>(tempodetect::maxSeconds * clip.sampleRate));
    tempodetect::OnsetEnvelope envelope(clip.sampleRate);
    std::vector<float> mono(std::min<std::size_t>(frames, 32768));
    for (std::size_t done = 0; done < frames;) {
        const auto count = std::min(mono.size(), frames - done);
        for (std::size_t i = 0; i < count; ++i) mono[i] = 0.5f * (clip.sampleAt(0, done + i) + clip.sampleAt(1, done + i));
        const float* const part[1]{mono.data()};
        envelope.push(part, 1, static_cast<int>(count));
        done += count;
    }
    const std::atomic<bool> never{false};
    const auto found = tempodetect::estimateFromOnsets(envelope.onsets(), envelope.hopRate(), never);
    if (!found) return {};
    const auto [bpm, bars] = fitToBars(found->bpm, static_cast<double>(clip.frames) / clip.sampleRate);
    return Estimate{bpm, found->bpm, found->confidence, bars};
} catch (const std::bad_alloc&) { return {}; }

} // namespace alien::clip_tempo

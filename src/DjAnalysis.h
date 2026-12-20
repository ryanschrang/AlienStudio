#pragma once
// DJ-03: what the app learns about a track before the module plays it: tempo and beat grid, and key. Worker thread
// only. It reuses the sample tempo and key detectors and adds the grid fit (src/dj/DjBeatGrid.h).
#include "SampleKeyDetect.h"
#include "SampleTempoDetect.h"
#include "dj/DjBeatGrid.h"
#include <atomic>
#include <vector>

namespace alien::dj {

struct TrackAnalysis {
    bool hasGrid{};
    double bpm{};
    double firstBeatFrames{};
    float gridConfidence{};
    int key{-1};   // root + 12 if minor, -1 when unsure
    float keyConfidence{};
};

// How late the onset curve peaks after the hit, measured with a
// click track in DjBeatGridTests (the 5 ms hop and the level rise nearly cancel) and taken off the first beat.
inline constexpr double onsetLatencySeconds = -0.0015;
inline constexpr double tempoSeconds = 120.0, keySeconds = 90.0;

inline TrackAnalysis analyseTrack(const float* left, const float* right, std::size_t frames, double sampleRate, const std::atomic<bool>& cancel) {
    TrackAnalysis result;
    if (!left || !right || frames == 0 || !(sampleRate >= 8000.0)) return result;
    const auto tempoFrames = std::min(frames, static_cast<std::size_t>(tempoSeconds * sampleRate));
    {
        tempodetect::OnsetEnvelope envelope(sampleRate);
        const float* channels[2]{left, right};
        for (std::size_t done = 0; done < tempoFrames && !cancel.load(std::memory_order_relaxed);) {
            const int count = static_cast<int>(std::min<std::size_t>(tempoFrames - done, 65536));
            const float* part[2]{channels[0] + done, channels[1] + done};
            envelope.push(part, 2, count);
            done += static_cast<std::size_t>(count);
        }
        const auto flux = envelope.onsets();
        if (!cancel.load() && !flux.empty()) {
            if (const auto tempo = tempodetect::estimateFromOnsets(flux, envelope.hopRate(), cancel)) {
                const auto grid = fitBeatGrid(flux, envelope.hopRate(), tempo->bpm, onsetLatencySeconds);
                if (grid.valid) {
                    result.hasGrid = true;
                    result.bpm = grid.bpm;
                    result.firstBeatFrames = grid.firstBeatSeconds * sampleRate;
                    result.gridConfidence = std::min(tempo->confidence, 1.0f);
                }
            }
        }
    }
    if (cancel.load()) return result;
    const auto keyFrames = std::min(frames, static_cast<std::size_t>(keySeconds * sampleRate));
    std::vector<float> mono(keyFrames);
    for (std::size_t i = 0; i < keyFrames; ++i) mono[i] = 0.5f * (left[i] + right[i]);
    if (const auto key = estimateKey(mono.data(), mono.size(), sampleRate)) {
        result.key = key->root + (key->minor ? 12 : 0);
        result.keyConfidence = key->confidence;
    }
    return result;
}

}  // namespace alien::dj

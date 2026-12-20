#pragma once
// DJ-03: fits a constant-tempo beat grid to an onset curve. Plain C++ (no JUCE), offline only: it allocates and
// loops, so it runs on the app's decoder thread, never on the audio thread.
//
// The caller supplies the onset strength per hop (what tempodetect::OnsetEnvelope makes) and a tempo hint (what
// tempodetect::estimateFromOnsets finds, good to a few percent). This finds the tempo to a hundredth of a BPM and
// where the beats fall. The idea (a comb of beat positions scored against onset strength) follows what DJ
// software such as ClubCraft does for its constant-tempo grid; the code here is written for Alien Studio.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace alien::dj {

struct BeatGrid {
    bool valid{};
    double bpm{};
    double firstBeatSeconds{};   // the first beat at or after the start of the track
    float confidence{};          // how much of the onset energy the grid explains, 0 to 1
};

inline double sampleCurve(const std::vector<float>& x, double at) noexcept {
    if (at < 0.0 || at >= static_cast<double>(x.size()) - 1.0) return 0.0;
    const auto i = static_cast<std::size_t>(at);
    const double f = at - static_cast<double>(i);
    return x[i] * (1.0 - f) + x[i + 1] * f;
}

// `onsetLatencySeconds` is how late the curve's peak comes after the real onset; it is taken off the result.
inline BeatGrid fitBeatGrid(const std::vector<float>& flux, double hopRate, double bpmHint, double onsetLatencySeconds = 0.0,
                            double maxSeconds = 120.0) {
    BeatGrid grid;
    if (flux.size() < 16 || !(hopRate > 0.0) || !(bpmHint >= 40.0 && bpmHint <= 250.0)) return grid;
    const auto limit = std::min(flux.size(), static_cast<std::size_t>(maxSeconds * hopRate));
    std::vector<float> x(flux.begin(), flux.begin() + static_cast<std::ptrdiff_t>(limit));
    double total = 0.0;
    for (const float v : x) total += v;
    if (!(total > 0.0)) return grid;

    double bestScore = -1.0, bestBpm = 0.0, bestPhase = 0.0;
    const double lo = bpmHint * 0.97, hi = bpmHint * 1.03;
    for (double bpm = lo; bpm <= hi; bpm += 0.01) {
        const double period = 60.0 * hopRate / bpm;
        const double phaseStep = 0.25;
        for (double phase = 0.0; phase < period; phase += phaseStep) {
            double score = 0.0;
            for (double at = phase; at < static_cast<double>(x.size()) - 1.0; at += period) score += sampleCurve(x, at);
            if (score > bestScore) { bestScore = score; bestBpm = bpm; bestPhase = phase; }
        }
    }
    if (bestScore <= 0.0) return grid;
    // Within one beat of the start, at the strongest of the equally good phases.
    double first = bestPhase / hopRate - onsetLatencySeconds;
    const double beat = 60.0 / bestBpm;
    while (first < 0.0) first += beat;
    while (first >= beat) first -= beat;
    grid.valid = true;
    grid.bpm = bestBpm;
    grid.firstBeatSeconds = first;
    // Beats per hop at the best fit vs a flat curve: how peaky the onsets are at the beat positions.
    const double beats = std::max(1.0, static_cast<double>(x.size()) / (60.0 * hopRate / bestBpm));
    const double mean = total / static_cast<double>(x.size());
    grid.confidence = static_cast<float>(std::clamp((bestScore / beats) / (mean * 8.0 + 1e-12), 0.0, 1.0));
    return grid;
}

}  // namespace alien::dj

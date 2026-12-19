#pragma once
// INST-03 part 2: turns a WAV file into a user wavetable (see wavetable::UserRegistry in SynthEngine.h).
// A file whose length is a whole number (two or more) of 2048-sample cycles is read as a frame table: up to eight of its
// cycles, evenly spaced, become the frames. Any other file is read as one single cycle, stretched to 2048 samples.
// Each frame is reduced to the levels of its first 64 harmonics (a DFT; the phases are dropped, so every harmonic
// plays in sine phase) and the whole table is scaled so its loudest harmonic is 1.
#include "SynthEngine.h"
#include <vector>

namespace alien::wavetable_import {
struct Result {
    wavetable::Harmonics harmonics{};
    int frames{0};
    const char* error{nullptr};   // null when it worked
    bool ok() const noexcept { return error == nullptr; }
};
inline constexpr int maxSamples = 1 << 22;   // about 95 seconds at 44.1 kHz: far more than any wavetable

inline Result analyse(const std::vector<float>& samples) {
    Result result;
    const auto count = static_cast<int>(samples.size());
    if (count < 32) { result.error = "This file is too short for a wavetable (at least 32 samples)."; return result; }
    if (count > maxSamples) { result.error = "This file is too long for a wavetable."; return result; }
    for (const auto s : samples) if (!std::isfinite(s)) { result.error = "This file holds invalid sample data."; return result; }
    constexpr int cycle = wavetable::size;
    std::vector<std::vector<double>> frames;
    if (count % cycle == 0 && count / cycle >= 2) {
        const int blocks = count / cycle, wanted = std::min(wavetable::userMaxFrames, blocks);
        for (int f = 0; f < wanted; ++f) {
            const int block = wanted == 1 ? 0 : static_cast<int>(std::lround(static_cast<double>(f) * (blocks - 1) / (wanted - 1)));
            frames.emplace_back(samples.begin() + static_cast<std::ptrdiff_t>(block) * cycle, samples.begin() + static_cast<std::ptrdiff_t>(block + 1) * cycle);
        }
    } else {   // one cycle, linearly stretched (the last sample wraps to the first)
        std::vector<double> one(static_cast<std::size_t>(cycle));
        for (int i = 0; i < cycle; ++i) {
            const double x = static_cast<double>(i) * count / cycle;
            const int a = static_cast<int>(x);
            const double blend = x - a;
            one[static_cast<std::size_t>(i)] = samples[static_cast<std::size_t>(a)] * (1.0 - blend) + samples[static_cast<std::size_t>((a + 1) % count)] * blend;
        }
        frames.push_back(std::move(one));
    }
    constexpr double pi = 3.141592653589793;
    static const std::vector<double> sines = [] {
        std::vector<double> table(static_cast<std::size_t>(cycle));
        for (int i = 0; i < cycle; ++i) table[static_cast<std::size_t>(i)] = std::sin(2.0 * pi * i / cycle);
        return table;
    }();
    double loudest = 0.0;
    std::vector<double> magnitudes(frames.size() * static_cast<std::size_t>(wavetable::userHarmonics), 0.0);
    for (std::size_t f = 0; f < frames.size(); ++f) {
        const auto& x = frames[f];
        double mean = 0.0;
        for (const auto v : x) mean += v;
        mean /= cycle;   // a constant offset is not a harmonic
        for (int h = 1; h <= wavetable::userHarmonics; ++h) {
            double re = 0.0, im = 0.0;
            for (int i = 0, j = 0; i < cycle; ++i, j = (j + h) & (cycle - 1)) {
                const double v = x[static_cast<std::size_t>(i)] - mean;
                im += v * sines[static_cast<std::size_t>(j)];
                re += v * sines[static_cast<std::size_t>((j + cycle / 4) & (cycle - 1))];   // cosine
            }
            const double magnitude = 2.0 * std::sqrt(re * re + im * im) / cycle;
            magnitudes[f * static_cast<std::size_t>(wavetable::userHarmonics) + static_cast<std::size_t>(h - 1)] = magnitude;
            loudest = std::max(loudest, magnitude);
        }
    }
    if (!(loudest > 1e-6)) { result.error = "This file is silent."; return result; }
    result.frames = static_cast<int>(frames.size());
    for (std::size_t i = 0; i < magnitudes.size(); ++i) {
        const double level = magnitudes[i] / loudest;
        result.harmonics[i] = level < 0.0005 ? 0.0f : static_cast<float>(std::min(level, 1.0));
    }
    return result;
}
} // namespace alien::wavetable_import

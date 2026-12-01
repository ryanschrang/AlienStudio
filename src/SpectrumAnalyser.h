#pragma once
// A spectrum analyser for the Master output (T2-03). The audio thread only writes samples into a fixed ring (Tap);
// the interface copies the latest 4096, windows them, takes an FFT and reduces it to 1/6-octave bands from 20 Hz to
// 20 kHz (analyse), which SpectrumView (SpectrumView.h) draws on a log-frequency axis. A full-scale sine reads 0 dB.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <memory>
#include <cstdint>
#include <vector>

namespace alien::spectrum {
inline constexpr int fftSize = 4096;
inline constexpr float floorDb = -120.0f;

// One writer (the audio thread), any reader. Mono: the mean of left and right. The ring is allocated once, when the
// Tap is made (so an engine that holds one stays small enough to live on a test's stack); push never allocates.
class Tap {
public:
    Tap() : ring(std::make_unique<std::array<float, capacity>>()) { ring->fill(0.0f); }
    static constexpr int capacity = 2 * fftSize;
    static_assert((capacity & (capacity - 1)) == 0, "the ring wraps with a mask");
    void push(float left, float right) noexcept {
        (*ring)[static_cast<std::size_t>(written & (capacity - 1))] = 0.5f * (left + right);
        ++written;
        published.store(written, std::memory_order_release);
    }
    // The latest `count` samples, oldest first; false until that many have been written. A reader that is slower than
    // the audio thread may see a few newer samples mixed in, which a display does not mind.
    bool latest(float* out, int count) const noexcept {
        const auto end = published.load(std::memory_order_acquire);
        if (count <= 0 || count > capacity || end < static_cast<std::uint64_t>(count)) return false;
        for (int i = 0; i < count; ++i)
            out[i] = (*ring)[static_cast<std::size_t>((end - static_cast<std::uint64_t>(count) + static_cast<std::uint64_t>(i)) & (capacity - 1))];
        return true;
    }
private:
    std::unique_ptr<std::array<float, capacity>> ring;
    std::uint64_t written{};
    std::atomic<std::uint64_t> published{0};
};

// In-place radix-2 FFT (size a power of two). Interface thread.
inline void fft(std::vector<std::complex<double>>& x) {
    const auto n = x.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (std::size_t length = 2; length <= n; length <<= 1) {
        const double angle = -2.0 * 3.14159265358979323846 / static_cast<double>(length);
        const std::complex<double> step(std::cos(angle), std::sin(angle));
        for (std::size_t start = 0; start < n; start += length) {
            std::complex<double> w(1.0, 0.0);
            for (std::size_t k = 0; k < length / 2; ++k) {
                const auto even = x[start + k], odd = x[start + k + length / 2] * w;
                x[start + k] = even + odd;
                x[start + k + length / 2] = even - odd;
                w *= step;
            }
        }
    }
}

struct Bands {
    std::vector<float> frequency;   // each band's centre, Hz
    std::vector<float> db;          // its level, dB relative to a full-scale sine
};

// The band centres: 1/6 octave apart, ten octaves from 20 Hz (61 bands, the last at 20.48 kHz).
inline std::vector<float> bandCentres() {
    std::vector<float> centres;
    for (int k = 0; k <= 60; ++k) centres.push_back(static_cast<float>(20.0 * std::pow(2.0, k / 6.0)));
    return centres;
}

// Interface thread. `samples` holds fftSize samples at `rate`. Each band's level is the loudest bin in it; a band
// narrower than a bin takes the level at its centre, between the two nearest bins.
inline Bands analyse(const float* samples, double rate) {
    std::vector<std::complex<double>> x(static_cast<std::size_t>(fftSize));
    double windowSum = 0.0;
    for (int i = 0; i < fftSize; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * 3.14159265358979323846 * i / (fftSize - 1));
        windowSum += w;
        x[static_cast<std::size_t>(i)] = {samples[i] * w, 0.0};
    }
    fft(x);
    const int half = fftSize / 2;
    std::vector<double> amplitude(static_cast<std::size_t>(half + 1));
    for (int k = 0; k <= half; ++k) amplitude[static_cast<std::size_t>(k)] = 2.0 * std::abs(x[static_cast<std::size_t>(k)]) / windowSum;
    const double binHz = rate / fftSize;
    Bands bands;
    bands.frequency = bandCentres();
    const double edge = std::pow(2.0, 1.0 / 12.0);
    for (const float centre : bands.frequency) {
        const int low = static_cast<int>(std::ceil(centre / edge / binHz)), high = static_cast<int>(std::floor(centre * edge / binHz));
        double level = 0.0;
        if (low <= high && high <= half) {
            for (int k = std::max(low, 1); k <= high; ++k) level = std::max(level, amplitude[static_cast<std::size_t>(k)]);
        } else {
            const double at = centre / binHz;
            const int k = static_cast<int>(at);
            if (k + 1 <= half) level = amplitude[static_cast<std::size_t>(k)] + (amplitude[static_cast<std::size_t>(k + 1)] - amplitude[static_cast<std::size_t>(k)]) * (at - k);
        }
        bands.db.push_back(level > 0.0 ? std::max(floorDb, static_cast<float>(20.0 * std::log10(level))) : floorDb);
    }
    return bands;
}

// The average of many spectra, band by band, by power (so loud moments count as loud): the tonal balance of a song
// rather than one instant of it. Interface thread.
class Average {
public:
    void add(const Bands& frame) {
        if (frame.db.empty()) return;
        if (power.size() != frame.db.size()) { power.assign(frame.db.size(), 0.0); frequency = frame.frequency; frames = 0; }
        for (std::size_t i = 0; i < frame.db.size(); ++i) power[i] += std::pow(10.0, frame.db[i] / 10.0);
        ++frames;
    }
    void clear() { power.clear(); frequency.clear(); frames = 0; }
    bool empty() const noexcept { return frames == 0; }
    int count() const noexcept { return frames; }
    Bands result() const {
        Bands bands; bands.frequency = frequency;
        for (const double p : power) bands.db.push_back(std::max(floorDb, static_cast<float>(10.0 * std::log10(p / std::max(1, frames)))));
        return bands;
    }
private:
    std::vector<double> power;
    std::vector<float> frequency;
    int frames{};
};

// The average spectrum of a whole recording (the mean of left and right), from windows half a window apart. Off
// the audio thread: a reference track is measured once, when it loads.
inline Bands averageOf(const float* left, const float* right, std::size_t frames, double rate) {
    Average average;
    std::vector<float> window(static_cast<std::size_t>(fftSize));
    for (std::size_t start = 0; start + fftSize <= frames; start += fftSize / 2) {
        for (int i = 0; i < fftSize; ++i) {
            const auto at = start + static_cast<std::size_t>(i);
            window[static_cast<std::size_t>(i)] = right != nullptr ? 0.5f * (left[at] + right[at]) : left[at];
        }
        average.add(analyse(window.data(), rate));
    }
    return average.empty() ? Bands{} : average.result();
}
// The same spectrum moved by `db` (a reference heard at its matching gain).
inline Bands shifted(Bands bands, float db) {
    for (auto& v : bands.db) v = v <= floorDb ? floorDb : v + db;
    return bands;
}
} // namespace alien::spectrum

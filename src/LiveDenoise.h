#pragma once
// REQ-20: the live denoiser's kernel, the streaming form of DenoiseRender.h. While Learn is on it measures the average
// spectrum of what comes in; switching Learn off makes that the noise profile. Each frame then has the profile subtracted
// (spectral subtraction with a floor, phase kept). Gains open at once and close slowly, and each bin is judged with its
// neighbours, which keeps stray bins from chirping. With no profile the output is the input, late by `latency` samples.
//
// No JUCE. prepare() and the constructor allocate; process() does not, and takes no locks. The learned profile is a set of
// atomics, so the message thread can save or load it while audio runs.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstddef>
#include <memory>
#include <vector>

namespace alien::dsp {

class LiveDenoiser {
public:
    static constexpr std::size_t frameSize = 2048, hopSize = frameSize / 4, bins = frameSize / 2 + 1;
    static constexpr int latency = static_cast<int>(frameSize);
    static constexpr int minLearnFrames = 8;   // about a tenth of a second at 48 kHz

    struct Settings {
        bool learn{}, noiseOnly{};
        double amount{0.5};         // 0 to 1: takes away 1 to 2.5 times the average noise
        double reductionDb{20};     // a bin is never turned down by more than this
        double mix{1};
    };
    struct Profile {
        double sampleRate{};
        std::array<std::array<float, bins>, 2> magnitudes{};
        bool valid() const noexcept {
            if (!(sampleRate >= 8000.0 && sampleRate <= 768000.0)) return false;
            for (const auto& side : magnitudes) for (const float v : side) if (!(v >= 0.0f && v <= 1.0e6f)) return false;
            return true;
        }
    };

    LiveDenoiser() : shared(std::make_unique<Shared>()), window(frameSize), twiddle(frameSize / 2), reversed(frameSize), work(frameSize),
                     input(frameSize), cleaned(frameSize) {
        constexpr double tau = 6.283185307179586;
        for (std::size_t i = 0; i < frameSize; ++i) window[i] = static_cast<float>(0.5 - 0.5 * std::cos(tau * static_cast<double>(i) / frameSize));
        for (std::size_t i = 0; i < frameSize / 2; ++i)
            twiddle[i] = {static_cast<float>(std::cos(tau * static_cast<double>(i) / frameSize)), static_cast<float>(-std::sin(tau * static_cast<double>(i) / frameSize))};
        for (std::size_t i = 1, j = 0; i < frameSize; ++i) {
            std::size_t bit = frameSize >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            reversed[i] = j;
        }
        reset();
    }

    // Not while process() runs.
    void prepare(double sampleRate) noexcept {
        rate = sampleRate;
        closing = static_cast<float>(std::exp(-static_cast<double>(hopSize) / (0.05 * sampleRate)));   // 50 ms to close
        adapt();
        reset();
    }
    void reset() noexcept {
        std::fill(input.begin(), input.end(), std::complex<float>{});
        std::fill(cleaned.begin(), cleaned.end(), std::complex<float>{});
        for (auto& side : gains) side.fill(1.0f);
        position = sinceFrame = 0;
        learning = false;
        learnedFrames = 0;
        untilClean = 0;
    }

    void process(float* left, float* right, int count, const Settings& s) noexcept {
        if (s.learn && !learning) {
            for (auto& side : sums) side.fill(0.0);
            learnedFrames = 0;
            shared->progress.store(0, std::memory_order_relaxed);
            untilClean = static_cast<int>(frameSize);   // the first whole frame of what is played from now on
            learning = true;
        } else if (!s.learn && learning) {
            learning = false;
            if (learnedFrames >= minLearnFrames) take();
        }
        if (const auto now = shared->version.load(std::memory_order_acquire); now != seenVersion) { seenVersion = now; adapt(); }
        const float mix = static_cast<float>(std::clamp(s.mix, 0.0, 1.0));
        for (int i = 0; i < count; ++i) {
            const auto dry = input[position];       // exactly `latency` samples old
            const auto clean = cleaned[position];
            input[position] = {left[i], right[i]};
            cleaned[position] = {};
            position = (position + 1) % frameSize;
            const auto wet = s.noiseOnly ? dry - clean : clean;
            const auto out = dry + (wet - dry) * mix;
            left[i] = out.real();
            right[i] = out.imag();
            if (untilClean > 0) --untilClean;
            if (++sinceFrame == hopSize) { sinceFrame = 0; frame(s); }
        }
    }

    // Any thread.
    bool hasProfile() const noexcept { return shared->rate.load(std::memory_order_acquire) > 0.0; }
    std::uint32_t profileVersion() const noexcept { return shared->version.load(std::memory_order_acquire); }
    int learnedHops() const noexcept { return shared->progress.load(std::memory_order_relaxed); }

    // One thread that is not the audio thread.
    Profile profile() const noexcept {
        Profile p;
        p.sampleRate = shared->rate.load(std::memory_order_acquire);
        for (std::size_t c = 0; c < 2; ++c)
            for (std::size_t k = 0; k < bins; ++k) p.magnitudes[c][k] = shared->magnitudes[c][k].load(std::memory_order_relaxed);
        return p;
    }
    bool setProfile(const Profile& p) noexcept {
        if (!p.valid()) return false;
        publish(p.sampleRate, [&](std::size_t c, std::size_t k) { return p.magnitudes[c][k]; });
        return true;
    }
    void clearProfile() noexcept { publish(0.0, [](std::size_t, std::size_t) { return 0.0f; }); }

private:
    // Kept behind a pointer so a denoiser can be moved.
    struct Shared {
        std::array<std::array<std::atomic<float>, bins>, 2> magnitudes{};
        std::atomic<double> rate{0.0};         // 0: nothing learned
        std::atomic<std::uint32_t> version{0};
        std::atomic<int> progress{0};
    };

    template <typename Value>
    void publish(double sampleRate, Value value) noexcept {
        for (std::size_t c = 0; c < 2; ++c)
            for (std::size_t k = 0; k < bins; ++k) shared->magnitudes[c][k].store(value(c, k), std::memory_order_relaxed);
        shared->rate.store(sampleRate, std::memory_order_release);
        shared->version.fetch_add(1, std::memory_order_acq_rel);
    }
    void take() noexcept {
        publish(rate, [this](std::size_t c, std::size_t k) { return static_cast<float>(sums[c][k] / learnedFrames); });
    }
    // The profile at the rate now running: bins are matched by frequency, and a wider band spreads the same hiss thinner.
    void adapt() noexcept {
        const double from = shared->rate.load(std::memory_order_acquire);
        active = from > 0.0 && rate > 0.0;
        if (!active) return;
        const double step = rate / from;
        const float scale = static_cast<float>(std::sqrt(step));
        for (std::size_t c = 0; c < 2; ++c)
            for (std::size_t k = 0; k < bins; ++k) {
                const double at = static_cast<double>(k) * step;
                const auto low = static_cast<std::size_t>(at);
                const auto read = [&](std::size_t b) { return b < bins ? shared->magnitudes[c][b].load(std::memory_order_relaxed) : 0.0f; };
                const float part = static_cast<float>(at - static_cast<double>(low));
                noise[c][k] = (part > 0.0f ? read(low) + (read(low + 1) - read(low)) * part : read(low)) * scale;
            }
    }

    void transform(bool inverse) noexcept {
        for (std::size_t i = 1; i < frameSize; ++i) if (i < reversed[i]) std::swap(work[i], work[reversed[i]]);
        for (std::size_t len = 2; len <= frameSize; len <<= 1) {
            const std::size_t stride = frameSize / len, half = len / 2;
            for (std::size_t i = 0; i < frameSize; i += len)
                for (std::size_t k = 0; k < half; ++k) {
                    const auto t = twiddle[k * stride];
                    const float wr = t.real(), wi = inverse ? -t.imag() : t.imag();
                    const auto a = work[i + k], b = work[i + k + half];
                    const std::complex<float> v{b.real() * wr - b.imag() * wi, b.real() * wi + b.imag() * wr};
                    work[i + k] = a + v;
                    work[i + k + half] = a - v;
                }
        }
    }

    // One transform carries both channels: left in the real part, right in the imaginary part.
    void frame(const Settings& s) noexcept {
        for (std::size_t i = 0; i < frameSize; ++i) work[i] = input[(position + i) % frameSize] * window[i];
        const bool measure = learning && untilClean == 0;
        if (measure || (active && !learning)) {
            transform(false);
            for (std::size_t k = 0; k < bins; ++k) {
                const auto a = work[k], b = std::conj(work[(frameSize - k) % frameSize]);
                spectrum[0][k] = (a + b) * 0.5f;
                const auto d = (a - b) * 0.5f;
                spectrum[1][k] = {d.imag(), -d.real()};
                for (std::size_t c = 0; c < 2; ++c) magnitude[c][k] = std::sqrt(std::norm(spectrum[c][k]));
            }
            if (measure) {
                for (std::size_t c = 0; c < 2; ++c) for (std::size_t k = 0; k < bins; ++k) sums[c][k] += magnitude[c][k];
                ++learnedFrames;
                shared->progress.store(learnedFrames, std::memory_order_relaxed);
            }
        }
        if (active && !learning) {
            clean(s);
            for (std::size_t k = 0; k < bins; ++k) {
                const auto l = spectrum[0][k] * gains[0][k], r = spectrum[1][k] * gains[1][k];
                work[k] = {l.real() - r.imag(), l.imag() + r.real()};
                if (k > 0 && k < frameSize / 2) work[frameSize - k] = {l.real() + r.imag(), r.real() - l.imag()};
            }
            transform(true);
            constexpr float scale = 1.0f / (1.5f * static_cast<float>(frameSize));   // four overlapping squared windows add up to 1.5
            for (std::size_t i = 0; i < frameSize; ++i) cleaned[(position + i) % frameSize] += work[i] * (window[i] * scale);
        } else {
            for (auto& side : gains) side.fill(1.0f);
            constexpr float scale = 1.0f / 1.5f;
            for (std::size_t i = 0; i < frameSize; ++i) cleaned[(position + i) % frameSize] += input[(position + i) % frameSize] * (window[i] * window[i] * scale);
        }
    }
    void clean(const Settings& s) noexcept {
        const float over = static_cast<float>(1.0 + 1.5 * std::clamp(s.amount, 0.0, 1.0));
        const float floor = static_cast<float>(std::pow(10.0, -std::clamp(s.reductionDb, 0.0, 60.0) / 20.0));
        for (std::size_t c = 0; c < 2; ++c)
            for (std::size_t k = 0; k < bins; ++k) {
                const std::size_t low = k > 0 ? k - 1 : k, high = k + 1 < bins ? k + 1 : k;
                // A bin that stands out on its own counts in full, so a tone is not averaged away.
                const float around = (magnitude[c][low] + magnitude[c][k] + magnitude[c][high]) / 3.0f;
                const float level = std::max(around, magnitude[c][k] > 2.0f * over * noise[c][k] ? magnitude[c][k] : 0.0f);
                const float wanted = noise[c][k] <= 0.0f ? 1.0f : level > 0.0f ? std::max(1.0f - over * noise[c][k] / level, floor) : floor;
                auto& gain = gains[c][k];
                gain = wanted >= gain ? wanted : wanted + (gain - wanted) * closing;
            }
    }

    std::unique_ptr<Shared> shared;
    std::vector<float> window;
    std::vector<std::complex<float>> twiddle;
    std::vector<std::size_t> reversed;
    std::vector<std::complex<float>> work, input, cleaned;   // cleaned: the output still being added up
    std::array<std::array<std::complex<float>, bins>, 2> spectrum{};
    std::array<std::array<float, bins>, 2> magnitude{}, noise{}, gains{};
    std::array<std::array<double, bins>, 2> sums{};
    double rate{48000};
    float closing{};
    std::size_t position{}, sinceFrame{};
    bool active{}, learning{};
    int learnedFrames{}, untilClean{};
    std::uint32_t seenVersion{};
};

} // namespace alien::dsp

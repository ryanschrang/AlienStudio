// PROTOTYPE tests for the optional Signalsmith Stretch warp engine (src/SignalsmithWarp.h). They check what a
// computer can check: exact output length, finite samples, level and pitch kept, transients landing where the
// ratio says they should, a varying source map, failures and cancellation. Whether it SOUNDS better than the
// WSOLA engine is for a person to listen to (run Alien Studio with ALIEN_WARP_ENGINE=signalsmith).
#include "StreamingTempoWarp.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

static void check(bool ok, const char* message) { if (!ok) { std::cerr << "FAILED: " << message << '\n'; throw std::runtime_error(message); } }

struct Clip { std::vector<float> left, right; std::int64_t frames() const { return static_cast<std::int64_t>(left.size()); } };

static bool run(const Clip& clip, double rate, double ratio, std::vector<float>& left, std::vector<float>& right, const std::atomic<bool>& cancel) {
    left.clear(); right.clear();
    return alien::streamTempoWarp(clip.frames(), rate, 2, ratio, cancel,
        [&](float* const* data, int, std::int64_t start, int count) {
            std::copy_n(clip.left.data() + start, count, data[0]); std::copy_n(clip.right.data() + start, count, data[1]); return true; },
        [&](const float* const* data, int, int count) {
            left.insert(left.end(), data[0], data[0] + count); right.insert(right.end(), data[1], data[1] + count); return true; });
}
static double rms(const std::vector<float>& v, std::size_t from, std::size_t to) {
    double sum = 0; for (std::size_t i = from; i < to; ++i) sum += static_cast<double>(v[i]) * v[i]; return std::sqrt(sum / std::max<std::size_t>(1, to - from));
}
// Share of the energy in [from, to) that sits at `frequency` (Goertzel), 1 for a pure tone there.
static double toneShare(const std::vector<float>& v, std::size_t from, std::size_t to, double frequency, double rate) {
    const double w = 6.283185307179586 * frequency / rate; double re = 0, im = 0, total = 0;
    for (std::size_t i = from; i < to; ++i) { re += v[i] * std::cos(w * i); im += v[i] * std::sin(w * i); total += static_cast<double>(v[i]) * v[i]; }
    const double n = static_cast<double>(to - from);
    return total > 0 ? (2.0 * (re * re + im * im) / n) / total : 0;
}

int main() {
    std::atomic<bool> cancel{};
    check(alien::warpEngine() == alien::WarpEngine::wsola, "the original WSOLA engine is the default");
    alien::setWarpEngine(alien::WarpEngine::signalsmith);
    constexpr double rate = 44100;

    Clip tone; tone.left.resize(3 * 44100); tone.right.resize(tone.left.size());
    for (std::size_t n = 0; n < tone.left.size(); ++n) { tone.left[n] = 0.5f * std::sin(6.283185307179586 * 440.0 * n / rate); tone.right[n] = tone.left[n]; }
    for (double ratio : {0.5, 0.8, 1.25, 1.5, 2.0}) {
        std::vector<float> l, r;
        check(run(tone, rate, ratio, l, r, cancel), "stretch renders");
        const auto expected = static_cast<std::size_t>(std::ceil(static_cast<double>(tone.frames()) * ratio));
        check(l.size() == expected && r.size() == expected, "the output is exactly ceil(length * ratio) frames");
        bool finite = true; float peak = 0;
        for (std::size_t n = 0; n < l.size(); ++n) { finite = finite && std::isfinite(l[n]) && std::isfinite(r[n]); peak = std::max(peak, std::abs(l[n])); }
        check(finite && peak < 1.0f, "samples are finite and not blown up");
        const std::size_t from = l.size() / 4, to = l.size() * 3 / 4;
        const double level = rms(l, from, to) / rms(tone.left, tone.left.size() / 4, tone.left.size() * 3 / 4);
        const double share = toneShare(l, from, to, 440.0, rate);
        std::cout << "ratio " << ratio << ": level x" << level << ", energy at 440 Hz " << share * 100 << "%\n";
        check(level > 0.7 && level < 1.3, "the level stays within about 3 dB through the stretch");
        check(share > 0.8, "the pitch is kept (energy stays at 440 Hz)");
    }

    // A click train: each click should land near source position * ratio.
    Clip clicks; clicks.left.assign(4 * 44100, 0.0f); clicks.right = clicks.left;
    std::vector<std::int64_t> at{20000, 60000, 100000, 140000};
    for (auto p : at) for (int k = 0; k < 8; ++k) { clicks.left[static_cast<std::size_t>(p + k)] = 0.9f; clicks.right[static_cast<std::size_t>(p + k)] = 0.9f; }
    for (double ratio : {0.75, 1.5}) {
        std::vector<float> l, r;
        check(run(clicks, rate, ratio, l, r, cancel), "click train renders");
        for (auto p : at) {
            const auto expected = static_cast<std::int64_t>(p * ratio);
            std::int64_t best = expected; float bestValue = 0;
            for (std::int64_t n = std::max<std::int64_t>(0, expected - 4000); n < std::min<std::int64_t>(static_cast<std::int64_t>(l.size()), expected + 4000); ++n)
                if (std::abs(l[static_cast<std::size_t>(n)]) > bestValue) { bestValue = std::abs(l[static_cast<std::size_t>(n)]); best = n; }
            std::cout << "ratio " << ratio << ": click at " << p << " expected near " << expected << ", loudest at " << best << " (offset " << best - expected << ")\n";
            check(bestValue > 0.05f, "a transient is found near where the ratio puts it");
            check(std::abs(best - expected) < 1500, "the transient is within about 34 ms of its place");
        }
    }

    // A source map that speeds up (output frame n plays source n * (1 + n / 200000)).
    {
        std::vector<float> l;
        const std::int64_t total = 120000;
        check(alien::streamMappedTempoWarp(tone.frames(), rate, 2, total, [](std::int64_t n) { return static_cast<double>(n) * (1.0 + n / 200000.0); }, cancel,
                [&](float* const* d, int, std::int64_t s, int c) { std::copy_n(tone.left.data() + s, c, d[0]); std::copy_n(tone.right.data() + s, c, d[1]); return true; },
                [&](const float* const* d, int, int c) { l.insert(l.end(), d[0], d[0] + c); return true; }), "a varying source map renders");
        check(static_cast<std::int64_t>(l.size()) == total, "the varying map gives exactly the requested length");
        bool finite = true; for (float v : l) finite = finite && std::isfinite(v);
        check(finite && toneShare(l, 20000, 100000, 440.0, rate) > 0.5, "a varying map stays finite and keeps the pitch roughly");
    }
    // A source map that starts before the file and runs past its end reads silence outside.
    {
        std::vector<float> l;
        check(alien::streamMappedTempoWarp(tone.frames(), rate, 2, 50000, [&](std::int64_t n) { return static_cast<double>(n) - 10000.0 + tone.frames() - 30000; }, cancel,
                [&](float* const* d, int, std::int64_t s, int c) { std::copy_n(tone.left.data() + s, c, d[0]); std::copy_n(tone.right.data() + s, c, d[1]); return true; },
                [&](const float* const* d, int, int c) { l.insert(l.end(), d[0], d[0] + c); return true; }), "a map that runs past the end renders");
        check(l.size() == 50000, "length is exact when the source runs out");
    }
    // Failures and cancellation are reported, not hidden.
    {
        std::vector<float> l, r;
        check(!alien::streamTempoWarp(100000, rate, 2, 1.5, cancel, [](float* const*, int, std::int64_t, int) { return false; }, [](const float* const*, int, int) { return true; }), "a read failure is reported");
        check(!alien::streamTempoWarp(100000, rate, 1, 1.5, cancel, [](float* const* p, int, std::int64_t, int n) { std::fill_n(p[0], n, 0.0f); return true; }, [](const float* const*, int, int) { return false; }), "a write failure is reported");
        cancel = true;
        check(!run(tone, rate, 1.5, l, r, cancel), "a cancelled render stops");
        cancel = false;
        check(!alien::streamTempoWarp(100000, 4000, 2, 1.5, cancel, [](float* const*, int, std::int64_t, int) { return true; }, [](const float* const*, int, int) { return true; }), "an unsupported sample rate is refused");
    }
    alien::setWarpEngine(alien::WarpEngine::wsola);
    std::cout << "PASS: Signalsmith warp prototype (length, level, pitch, transient placement, varying map, failures)\n";
}

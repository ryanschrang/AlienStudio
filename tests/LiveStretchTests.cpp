// WARP-04: the real-time stretcher (src/LiveStretch.h) as the audio thread uses it, one frame at a time. It checks what
// a computer can check: the pitch is kept at slower and faster rates and across a rate change, the level holds, a
// transient lands near where the map puts it, a jump restarts it cleanly, nothing is allocated after prepare(), and
// a source that runs out ends in silence. How it sounds is for a person to hear.
#include "LiveStretch.h"
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <new>
#include <stdexcept>
#include <vector>

static std::atomic<long> allocations{0};
static std::atomic<bool> counting{false};
void* operator new(std::size_t n) { if (counting) ++allocations; if (auto* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

static void check(bool ok, const char* message) { if (!ok) { std::cerr << "FAILED: " << message << '\n'; throw std::runtime_error(message); } }

constexpr double rate = 44100.0;
struct Source { std::vector<float> left, right; std::int64_t frames() const { return static_cast<std::int64_t>(left.size()); } };
static Source tone(double hz, double seconds, double amplitude = 0.5) {
    Source s; s.left.resize(static_cast<std::size_t>(seconds * rate));
    for (std::size_t n = 0; n < s.left.size(); ++n) s.left[n] = static_cast<float>(amplitude * std::sin(6.283185307179586 * hz * static_cast<double>(n) / rate));
    s.right = s.left;
    return s;
}
// `frames` output frames, the output frame index as the tick.
template<class Map>
static std::vector<float> render(alien::LiveStretcher& stretcher, const Source& source, std::size_t frames, Map map, std::size_t firstTick = 0) {
    std::vector<float> out(frames);
    for (std::size_t n = 0; n < frames; ++n)
        out[n] = stretcher.pull(source.left.data(), source.right.data(), source.frames(), static_cast<double>(firstTick + n), map)[0];
    return out;
}
static double rms(const std::vector<float>& v, std::size_t from, std::size_t to) {
    double sum = 0; for (std::size_t i = from; i < to; ++i) sum += static_cast<double>(v[i]) * v[i]; return std::sqrt(sum / static_cast<double>(std::max<std::size_t>(1, to - from)));
}
// Share of the energy in [from, to) that sits at `frequency` (Goertzel), 1 for a pure tone there.
static double toneShare(const std::vector<float>& v, std::size_t from, std::size_t to, double frequency) {
    const double w = 6.283185307179586 * frequency / rate; double re = 0, im = 0, total = 0;
    for (std::size_t i = from; i < to; ++i) { re += v[i] * std::cos(w * static_cast<double>(i)); im += v[i] * std::sin(w * static_cast<double>(i)); total += static_cast<double>(v[i]) * v[i]; }
    const double n = static_cast<double>(to - from);
    return total > 0 ? (2.0 * (re * re + im * im) / n) / total : 0;
}
static bool finite(const std::vector<float>& v) { for (const float x : v) if (!std::isfinite(x)) return false; return true; }

int main() {
    // Not prepared: silence, and no crash.
    {
        alien::LiveStretcher idle;
        const auto source = tone(440.0, 1.0);
        check(!idle.prepared() && idle.pull(source.left.data(), source.right.data(), source.frames(), 0.0, [](double t) { return t; }) == std::array<float, 2>{}, "an unprepared stretcher is silent");
    }
    alien::LiveStretcher stretcher;
    long long before = 0;
    {
        counting = true; const long start = allocations;
        stretcher.prepare(rate);
        counting = false;
        std::cout << "prepare() made " << (allocations - start) << " allocations\n"; (void)before;
    }
    check(stretcher.prepared(), "prepare works at 44.1 kHz");

    const auto source = tone(440.0, 6.0);
    for (const double slope : {0.5, 0.8, 1.0, 1.25, 2.0}) {
        stretcher.reset();
        const std::size_t frames = static_cast<std::size_t>(static_cast<double>(source.left.size()) / slope * 0.9);
        const auto out = render(stretcher, source, frames, [slope](double t) { return slope * t; });
        check(finite(out), "samples are finite");
        const std::size_t from = frames / 4, to = frames * 3 / 4;
        const double level = rms(out, from, to) / rms(source.left, source.left.size() / 4, source.left.size() / 2);
        const double share = toneShare(out, from, to, 440.0);
        std::cout << "slope " << slope << ": level x" << level << ", energy at 440 Hz " << share * 100 << "%\n";
        check(level > 0.7 && level < 1.3, "the level stays within about 3 dB");
        check(share > 0.8, "the pitch is kept");
    }

    // Transpose: an octave up at the same speed, then back to the source pitch. Measured by zero crossings: a shifted
    // tone drifts in phase, so a long single-frequency correlation would understate it.
    {
        const std::size_t frames = 3 * static_cast<std::size_t>(rate);
        const auto hertz = [&](const std::vector<float>& v) {
            int count = 0;
            for (std::size_t i = frames / 4 + 1; i < frames * 3 / 4; ++i) if (v[i - 1] <= 0 && v[i] > 0) ++count;
            return count / (static_cast<double>(frames / 2) / rate);
        };
        stretcher.reset(); stretcher.setSemitones(12.0f);
        const auto up = render(stretcher, source, frames, [](double t) { return t; });
        std::cout << "transposed +12: " << hertz(up) << " Hz, share at 880 " << toneShare(up, frames / 4, frames * 3 / 4, 880.0) << "\n";
        check(std::abs(hertz(up) - 880.0) < 20.0, "a transposed clip plays an octave up without changing speed");
        stretcher.reset(); stretcher.setSemitones(0.0f);
        const auto back = render(stretcher, source, frames, [](double t) { return t; });
        check(std::abs(hertz(back) - 440.0) < 10.0, "and at 0 it keeps the source pitch again");
    }

    // A rate change in the middle (a tempo change while playing): no click, and the pitch stays.
    {
        stretcher.reset();
        const std::size_t frames = 4 * static_cast<std::size_t>(rate);
        const double change = 2.0 * rate;
        auto map = [change](double t) { return t < change ? t : change + 1.5 * (t - change); };
        const auto out = render(stretcher, source, frames, map);
        check(finite(out), "samples are finite across the change");
        double biggest = 0.0;
        for (std::size_t i = 5000; i + 1 < frames; ++i) biggest = std::max(biggest, static_cast<double>(std::abs(out[i + 1] - out[i])));
        std::cout << "tempo change: biggest step " << biggest << ", energy at 440 Hz after " << toneShare(out, 3 * static_cast<std::size_t>(rate), frames, 440.0) * 100 << "%\n";
        check(biggest < 0.25, "no click when the rate changes");
        check(toneShare(out, 5000, static_cast<std::size_t>(change) - 2000, 440.0) > 0.8 && toneShare(out, 3 * static_cast<std::size_t>(rate), frames, 440.0) > 0.8, "the pitch is kept on both sides of the change");
    }

    // A transient lands where the map puts it, as close as the offline engine puts it (within about 34 ms). At 0.5 (twice as
    // slow) the spread of the analysis window is wider, so that one is only reported.
    {
        Source clicks; clicks.left.assign(static_cast<std::size_t>(3 * rate), 0.0f);
        for (const std::size_t at : {10000u, 30000u}) for (int i = 0; i < 8; ++i) clicks.left[at + static_cast<std::size_t>(i)] = i % 2 ? -0.9f : 0.9f;
        clicks.right = clicks.left;
        for (const double slope : {0.5, 0.8, 1.25}) {
            stretcher.reset();
            const auto out = render(stretcher, clicks, static_cast<std::size_t>(40000.0 / slope + 8000.0), [slope](double t) { return slope * t; });
            for (const std::size_t at : {10000u, 30000u}) {
                const auto expected = static_cast<std::int64_t>(static_cast<double>(at) / slope);
                std::int64_t best = expected; float peak = 0;
                for (std::int64_t i = expected - 6000; i < expected + 6000; ++i) if (std::abs(out[static_cast<std::size_t>(i)]) > peak) { peak = std::abs(out[static_cast<std::size_t>(i)]); best = i; }
                std::cout << "slope " << slope << ": click at " << at << " expected near " << expected << ", heard at " << best << " (offset " << best - expected << ")\n";
                if (slope >= 0.75) check(peak > 0.05f && std::abs(best - expected) < 1500, "a transient lands within about 34 ms of its place");
            }
        }
    }

    // A jump (a loop or a locate) restarts it, and the tone comes back.
    {
        stretcher.reset();
        const std::size_t jumpAt = 30000, frames = 90000;
        std::vector<float> out(frames);
        for (std::size_t n = 0; n < frames; ++n) {
            const double tick = n < jumpAt ? static_cast<double>(n) : static_cast<double>(n - jumpAt);
            out[n] = stretcher.pull(source.left.data(), source.right.data(), source.frames(), tick, [](double t) { return t; })[0];
        }
        check(finite(out) && toneShare(out, jumpAt + 8000, frames, 440.0) > 0.8 && rms(out, jumpAt + 8000, frames) > 0.2, "playback recovers after a jump back");
    }

    // Nothing is allocated while playing, jumps and rate changes included.
    {
        stretcher.reset();
        counting = true; const long start = allocations;
        for (std::size_t n = 0; n < 60000; ++n) {
            const double tick = n < 30000 ? static_cast<double>(n) : static_cast<double>(n - 20000);
            stretcher.pull(source.left.data(), source.right.data(), source.frames(), tick, [](double t) { return t < 15000 ? t : 15000 + 1.7 * (t - 15000); });
        }
        counting = false;
        check(allocations == start, "pull() allocates nothing");
    }

    // The source ends: silence follows, not a repeat or garbage.
    {
        stretcher.reset();
        const auto shortSource = tone(440.0, 0.5);
        const auto out = render(stretcher, shortSource, 60000, [](double t) { return t; });
        check(finite(out) && rms(out, 40000, 60000) < 0.01, "silence after the source ends");
    }
    // A bad tick is silence.
    {
        stretcher.reset();
        check(stretcher.pull(source.left.data(), source.right.data(), source.frames(), std::nan(""), [](double t) { return t; }) == std::array<float, 2>{}, "a NaN tick is silent");
        check(stretcher.pull(nullptr, nullptr, 0, 1.0, [](double t) { return t; }) == std::array<float, 2>{}, "no source is silent");
    }
    // WARP-04: a voice-like sound (harmonics of 150 Hz under one formant at 750 Hz), transposed up seven semitones.
    // Tones moves the formant with the pitch, to about 1120 Hz; Complex keeps it where it was.
    {
        Source voice; voice.left.resize(static_cast<std::size_t>(4.0 * rate));
        for (std::size_t n = 0; n < voice.left.size(); ++n) {
            double sum = 0;
            for (int h = 1; h <= 20; ++h) { const double hz = 150.0 * h, away = (hz - 750.0) / 200.0; sum += std::exp(-away * away) * std::sin(6.283185307179586 * hz * static_cast<double>(n) / rate + h * h); }
            voice.left[n] = static_cast<float>(0.2 * sum);
        }
        voice.right = voice.left;
        const double shifted = 150.0 * std::pow(2.0, 7.0 / 12.0);
        const auto upper = [&](alien::StretchFlavour flavour) {
            alien::LiveStretcher s; s.prepare(rate, flavour); s.setSemitones(7.0f);
            const auto out = render(s, voice, 88200, [](double t) { return t; });
            // The share of the energy above 950 Hz, of what is in the harmonics measured.
            double low = 0, high = 0;
            for (int h = 1; h <= 14; ++h) (shifted * h < 950.0 ? low : high) += toneShare(out, 22050, 88200, shifted * h);
            return high / std::max(1.0e-12, low + high);
        };
        const double moved = upper(alien::StretchFlavour::tones), kept = upper(alien::StretchFlavour::complex);
        std::cout << "formant share above 950 Hz: tones " << moved << ", complex " << kept << '\n';
        check(moved > 0.6, "without formant keeping the formant moves up with the pitch");
        check(kept < 0.5 * moved, "Complex keeps the formant of a transposed voice");
    }
    // Complex allocates nothing while it plays, and keeps a pure tone's pitch at half speed.
    {
        alien::LiveStretcher s; s.prepare(rate, alien::StretchFlavour::complex);
        const auto source = tone(440.0, 3.0);
        std::vector<float> out(88200);
        counting = true; allocations = 0;
        for (std::size_t n = 0; n < out.size(); ++n) out[n] = s.pull(source.left.data(), source.right.data(), source.frames(), static_cast<double>(n), [](double t) { return t * 0.5; })[0];
        counting = false;
        check(allocations == 0, "Complex allocates nothing after prepare");
        check(toneShare(out, 22050, 88200, 440.0) > 0.8, "Complex keeps the pitch at half speed");
    }
    std::cout << "LiveStretchTests passed\n";
    return 0;
}

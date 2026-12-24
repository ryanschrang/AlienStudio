#pragma once
// REQ-20: the live denoiser's kernel. Included by StockDspTests.cpp, whose helpers it uses.
#include "LiveDenoise.h"

namespace livedenoisetests {

using Denoiser = alien::dsp::LiveDenoiser;
constexpr int latency = Denoiser::latency;

static std::pair<std::vector<float>, std::vector<float>> run(Denoiser& d, std::vector<float> l, std::vector<float> r,
                                                             const Denoiser::Settings& s, int block = 512) {
    for (int at = 0; at < static_cast<int>(l.size()); at += block)
        d.process(l.data() + at, r.data() + at, std::min(block, static_cast<int>(l.size()) - at), s);
    return {std::move(l), std::move(r)};
}
static double rms(const std::vector<float>& x, int from, int to) {
    double sum = 0;
    for (int i = from; i < to; ++i) sum += static_cast<double>(x[static_cast<std::size_t>(i)]) * x[static_cast<std::size_t>(i)];
    return std::sqrt(sum / (to - from));
}
static double db(double a, double b) { return 20.0 * std::log10(a / b); }
static Denoiser learned(const std::vector<float>& l, const std::vector<float>& r, double sampleRate = rate) {
    Denoiser d;
    d.prepare(sampleRate);
    Denoiser::Settings s;
    s.learn = true;
    run(d, l, r, s);
    s.learn = false;
    std::vector<float> a(64, 0.0f), b(64, 0.0f);
    d.process(a.data(), b.data(), 64, s);   // the first block with Learn off takes the profile
    return d;
}
static double worstDelayed(const std::vector<float>& out, const std::vector<float>& in, int from) {
    double worst = 0;
    for (std::size_t i = static_cast<std::size_t>(std::max(from, latency)); i < out.size(); ++i)
        worst = std::max(worst, std::abs(static_cast<double>(out[i]) - in[i - static_cast<std::size_t>(latency)]));
    return worst;
}

// Each part is a function of its own: a denoiser holds some 60 KB, and a Debug build would keep all of them on one stack frame.
static void all() {
    const int second = static_cast<int>(rate);
    const auto hissL = noise(2 * second, 0.05, 1), hissR = noise(2 * second, 0.05, 2);

    [&] {   // Nothing learned: the input, late by exactly the latency it reports, whatever the settings.
        Denoiser d;
        d.prepare(rate);
        check(!d.hasProfile(), "a new denoiser has no profile");
        const auto l = noise(second, 0.5, 3), r = noise(second, 0.5, 4);
        const auto [a, b] = run(d, l, r, {});
        near(worstDelayed(a, l, 0), 0, 1e-4, "with no profile the left output is the delayed input");
        near(worstDelayed(b, r, 0), 0, 1e-4, "with no profile the right output is the delayed input");
        near(peakOf(a, 0, latency), 0, 1e-6, "the latency holds silence");
    }();
    [&] {   // The learned noise goes down by about the reduction; while learning it passes.
        auto d = learned(hissL, hissR);
        check(d.hasProfile(), "learning two seconds of noise gives a profile");
        const auto l = noise(2 * second, 0.05, 11), r = noise(2 * second, 0.05, 12);
        const auto [a, b] = run(d, l, r, {});
        const double left = db(rms(a, second, 2 * second), rms(l, second, 2 * second)), right = db(rms(b, second, 2 * second), rms(r, second, 2 * second));
        check(left < -14 && right < -14, "the noise falls by more than 14 dB (got " + std::to_string(left) + " and " + std::to_string(right) + ")");
        check(left > -21, "...and never by more than the 20 dB reduction");
        Denoiser::Settings gentle;
        gentle.reductionDb = 6;
        auto e = learned(hissL, hissR);
        const auto out = run(e, l, r, gentle).first;
        const double six = db(rms(out, second, 2 * second), rms(l, second, 2 * second));
        check(six < -4.5 && six > -6.5, "a 6 dB reduction takes about 6 dB away (got " + std::to_string(six) + ")");
    }();
    [&] {   // A tone over the noise keeps its level, and the noise beside it still falls.
        auto d = learned(hissL, hissR);
        const auto tone = sine(1000, 0.4, 2 * second), hiss = noise(2 * second, 0.05, 21);
        auto mixed = tone;
        for (std::size_t i = 0; i < mixed.size(); ++i) mixed[i] += hiss[i];
        const auto out = run(d, mixed, mixed, {}).first;
        double sumSin = 0, sumCos = 0, left = 0;
        const int from = second, count = second / 2;
        for (int i = from; i < from + count; ++i) {
            const double t = 2.0 * pi * 1000.0 * (i - latency) / rate;
            sumSin += out[static_cast<std::size_t>(i)] * std::sin(t); sumCos += out[static_cast<std::size_t>(i)] * std::cos(t);
        }
        const double inPhase = 2.0 * sumSin / count, quadrature = 2.0 * sumCos / count;
        near(std::hypot(inPhase, quadrature), 0.4, 0.02, "the tone keeps its level");
        for (int i = from; i < from + count; ++i) {
            const double t = 2.0 * pi * 1000.0 * (i - latency) / rate;
            const double rest = out[static_cast<std::size_t>(i)] - inPhase * std::sin(t) - quadrature * std::cos(t);
            left += rest * rest;
        }
        const double under = db(std::sqrt(left / count), rms(hiss, from, from + count));
        check(under < -9, "the noise under the tone falls by more than 9 dB (got " + std::to_string(under) + ")");
    }();
    [&] {   // The two channels have their own profiles.
        auto d = learned(hissL, std::vector<float>(hissL.size(), 0.0f));
        const auto l = noise(2 * second, 0.05, 31), r = noise(2 * second, 0.05, 32);
        const auto [a, b] = run(d, l, r, {});
        check(db(rms(a, second, 2 * second), rms(l, second, 2 * second)) < -14, "the noisy side is cleaned");
        near(worstDelayed(b, r, second), 0, 1e-3, "the side that was silent while learning is left alone");
    }();
    [&] {   // Mix and Noise only are lined up with the cleaned sound.
        Denoiser::Settings dry;
        dry.mix = 0;
        auto d = learned(hissL, hissR);
        const auto l = noise(second, 0.3, 41), r = noise(second, 0.3, 42);
        near(worstDelayed(run(d, l, r, dry).first, l, second / 2), 0, 1e-4, "Mix at 0 is the delayed input");
        Denoiser::Settings only;
        only.noiseOnly = true;
        auto clean = learned(hissL, hissR), removed = learned(hissL, hissR);
        const auto kept = run(clean, l, r, {}).first, taken = run(removed, l, r, only).first;
        double worst = 0;
        for (std::size_t i = static_cast<std::size_t>(second) / 2; i < l.size(); ++i)
            worst = std::max(worst, std::abs(static_cast<double>(kept[i]) + taken[i] - l[i - static_cast<std::size_t>(latency)]));
        near(worst, 0, 1e-4, "the cleaned sound plus what was taken away is the input");
    }();
    [&] {   // The block size does not change the sound.
        auto a = learned(hissL, hissR), b = learned(hissL, hissR);
        const auto l = noise(second, 0.2, 51), r = noise(second, 0.2, 52);
        const auto x = run(a, l, r, {}, 512).first, y = run(b, l, r, {}, 37).first;
        double worst = 0;
        for (std::size_t i = 0; i < x.size(); ++i) worst = std::max(worst, std::abs(static_cast<double>(x[i]) - y[i]));
        near(worst, 0, 1e-6, "blocks of 37 and 512 sound the same");
    }();
    [&] {   // Too short a stretch keeps the profile there was.
        auto d = learned(hissL, hissR);
        const auto before = d.profile();
        Denoiser::Settings s;
        s.learn = true;
        const std::vector<float> brief(3584, 0.5f);   // enough for a few frames, not for minLearnFrames
        run(d, brief, brief, s);
        check(d.learnedHops() > 0 && d.learnedHops() < Denoiser::minLearnFrames, "the short stretch is measured, but too briefly");
        s.learn = false;
        run(d, std::vector<float>(64, 0.0f), std::vector<float>(64, 0.0f), s);
        check(d.profile().magnitudes == before.magnitudes, "a stretch shorter than the minimum changes nothing");
        Denoiser fresh;
        fresh.prepare(rate);
        s.learn = true;
        run(fresh, brief, brief, s);
        s.learn = false;
        run(fresh, std::vector<float>(64, 0.0f), std::vector<float>(64, 0.0f), s);
        check(!fresh.hasProfile(), "...and gives no profile where there was none");
    }();
    [&] {   // A profile moves to another instance, also at another sample rate.
        const auto source = learned(hissL, hissR);
        Denoiser copy;
        copy.prepare(rate);
        check(copy.setProfile(source.profile()) && copy.profile().magnitudes == source.profile().magnitudes, "a profile round trips");
        Denoiser faster;
        faster.prepare(96000);
        check(faster.setProfile(source.profile()), "a 48 kHz profile loads at 96 kHz");
        check(faster.profile().sampleRate == rate && faster.profile().magnitudes == source.profile().magnitudes, "...and is kept as it was learned");
        // The same hiss at 96 kHz: only half of its band was ever learned, and that half falls.
        const auto l = noise(4 * second, 0.05, 61);
        const auto out = run(faster, l, l, {}).first;
        const auto low = [&](const std::vector<float>& x) {   // the level around 5 kHz
            double total = 0;
            for (int k = 0; k < 40; ++k) {
                double re = 0, im = 0;
                const double f = 4000 + 50.0 * k;
                for (int i = 2 * second; i < 2 * second + 9600; ++i) {
                    re += x[static_cast<std::size_t>(i)] * std::cos(2 * pi * f * i / 96000); im += x[static_cast<std::size_t>(i)] * std::sin(2 * pi * f * i / 96000);
                }
                total += re * re + im * im;
            }
            return std::sqrt(total);
        };
        const double fell = db(low(out), low(l));
        check(fell < -10, "the learned noise falls at 96 kHz too (got " + std::to_string(fell) + ")");

        // A noise that sits around 1 kHz is still around 1 kHz at 96 kHz, and the same bins (now 2 kHz) are left alone.
        const auto band = [](double centre, double sampleRate, int length) {
            std::vector<float> x(static_cast<std::size_t>(length), 0.0f);
            for (int k = 0; k <= 40; ++k)
                for (int i = 0; i < length; ++i)
                    x[static_cast<std::size_t>(i)] += static_cast<float>(0.01 * std::sin(2 * pi * (centre - 200 + 10.0 * k + 0.37 * (k % 7)) * i / sampleRate + k * k * 1.7));
            return x;
        };
        const auto hum = band(1000, rate, 2 * second);
        const auto humProfile = learned(hum, hum).profile();
        const auto change = [&](double centre) {
            Denoiser d;
            d.prepare(96000);
            check(d.setProfile(humProfile), "the 1 kHz noise loads at 96 kHz");
            const auto x = band(centre, 96000, 2 * second);
            return db(rms(run(d, x, x, {}).first, second, 2 * second), rms(x, second - latency, 2 * second - latency));
        };
        const double same = change(1000), other = change(2000);
        check(same < -8, "noise learned around 1 kHz falls around 1 kHz at 96 kHz (got " + std::to_string(same) + ")");
        near(other, 0, 0.5, "...and sound around 2 kHz stays");

        auto bad = source.profile();
        bad.magnitudes[0][5] = std::numeric_limits<float>::quiet_NaN();
        check(!copy.setProfile(bad), "a profile with a NaN is refused");
        bad = source.profile(); bad.magnitudes[1][5] = -1;
        check(!copy.setProfile(bad), "a negative profile is refused");
        bad = source.profile(); bad.sampleRate = 0;
        check(!copy.setProfile(bad) && copy.hasProfile(), "a profile with no rate is refused, and the old one stays");
        copy.clearProfile();
        check(!copy.hasProfile(), "a profile can be cleared");
    }();
    [&] {   // Reset forgets the sound, not the profile.
        auto d = learned(hissL, hissR);
        run(d, noise(second, 0.5, 71), noise(second, 0.5, 72), {});
        d.reset();
        const auto out = run(d, std::vector<float>(8192, 0.0f), std::vector<float>(8192, 0.0f), {}).first;
        near(peakOf(out, 0, 8192), 0, 1e-9, "silence after a reset");
        check(d.hasProfile(), "the profile survives a reset");
    }();
}

} // namespace livedenoisetests

// Exact-maths tests for the stock effect kernels. No JUCE: these run in seconds.
#include "StockDsp.h"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <random>
#include <string>
#include <vector>

using namespace alien::dsp;

static int failures = 0;
static void check(bool ok, const std::string& message) {
    if (!ok) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message.c_str()); }
}
static void near(double actual, double expected, double tolerance, const std::string& message) {
    if (!(std::abs(actual - expected) <= tolerance)) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s (got %.6f, expected %.6f +/- %.6f)\n", message.c_str(), actual, expected, tolerance);
    }
}

constexpr double rate = 48000.0;

static std::vector<float> sine(double frequency, double amplitude, int count, double sampleRate = rate) {
    std::vector<float> x(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) x[static_cast<std::size_t>(i)] = static_cast<float>(amplitude * std::sin(2.0 * pi * frequency * i / sampleRate));
    return x;
}
static std::vector<float> noise(int count, double amplitude, unsigned seed = 1) {
    std::mt19937 gen(seed); std::uniform_real_distribution<double> d(-1.0, 1.0);
    std::vector<float> x(static_cast<std::size_t>(count));
    for (auto& v : x) v = static_cast<float>(d(gen) * amplitude);
    return x;
}
static double peakOf(const std::vector<float>& x, int from, int to) {
    double p = 0; for (int i = from; i < to; ++i) p = std::max(p, static_cast<double>(std::abs(x[static_cast<std::size_t>(i)]))); return p;
}

// ---------------------------------------------------------------------------
static void smootherTests() {
    Smoother s; s.configure(rate, 10.0); s.reset(0.0); s.setTarget(1.0);
    near(s.advance(480), 1.0 - std::exp(-1.0), 1.0e-9, "smoother reaches 63.2% after one time constant");
    for (int i = 0; i < 100; ++i) s.advance(4800);
    check(s.settled() && s.value() == 1.0, "smoother snaps exactly to its target");
    Smoother t; t.configure(rate, 10.0); t.reset(5.0); t.setTarget(5.0);
    check(t.advance(1) == 5.0 && t.settled(), "a settled smoother does not move");
    // 25 time constants leave a remainder of about 1e-11: tiny but not zero, so only the snap can make it exact.
    Smoother u; u.configure(rate, 10.0); u.reset(0.0); u.setTarget(1.0);
    u.advance(480 * 25);
    check(u.settled() && u.value() == 1.0, "a smoother snaps to its target once the remainder is inaudible, long before it underflows");
    Smoother v; v.configure(rate, 10.0); v.reset(0.0); v.setTarget(1.0);
    v.advance(480 * 10);
    check(!v.settled() && v.value() < 1.0, "...but not while the remainder is still audible (10 time constants)");
    Smoother w; w.configure(rate, 10.0); w.reset(0.0); w.setTarget(-2000.0);
    w.advance(480 * 25);
    check(w.settled() && w.value() == -2000.0, "the snap tolerance scales with the target, so large values and negatives settle too");
}

static void biquadTests() {
    // Peaking bell: exactly the requested gain at its centre, flat far away.
    for (double gain : {12.0, 6.0, -9.0}) {
        const auto c = designBiquad(BiquadKind::peak, 1000, gain, 1.0, rate);
        near(biquadMagnitudeDb(c, 1000, rate), gain, 0.01, "peak gain at centre " + std::to_string(gain));
        check(std::abs(biquadMagnitudeDb(c, 20, rate)) < 0.5 && std::abs(biquadMagnitudeDb(c, 20000, rate)) < 1.0, "peak flat away from centre");
    }
    // Higher Q is narrower.
    const auto wide = designBiquad(BiquadKind::peak, 1000, 12, 0.5, rate), narrow = designBiquad(BiquadKind::peak, 1000, 12, 5.0, rate);
    check(biquadMagnitudeDb(wide, 1500, rate) > biquadMagnitudeDb(narrow, 1500, rate) + 3.0, "Q narrows the bell");
    // Shelves reach the gain on their own side and are flat on the other.
    const auto low = designBiquad(BiquadKind::lowShelf, 200, 6, ParametricEq::shelfQ, rate);
    near(biquadMagnitudeDb(low, 20, rate), 6.0, 0.15, "low shelf boost at 20 Hz");
    near(biquadMagnitudeDb(low, 10000, rate), 0.0, 0.1, "low shelf flat at 10 kHz");
    const auto high = designBiquad(BiquadKind::highShelf, 5000, -8, ParametricEq::shelfQ, rate);
    near(biquadMagnitudeDb(high, 20000, rate), -8.0, 0.5, "high shelf cut at 20 kHz");
    near(biquadMagnitudeDb(high, 100, rate), 0.0, 0.1, "high shelf flat at 100 Hz");
    // At the corner a shelf sits at half its gain (in dB).
    near(biquadMagnitudeDb(designBiquad(BiquadKind::lowShelf, 500, 10, ParametricEq::shelfQ, rate), 500, rate), 5.0, 0.1, "shelf midpoint");
    // No gain is an exact identity, whatever frequency/Q.
    check(designBiquad(BiquadKind::peak, 1234, 0.0, 3.0, rate) == BiquadCoefficients{}, "zero-gain band is the identity");
    // Frequencies beyond Nyquist stay finite and stable.
    const auto extreme = designBiquad(BiquadKind::highShelf, 1.0e6, 12, 1.0, 44100.0);
    check(std::isfinite(extreme.b0) && std::isfinite(extreme.a1) && std::abs(extreme.a2) < 1.0, "extreme frequency is clamped");
    // The time-domain filter agrees with the analytic response.
    const auto bell = designBiquad(BiquadKind::peak, 2000, 9, 1.5, rate);
    for (double f : {500.0, 2000.0, 4500.0}) {
        BiquadState st; double peak = 0;
        const auto x = sine(f, 1.0, 20000);
        for (int i = 0; i < 20000; ++i) { const double y = st.process(bell, x[static_cast<std::size_t>(i)]); if (i > 10000) peak = std::max(peak, std::abs(y)); }
        near(20.0 * std::log10(peak), biquadMagnitudeDb(bell, f, rate), 0.05, "filter matches its response at " + std::to_string(f));
    }
}

static ParametricEq::Settings flatEq() { return {}; }

static void eqTests() {
    ParametricEq eq; eq.prepare(rate);
    // Flat is bit-exact pass-through.
    auto l = noise(5000, 0.8, 3), r = noise(5000, 0.8, 4); const auto l0 = l, r0 = r;
    eq.process(l.data(), r.data(), 5000, flatEq());
    check(l == l0 && r == r0, "a flat EQ leaves audio bit-identical");
    // +12 dB bell at 1 kHz.
    ParametricEq::Settings bell; bell.band[1] = {1000, 12, 1.0};
    eq.prepare(rate);
    auto tone = sine(1000, 0.1, 24000), tone2 = tone;
    eq.process(tone.data(), tone2.data(), 24000, bell);
    near(20 * std::log10(peakOf(tone, 12000, 24000) / 0.1), 12.0, 0.1, "EQ boosts the centre frequency by the set gain");
    eq.prepare(rate);
    auto low = sine(100, 0.1, 24000), low2 = low;
    eq.process(low.data(), low2.data(), 24000, bell);
    near(20 * std::log10(peakOf(low, 12000, 24000) / 0.1), biquadMagnitudeDb(designBiquad(BiquadKind::peak, 1000, 12, 1.0, rate), 100, rate), 0.1, "EQ leaves distant frequencies near flat");
    // Output trim.
    ParametricEq::Settings trim; trim.outputDb = -6.0;
    eq.prepare(rate);
    auto a = sine(440, 0.5, 4800), b = a;
    eq.process(a.data(), b.data(), 4800, trim);
    near(peakOf(a, 2400, 4800), 0.5 * dbToGain(-6.0), 1.0e-4, "output trim");
    // Channels are independent.
    eq.prepare(rate);
    auto left = sine(1000, 0.3, 4800), right = std::vector<float>(4800, 0.0f);
    eq.process(left.data(), right.data(), 4800, bell);
    check(peakOf(right, 0, 4800) == 0.0, "EQ does not leak left into right");
    // Splitting into odd blocks changes nothing while settings are constant.
    ParametricEq::Settings busy; busy.band[0] = {120, 5, 1}; busy.band[1] = {700, -7, 2}; busy.band[2] = {3000, 6, 0.8}; busy.band[3] = {9000, -4, 1}; busy.outputDb = 1.5;
    const auto in = noise(6000, 0.5, 8);
    auto wholeL = in, wholeR = in, partL = in, partR = in;
    eq.prepare(rate); eq.process(wholeL.data(), wholeR.data(), 6000, busy);
    eq.prepare(rate);
    for (int pos = 0, size = 1; pos < 6000; pos += size, size = size * 3 % 211 + 1) {
        const int n = std::min(size, 6000 - pos); eq.process(partL.data() + pos, partR.data() + pos, n, busy);
    }
    double worst = 0; for (int i = 0; i < 6000; ++i) worst = std::max(worst, static_cast<double>(std::abs(wholeL[static_cast<std::size_t>(i)] - partL[static_cast<std::size_t>(i)])));
    check(worst < 1.0e-6, "EQ output does not depend on block size (worst " + std::to_string(worst) + ")");
    // A sudden +12 dB change is smoothed: no click.
    eq.prepare(rate);
    auto s1 = sine(1000, 0.2, 9600), s2 = s1;
    eq.process(s1.data(), s2.data(), 4800, flatEq());
    eq.process(s1.data() + 4800, s2.data() + 4800, 4800, bell);
    double step = 0; for (int i = 4801; i < 9600; ++i) step = std::max(step, static_cast<double>(std::abs(s1[static_cast<std::size_t>(i)] - s1[static_cast<std::size_t>(i - 1)])));
    check(step < 2.0 * 0.2 * 4.0 * 2 * pi * 1000 / rate, "a gain change does not click (largest step " + std::to_string(step) + ")");
    // Settles on the final response.
    check(peakOf(s1, 8400, 9600) > 0.2 * 3.8, "EQ reaches the new gain after the change");
}

// ---------------------------------------------------------------------------
static void compressorCurveTests() {
    near(compressorReductionDb(-30, -18, 4, 0), 0, 1e-12, "no reduction below threshold");
    near(compressorReductionDb(-18, -18, 4, 0), 0, 1e-12, "no reduction exactly at threshold (hard knee)");
    near(compressorReductionDb(-8, -18, 4, 0), 7.5, 1e-9, "10 dB over at 4:1 is reduced by 7.5 dB");
    near(compressorReductionDb(-8, -18, 20, 0), 9.5, 1e-9, "10 dB over at 20:1 is reduced by 9.5 dB");
    near(compressorReductionDb(-8, -18, 1, 0), 0, 1e-12, "1:1 never reduces");
    // Soft knee: half the knee below threshold it just starts; at threshold it is (1-1/R)*knee/8.
    near(compressorReductionDb(-21, -18, 4, 6), 0, 1e-12, "knee starts half its width below the threshold");
    near(compressorReductionDb(-18, -18, 4, 6), 0.75 * 6.0 / 8.0, 1e-9, "knee value at the threshold");
    near(compressorReductionDb(-15, -18, 4, 6), 0.75 * 3.0, 1e-9, "knee joins the straight line at its upper edge");
    for (double over = -4; over < 4; over += 0.01) // continuous and monotonic through the knee
        check(compressorReductionDb(-18 + over + 0.01, -18, 4, 6) >= compressorReductionDb(-18 + over, -18, 4, 6) - 1e-12, "curve is monotonic");
}

static double steadyOutputDb(double inputDb, const Compressor::Settings& s, double frequency = 1000) {
    Compressor c; c.prepare(rate);
    const int count = static_cast<int>(rate * 3);
    auto l = sine(frequency, dbToGain(inputDb), count), r = l;
    c.process(l.data(), r.data(), count, s);
    return gainToDb(peakOf(l, count - 9600, count));
}

static void compressorTests() {
    Compressor::Settings hard; hard.thresholdDb = -18; hard.ratio = 4; hard.kneeDb = 0; hard.attackMs = 5; hard.releaseMs = 50;
    near(steadyOutputDb(-6, hard), -18 + 12.0 / 4.0, 0.35, "12 dB over at 4:1 comes out 3 dB over");
    near(steadyOutputDb(-6, {-18, 10, 5, 50, 0, 0, 1}), -18 + 12.0 / 10.0, 0.35, "10:1");
    near(steadyOutputDb(-30, hard), -30, 0.01, "below the threshold the level is untouched");
    near(steadyOutputDb(-30, {-18, 4, 5, 50, 0, 6, 1}), -24, 0.01, "makeup gain adds");
    near(steadyOutputDb(-6, {-18, 4, 5, 50, 0, 0, 0}), -6, 0.01, "mix 0 is the dry signal");
    {
        const double wet = steadyOutputDb(-6, {-18, 4, 5, 50, 0, 0, 1});
        const double half = steadyOutputDb(-6, {-18, 4, 5, 50, 0, 0, 0.5});
        check(half > wet + 0.3 && half < -6.0 - 0.3, "parallel mix lies between wet and dry");
    }
    // Below threshold the code path is an exact copy.
    {
        Compressor c; c.prepare(rate);
        auto l = noise(4000, 0.05, 11), r = noise(4000, 0.05, 12); const auto l0 = l, r0 = r;
        c.process(l.data(), r.data(), 4000, {-18, 4, 10, 100, 6, 0, 0.6});
        check(l == l0 && r == r0, "a quiet signal passes through bit-exactly");
    }
    // Attack: reduction reaches 63.2% of its target after one attack time constant.
    {
        Compressor c; c.prepare(rate);
        const int total = static_cast<int>(rate * 0.2), attackSamples = static_cast<int>(rate * 0.02);
        std::vector<float> l(static_cast<std::size_t>(total), 0.5f), r = l;
        // measure gain per sample by feeding DC and watching the output
        c.process(l.data(), r.data(), total, {-30, 10, 20, 500, 0, 0, 1});
        const double target = compressorReductionDb(gainToDb(0.5), -30, 10, 0);
        const double atAttack = -gainToDb(l[static_cast<std::size_t>(attackSamples)] / 0.5);
        near(atAttack / target, 1.0 - std::exp(-1.0), 0.02, "attack time constant");
        near(-gainToDb(l[static_cast<std::size_t>(total - 1)] / 0.5) / target, 1.0, 0.01, "attack settles at the full reduction");
    }
    // Release: after the signal stops, half the reduction is gone in about ln(2) * release (+ detector fall).
    {
        Compressor c; c.prepare(rate);
        const int loud = static_cast<int>(rate * 1.0), quiet = static_cast<int>(rate * 2.0);
        std::vector<float> l(static_cast<std::size_t>(loud + quiet), 0.0f);
        for (int i = 0; i < loud; ++i) l[static_cast<std::size_t>(i)] = 0.5f;
        for (int i = loud; i < loud + quiet; ++i) l[static_cast<std::size_t>(i)] = 0.001f; // tiny signal to read the gain
        auto r = l;
        c.process(l.data(), r.data(), loud + quiet, {-30, 10, 5, 500, 0, 0, 1});
        const double start = compressorReductionDb(gainToDb(0.5), -30, 10, 0);
        int half = -1;
        for (int i = loud; i < loud + quiet; ++i) if (-gainToDb(l[static_cast<std::size_t>(i)] / 0.001) < start / 2) { half = i - loud; break; }
        check(half > 0, "reduction does release");
        const double seconds = half / rate;
        check(seconds > 0.33 && seconds < 0.46, "release time constant (half-way after " + std::to_string(seconds) + " s)");
    }
    // Linked detection: a loud left channel also pulls down the right one equally.
    {
        Compressor c; c.prepare(rate);
        std::vector<float> l(24000, 0.5f), r(24000, 0.01f);
        c.process(l.data(), r.data(), 24000, {-30, 10, 5, 100, 0, 0, 1});
        near(static_cast<double>(r[23999]) / 0.01, static_cast<double>(l[23999]) / 0.5, 1.0e-6, "both channels receive the same gain");
        check(l[23999] / 0.5 < 0.5, "the loud channel is reduced");
    }
    {   // ...and the same when the loud channel is the right one.
        Compressor c; c.prepare(rate);
        std::vector<float> l(24000, 0.01f), r(24000, 0.5f);
        c.process(l.data(), r.data(), 24000, {-30, 10, 5, 100, 0, 0, 1});
        near(static_cast<double>(l[23999]) / 0.01, static_cast<double>(r[23999]) / 0.5, 1.0e-6, "both channels receive the same gain (loud right channel)");
        check(r[23999] / 0.5 < 0.5, "a loud right channel is reduced too");
    }
    // The meter reports reduction.
    {
        Compressor c; c.prepare(rate);
        std::vector<float> l(24000, 0.5f), r = l;
        c.process(l.data(), r.data(), 24000, {-30, 10, 5, 100, 0, 0, 1});
        near(c.lastBlockReductionDb(), compressorReductionDb(gainToDb(0.5), -30, 10, 0), 0.05, "meter shows the reduction");
    }
    // Extremes stay finite.
    for (double ratio : {1.0, 20.0}) for (double attack : {0.1, 200.0}) for (double release : {5.0, 2000.0}) for (double knee : {0.0, 24.0}) {
        Compressor c; c.prepare(rate);
        auto l = noise(9600, 4.0, 5), r = noise(9600, 4.0, 6);
        c.process(l.data(), r.data(), 9600, {-60, ratio, attack, release, knee, 24, 1});
        bool ok = true; for (int i = 0; i < 9600; ++i) ok = ok && std::isfinite(l[static_cast<std::size_t>(i)]) && std::isfinite(r[static_cast<std::size_t>(i)]);
        check(ok, "compressor stays finite at extreme settings");
    }
}

// ---------------------------------------------------------------------------
static void delayLineTests() {
    FractionalDelayLine line; line.prepare(100);
    for (int i = 1; i <= 250; ++i) line.push(static_cast<float>(i));
    for (int k : {2, 3, 10, 57, 100}) near(line.read(k), 250 - k + 1, 1e-4, "integer read " + std::to_string(k));
    near(line.read(10.5), 250 - 10.5 + 1, 1e-3, "a ramp interpolates exactly between samples");
    near(line.read(1000), line.read(100), 0, "reads beyond the buffer are clamped");
}

static void delayTests() {
    const int d = 480; // 10 ms
    StereoDelay::Settings s; s.timeMs = 10; s.feedback = 0; s.toneHz = 20000; s.mix = 1; s.pingPong = false;
    {
        StereoDelay delay; delay.prepare(rate);
        std::vector<float> l(2000, 0.0f), r(2000, 0.0f); l[0] = 1.0f;
        delay.process(l.data(), r.data(), 2000, s);
        near(l[d], 1.0, 1e-6, "echo lands exactly on the delay time");
        double elsewhere = 0; for (int i = 0; i < 2000; ++i) if (i != d) elsewhere = std::max(elsewhere, static_cast<double>(std::abs(l[static_cast<std::size_t>(i)])));
        check(elsewhere < 1e-6, "no other output without feedback");
        check(peakOf(r, 0, 2000) == 0.0, "the right channel stays silent");
    }
    s.feedback = 0.5;
    {
        StereoDelay delay; delay.prepare(rate);
        std::vector<float> l(4000, 0.0f), r(4000, 0.0f); l[0] = 1.0f;
        delay.process(l.data(), r.data(), 4000, s);
        for (int k = 1; k <= 7; ++k) near(l[static_cast<std::size_t>(d * k)], std::pow(0.5, k - 1), 1e-5, "feedback echo " + std::to_string(k));
    }
    {   // Ping-pong: the echoes alternate sides and the mono sum enters the left line.
        StereoDelay::Settings pp = s; pp.pingPong = true;
        StereoDelay delay; delay.prepare(rate);
        std::vector<float> l(4000, 0.0f), r(4000, 0.0f); l[0] = 1.0f;
        delay.process(l.data(), r.data(), 4000, pp);
        near(l[d], 0.5, 1e-6, "ping-pong first echo is on the left"); near(r[d], 0.0, 1e-6, "...and not on the right");
        near(r[2 * d], 0.25, 1e-6, "second echo is on the right"); near(l[2 * d], 0.0, 1e-6, "...not on the left");
        near(l[3 * d], 0.125, 1e-6, "third echo is back on the left");
    }
    {   // Mix.
        StereoDelay::Settings m = s; m.feedback = 0; m.mix = 0.25;
        StereoDelay delay; delay.prepare(rate);
        std::vector<float> l(1000, 0.0f), r(1000, 0.0f); l[0] = 1.0f;
        delay.process(l.data(), r.data(), 1000, m);
        near(l[0], 0.75, 1e-6, "dry part of the mix"); near(l[d], 0.25, 1e-6, "wet part of the mix");
    }
    {   // Tone filter darkens repeats; wide open leaves them alone.
        auto energy = [&](double toneHz) {
            StereoDelay::Settings t = s; t.feedback = 0.9; t.toneHz = toneHz; t.mix = 1;
            StereoDelay delay; delay.prepare(rate);
            auto l = sine(10000, 0.5, 9600), r = l; delay.process(l.data(), r.data(), 9600, t);
            double sum = 0; for (int i = 4800; i < 9600; ++i) sum += static_cast<double>(l[static_cast<std::size_t>(i)]) * l[static_cast<std::size_t>(i)];
            return sum;
        };
        check(energy(1000) < 0.1 * energy(20000), "tone control removes high frequencies from the repeats");
    }
    {   // A fractional delay is a true time shift of a low tone.
        StereoDelay::Settings f = s; f.timeMs = 10.3; f.feedback = 0; f.mix = 1;
        StereoDelay delay; delay.prepare(rate);
        auto l = sine(440, 0.8, 8000), r = l; delay.process(l.data(), r.data(), 8000, f);
        double worst = 0; const double D = 10.3 * 0.001 * rate;
        for (int i = 2000; i < 8000; ++i) worst = std::max(worst, std::abs(l[static_cast<std::size_t>(i)] - 0.8 * std::sin(2 * pi * 440 * (i - D) / rate)));
        check(worst < 2e-3, "fractional delay time shifts a sine accurately (error " + std::to_string(worst) + ")");
    }
    {   // Changing the time glides instead of jumping; the delay never reads out of range.
        StereoDelay delay; delay.prepare(rate);
        StereoDelay::Settings a = s; a.timeMs = 50; a.feedback = 0.7; a.mix = 0.5;
        auto l = noise(48000, 0.5, 9), r = noise(48000, 0.5, 10);
        delay.process(l.data(), r.data(), 24000, a);
        a.timeMs = 3000;
        delay.process(l.data() + 24000, r.data() + 24000, 24000, a);
        bool ok = true; for (int i = 0; i < 48000; ++i) ok = ok && std::isfinite(l[static_cast<std::size_t>(i)]) && std::abs(l[static_cast<std::size_t>(i)]) < 20.0f;
        check(ok, "delay stays finite and bounded while its time changes");
        StereoDelay::Settings huge = a; huge.timeMs = 1.0e6;
        delay.process(l.data(), r.data(), 1000, huge); // clamps, does not crash
    }
    near(syncedDelayMs(2, 120), 250, 1e-9, "1/8 at 120 BPM");
    near(syncedDelayMs(4, 120), 500, 1e-9, "1/4 at 120 BPM");
    near(syncedDelayMs(0, 120), 125, 1e-9, "1/16 at 120 BPM");
    near(syncedDelayMs(1, 90), 60000.0 / 90 / 3, 1e-9, "1/8 triplet at 90 BPM");
    near(syncedDelayMs(3, 120), 375, 1e-9, "dotted 1/8");
    near(syncedDelayMs(7, 120), 2000, 1e-9, "one bar at 120 BPM");
    near(syncedDelayMs(2, 0), syncedDelayMs(2, 20), 1e-9, "tempo is clamped");
    near(delayTailSeconds(500, 0.5), 0.5 * 11, 1e-9, "tail of a 500 ms, 50% delay");
    near(delayTailSeconds(500, 0), 0.5, 1e-9, "tail without feedback");
    near(delayTailSeconds(2000, 0.95), 30, 1e-9, "tail is capped");
}

// ---------------------------------------------------------------------------
static void slidingMinimumTests() {
    for (int window : {1, 2, 5, 96}) {
        SlidingMinimum m; m.prepare(window);
        std::mt19937 gen(static_cast<unsigned>(window)); std::uniform_real_distribution<double> d(0.0, 1.0);
        std::vector<double> history;
        bool ok = true;
        for (int i = 0; i < 3000; ++i) {
            const double v = d(gen); history.push_back(v);
            double expected = 1.0e9; for (int k = std::max(0, i - window + 1); k <= i; ++k) expected = std::min(expected, history[static_cast<std::size_t>(k)]);
            ok = ok && m.push(v) == expected;
        }
        check(ok, "sliding minimum equals brute force, window " + std::to_string(window));
    }
}

static std::vector<float> runLimiter(Limiter& lim, std::vector<float> l, std::vector<float> r, const Limiter::Settings& s, int block) {
    for (std::size_t pos = 0; pos < l.size(); pos += static_cast<std::size_t>(block)) {
        const int n = static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(block), l.size() - pos));
        lim.process(l.data() + pos, r.data() + pos, n, s);
    }
    l.insert(l.end(), r.begin(), r.end()); // left then right, for comparison
    return l;
}

static void limiterTests() {
    Limiter probe; probe.prepare(48000);
    check(probe.latencySamples() == 95, "look-ahead of 2 ms at 48 kHz is 95 samples of latency");
    { Limiter p; p.prepare(44100); check(p.latencySamples() == 87, "look-ahead at 44.1 kHz"); }
    { Limiter p; p.prepare(96000); check(p.latencySamples() == 191, "look-ahead at 96 kHz"); }

    const double ceilingDb = -6.0, ceiling = dbToGain(ceilingDb);
    const Limiter::Settings s{0, ceilingDb, 100};
    struct Case { const char* name; std::vector<float> signal; };
    std::vector<Case> cases;
    cases.push_back({"loud noise", noise(48000, 10.0, 21)});
    { std::vector<float> step(48000, 0.0f); for (int i = 4000; i < 48000; ++i) step[static_cast<std::size_t>(i)] = 5.0f; cases.push_back({"DC step", step}); }
    { std::vector<float> alt(48000); for (int i = 0; i < 48000; ++i) alt[static_cast<std::size_t>(i)] = (i % 2 ? -3.0f : 3.0f); cases.push_back({"alternating full scale", alt}); }
    { std::vector<float> one(48000, 0.0f); one[10000] = 1000.0f; cases.push_back({"single huge impulse", one}); }
    { auto burst = sine(220, 0.05, 48000); for (int i = 20000; i < 20300; ++i) burst[static_cast<std::size_t>(i)] *= 200.0f; cases.push_back({"short loud burst", burst}); }
    { std::vector<float> ramp(48000); for (int i = 0; i < 48000; ++i) ramp[static_cast<std::size_t>(i)] = static_cast<float>(i) / 2000.0f; cases.push_back({"rising ramp", ramp}); }
    for (const auto& c : cases) {
        for (int block : {1, 7, 64, 513}) {
            Limiter lim; lim.prepare(48000);
            const auto out = runLimiter(lim, c.signal, c.signal, s, block);
            check(peakOf(out, 0, static_cast<int>(out.size())) <= ceiling + 1e-6, std::string("limiter never exceeds its ceiling: ") + c.name + ", block " + std::to_string(block));
        }
    }
    // Block size does not matter.
    {
        Limiter a, b; a.prepare(48000); b.prepare(48000);
        const auto sig = noise(30000, 3.0, 5);
        check(runLimiter(a, sig, sig, s, 1) == runLimiter(b, sig, sig, s, 511), "limiter output does not depend on block size");
    }
    // A quiet signal is only delayed.
    {
        Limiter lim; lim.prepare(48000);
        const auto x = noise(20000, 0.3, 31);
        auto l = x, r = x; lim.process(l.data(), r.data(), 20000, {0, -0.3, 100});
        bool same = true; for (int i = 95; i < 20000; ++i) same = same && l[static_cast<std::size_t>(i)] == x[static_cast<std::size_t>(i - 95)];
        check(same, "below the ceiling the signal is untouched, only delayed by the reported latency");
        check(peakOf(l, 0, 95) == 0.0, "the look-ahead pre-roll is silent");
    }
    // Input gain.
    {
        Limiter lim; lim.prepare(48000);
        auto l = sine(1000, 0.1, 9600), r = l;
        lim.process(l.data(), r.data(), 9600, {12, 0, 100});
        near(peakOf(l, 4800, 9600), 0.1 * dbToGain(12.0), 2e-4, "input gain");
    }
    // Sustained overload: the gain settles on ceiling/peak, and the meter shows it.
    {
        Limiter lim; lim.prepare(48000);
        std::vector<float> l(48000, 1.0f), r = l;
        lim.process(l.data(), r.data(), 48000, s);
        near(l[47999], ceiling, 1e-5, "sustained overload sits on the ceiling");
        std::vector<float> l2(4800, 1.0f), r2 = l2; lim.process(l2.data(), r2.data(), 4800, s);
        near(lim.lastBlockReductionDb(), -ceilingDb, 0.05, "meter shows the reduction");
    }
    // Release: gain returns to unity after a burst.
    {
        Limiter lim; lim.prepare(48000);
        std::vector<float> l(96000, 0.0f);
        for (int i = 0; i < 4800; ++i) l[static_cast<std::size_t>(i)] = 4.0f;
        for (int i = 4800; i < 96000; ++i) l[static_cast<std::size_t>(i)] = 0.1f;
        auto r = l; lim.process(l.data(), r.data(), 96000, {0, -6.0, 100});
        check(l[9700] < 0.1f * 0.9f, "gain is still recovering 0.1 s after the burst (release is gradual)");
        check(l[9700] > 0.1f * 0.4f, "...and is already coming back");
        near(l[95999], 0.1, 1e-4, "gain fully recovers after the release time");
    }
    // A ceiling above 0 dBFS is refused: the output still cannot pass full scale.
    {
        Limiter lim; lim.prepare(48000);
        auto l = noise(20000, 10.0, 41), r = noise(20000, 10.0, 42);
        lim.process(l.data(), r.data(), 20000, {0, 6.0, 100});
        check(peakOf(l, 0, 20000) <= 1.0 && peakOf(r, 0, 20000) <= 1.0, "a +6 dB ceiling is clamped to 0 dBFS");
        check(peakOf(l, 0, 20000) > 0.9, "...and the limiter still lets signal through up to full scale");
    }
    // Fuzz: random settings and levels never break the ceiling.
    {
        std::mt19937 gen(99); std::uniform_real_distribution<double> unit(0.0, 1.0);
        bool ok = true;
        for (int round = 0; round < 300 && ok; ++round) {
            Limiter::Settings f{unit(gen) * 24.0, -unit(gen) * 12.0, 1.0 + unit(gen) * 999.0};
            Limiter lim; lim.prepare(round % 3 == 0 ? 44100 : round % 3 == 1 ? 48000 : 96000);
            auto l = noise(3000, unit(gen) * 20.0, static_cast<unsigned>(round)), r = noise(3000, unit(gen) * 20.0, static_cast<unsigned>(round + 1000));
            for (int i = 0; i < 3000; i += 1 + static_cast<int>(unit(gen) * 40)) if (unit(gen) < 0.1) l[static_cast<std::size_t>(i)] = static_cast<float>(unit(gen) * 1000.0);
            lim.process(l.data(), r.data(), 3000, f);
            ok = peakOf(l, 0, 3000) <= dbToGain(f.ceilingDb) + 1e-6 && peakOf(r, 0, 3000) <= dbToGain(f.ceilingDb) + 1e-6;
        }
        check(ok, "limiter keeps its ceiling for random settings and levels");
    }
}

// The export's true-peak meter (BS.1770-5 Annex 2) over one channel: what a limiter in true-peak mode must hold.
// Measured over the steady section only (no zero tail: stopping a signal dead makes the filter ring, which is not the limiter's doing).
static double truePeakOf(const std::vector<float>& x, int from = 0) {
    constexpr int taps = alien::TruePeak48k::taps;
    double peak = 0;
    for (std::size_t i = static_cast<std::size_t>(from) + taps; i < x.size(); ++i) {
        peak = std::max(peak, static_cast<double>(std::abs(x[i])));
        for (const auto& phase : alien::TruePeak48k::coefficients) {
            double v = 0;
            for (int tap = 0; tap < taps; ++tap) v += phase[tap] * x[i - static_cast<std::size_t>(tap)];
            peak = std::max(peak, std::abs(v) / 8192.0);
        }
    }
    return peak;
}

static void truePeakLimiterTests() {
    const double ceilingDb = -1.0, ceiling = dbToGain(ceilingDb);
    // A tone at a quarter of the sample rate, 45 degrees in: every sample reads 0.707 of the amplitude, but the
    // waveform between them reaches the full amplitude. Samples stay under the ceiling; the true peak does not.
    const auto quarterTone = [](double sampleRate, int count) {
        std::vector<float> x(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i) x[static_cast<std::size_t>(i)] = static_cast<float>(std::sin(2.0 * pi * (sampleRate / 4.0) * i / sampleRate + pi / 4.0));
        return x;
    };
    for (double sampleRate : {44100.0, 48000.0, 96000.0}) {
        const int count = static_cast<int>(sampleRate);
        const std::string at = " at " + std::to_string(static_cast<int>(sampleRate)) + " Hz";
        auto in = quarterTone(sampleRate, count);
        {
            Limiter lim; lim.prepare(sampleRate);
            auto l = in, r = in; lim.process(l.data(), r.data(), count, {0, ceilingDb, 100, false});
            check(peakOf(l, count / 2, count) <= ceiling && truePeakOf(l, count / 2) > ceiling * 1.05,
                  "without true peak a quarter-rate tone passes its sample ceiling but not its true-peak ceiling" + at);
        }
        {
            Limiter lim; lim.prepare(sampleRate);
            auto l = in, r = in; lim.process(l.data(), r.data(), count, {0, ceilingDb, 100, true});
            check(truePeakOf(l, count / 2) <= ceiling * 1.012, "true peak holds a quarter-rate tone to the ceiling (0.1 dB)" + at);
            check(truePeakOf(l, count / 2) >= ceiling * 0.97, "...without pulling it down further than it must" + at);
        }
    }
    // Hot noise, any block size: the sample peak never passes the ceiling and the true peak stays within 0.1 dB of it.
    for (int block : {1, 7, 64, 480, 1000}) {
        Limiter lim; lim.prepare(48000);
        auto l = noise(48000, 4.0, 71), r = noise(48000, 4.0, 72);
        const auto out = runLimiter(lim, l, r, {3, ceilingDb, 80, true}, block);
        const std::vector<float> left(out.begin(), out.begin() + 48000), right(out.begin() + 48000, out.end());
        check(peakOf(left, 0, 48000) <= ceiling && peakOf(right, 0, 48000) <= ceiling, "true peak keeps the sample ceiling, block " + std::to_string(block));
        check(truePeakOf(left) <= ceiling * 1.012 && truePeakOf(right) <= ceiling * 1.012, "true peak holds noise to the ceiling (0.1 dB), block " + std::to_string(block));
    }
    // The latency is the look-ahead in both modes, and block size changes nothing.
    {
        Limiter lim; lim.prepare(48000);
        check(lim.latencySamples() == 95, "true peak adds no latency");
        auto l = noise(9600, 3.0, 81), r = noise(9600, 3.0, 82);
        Limiter a, b; a.prepare(48000); b.prepare(48000);
        check(runLimiter(a, l, r, {0, -3.0, 100, true}, 9600) == runLimiter(b, l, r, {0, -3.0, 100, true}, 113), "true peak is block-size independent");
    }
    // A quiet signal is left alone, whichever mode.
    {
        Limiter lim; lim.prepare(48000);
        auto l = sine(1000, 0.1, 9600), r = l;
        lim.process(l.data(), r.data(), 9600, {0, -1.0, 100, true});
        near(peakOf(l, 4800, 9600), 0.1, 2e-4, "true peak leaves a quiet tone alone");
        check(lim.lastBlockReductionDb() < 0.01, "...and reports no reduction");
    }
    // Switching the mode while audio plays is click-free: the same sine, toggled every block, stays smooth and under the ceiling.
    {
        Limiter lim; lim.prepare(48000);
        auto l = quarterTone(48000, 48000), r = l;
        for (int pos = 0, n = 0; pos < 48000; pos += 480, ++n) lim.process(l.data() + pos, r.data() + pos, 480, {0, ceilingDb, 100, n % 2 == 0});
        double largestStep = 0; bool finite = true;
        for (int i = 24001; i < 48000; ++i) { largestStep = std::max(largestStep, std::abs(double(l[static_cast<std::size_t>(i)]) - l[static_cast<std::size_t>(i - 1)])); finite = finite && std::isfinite(l[static_cast<std::size_t>(i)]); }
        check(finite && peakOf(l, 24000, 48000) <= ceiling, "toggling true peak mid-stream stays finite and under the ceiling");
        check(largestStep < 1.6, "...with no step bigger than the tone's own swing");
    }
}

static void filterTests() {
    using Mode = FilterMode;
    const double fc = 1000.0;
    // Second-order shapes.
    const auto lp = designFilter(Mode::lowPass, fc, MultimodeFilter::butterworthQ, rate);
    near(biquadMagnitudeDb(lp, 1.0, rate), 0.0, 0.01, "low-pass passes DC at unity");
    near(biquadMagnitudeDb(lp, fc, rate), -3.0103, 0.02, "Butterworth low-pass is -3 dB at the cutoff");
    check(biquadMagnitudeDb(lp, 2.0 * fc, rate) < -11.5 && biquadMagnitudeDb(lp, 2.0 * fc, rate) > -13.0, "12 dB/oct one octave above the cutoff");
    const auto hp = designFilter(Mode::highPass, fc, MultimodeFilter::butterworthQ, rate);
    near(biquadMagnitudeDb(hp, 20000.0, rate), 0.0, 0.1, "high-pass passes highs at unity");
    near(biquadMagnitudeDb(hp, fc, rate), -3.0103, 0.02, "high-pass is -3 dB at the cutoff");
    check(biquadMagnitudeDb(hp, 20.0, rate) < -60.0, "high-pass removes 20 Hz");
    const auto bp = designFilter(Mode::bandPass, fc, 2.0, rate);
    near(biquadMagnitudeDb(bp, fc, rate), 0.0, 0.01, "band-pass is 0 dB at its centre");
    check(biquadMagnitudeDb(bp, fc / 8.0, rate) < -20.0 && biquadMagnitudeDb(bp, fc * 8.0, rate) < -20.0, "band-pass rejects both sides");
    const auto notch = designFilter(Mode::notch, fc, 2.0, rate);
    check(biquadMagnitudeDb(notch, fc, rate) < -60.0, "notch removes its centre");
    near(biquadMagnitudeDb(notch, fc / 10.0, rate), 0.0, 0.2, "notch leaves distant frequencies alone");
    // Resonance: a high-Q low-pass peaks by about the Q (in dB) near the cutoff.
    const auto resonant = designFilter(Mode::lowPass, fc, 4.0, rate);
    near(biquadMagnitudeDb(resonant, fc, rate), 20.0 * std::log10(4.0), 0.2, "resonance lifts the cutoff by the Q");

    // 24 dB/oct: default resonance is an exact fourth-order Butterworth.
    MultimodeFilter::Settings steep; steep.steep = true; steep.frequency = fc;
    const auto q = MultimodeFilter::stageQ(true, MultimodeFilter::butterworthQ);
    near(q[0], MultimodeFilter::fourthOrderQ[0], 1e-12, "first steep stage keeps the Butterworth Q");
    near(q[1], MultimodeFilter::fourthOrderQ[1], 1e-12, "second steep stage too, at the default resonance");
    near(MultimodeFilter::responseDb(steep, fc, rate), -3.0103, 0.02, "24 dB/oct Butterworth is -3 dB at the cutoff");
    const double octave = MultimodeFilter::responseDb(steep, 2.0 * fc, rate);
    check(octave < -23.0 && octave > -25.5, "24 dB/oct one octave above the cutoff (" + std::to_string(octave) + ")");
    MultimodeFilter::Settings gentle = steep; gentle.steep = false;
    check(MultimodeFilter::responseDb(steep, 8.0 * fc, rate) < MultimodeFilter::responseDb(gentle, 8.0 * fc, rate) - 30.0, "steep slope removes far more");

    auto steadyPeak = [](const std::vector<float>& x) { return peakOf(x, static_cast<int>(x.size()) / 2, static_cast<int>(x.size())); };
    // Processing: a low-pass keeps the bass and removes the treble.
    {
        MultimodeFilter f; f.prepare(rate);
        MultimodeFilter::Settings s; s.frequency = fc;
        auto low = sine(100.0, 0.5, 9600), lowR = low;
        f.process(low.data(), lowR.data(), 9600, s);
        near(steadyPeak(low), 0.5, 0.01, "100 Hz passes a 1 kHz low-pass");
        MultimodeFilter g; g.prepare(rate);
        auto high = sine(10000.0, 0.5, 9600), highR = high;
        g.process(high.data(), highR.data(), 9600, s);
        check(steadyPeak(high) < 0.5 * dbToGain(-35.0), "10 kHz is removed by a 1 kHz low-pass");
    }
    // Mix 0 is exact pass-through; output gain applies to the dry path too.
    {
        MultimodeFilter f; f.prepare(rate);
        MultimodeFilter::Settings s; s.mix = 0.0;
        const auto input = noise(4096, 0.7, 3);
        auto l = input, r = input;
        f.process(l.data(), r.data(), 4096, s);
        check(l == input && r == input, "mix 0 is bit-exact pass-through");
        MultimodeFilter g; g.prepare(rate);
        s.outputDb = 6.0;
        auto a = input, b = input;
        g.process(a.data(), b.data(), 4096, s);
        near(a[1000] / input[1000], dbToGain(6.0), 1e-5, "output level is applied");
    }
    // Switching mode fades out, switches with clean state and fades back in: no click.
    {
        MultimodeFilter f; f.prepare(rate);
        MultimodeFilter::Settings s; s.frequency = 5000.0;
        auto l = sine(100.0, 0.5, 24000), r = l;
        f.process(l.data(), r.data(), 12000, s);
        s.mode = Mode::highPass;
        f.process(l.data() + 12000, r.data() + 12000, 200, s);
        check(f.activeMode() == Mode::highPass, "the switch completes within a few milliseconds");
        f.process(l.data() + 12200, r.data() + 12200, 11800, s);
        double jump = 0;
        for (int i = 11000; i < 13000; ++i) jump = std::max(jump, static_cast<double>(std::abs(l[static_cast<std::size_t>(i)] - l[static_cast<std::size_t>(i - 1)])));
        check(jump < 0.02, "switching low-pass to high-pass does not click (largest step " + std::to_string(jump) + ")");
        check(peakOf(l, 18000, 24000) < 0.5 * dbToGain(-50.0), "after the switch the 100 Hz tone is removed by the high-pass");
        MultimodeFilter g; g.prepare(rate);
        MultimodeFilter::Settings t; t.frequency = 300.0;
        auto a = sine(100.0, 0.5, 24000), b = a;
        g.process(a.data(), b.data(), 12000, t);
        t.steep = true;
        g.process(a.data() + 12000, b.data() + 12000, 12000, t);
        jump = 0;
        for (int i = 11000; i < 13000; ++i) jump = std::max(jump, static_cast<double>(std::abs(a[static_cast<std::size_t>(i)] - a[static_cast<std::size_t>(i - 1)])));
        check(g.activeSteep() && jump < 0.02, "changing the slope does not click (largest step " + std::to_string(jump) + ")");
    }
    // Settled settings: the block size makes no difference.
    {
        MultimodeFilter::Settings s; s.mode = Mode::bandPass; s.frequency = 700.0; s.resonance = 3.0; s.mix = 0.8; s.outputDb = -2.0; s.steep = true;
        const auto input = noise(9000, 0.5, 9);
        std::vector<float> reference;
        for (int block : {9000, 512, 37, 1}) {
            MultimodeFilter f; f.prepare(rate);
            auto l = input, r = input;
            for (int pos = 0; pos < 9000; pos += block) { const int n = std::min(block, 9000 - pos); f.process(l.data() + pos, r.data() + pos, n, s); }
            if (reference.empty()) { reference = l; continue; }
            double worst = 0;
            for (std::size_t i = 0; i < l.size(); ++i) worst = std::max(worst, static_cast<double>(std::abs(l[i] - reference[i])));
            check(worst < 1e-6, "block size " + std::to_string(block) + " sounds the same (" + std::to_string(worst) + ")");
        }
    }
    // Moving the cutoff glides and stays finite, even sweeping hard at high resonance.
    {
        MultimodeFilter f; f.prepare(rate);
        MultimodeFilter::Settings s; s.resonance = 10.0; s.steep = true;
        auto l = noise(48000, 0.5, 4), r = l;
        bool finiteAll = true; double biggest = 0;
        for (int pos = 0, step = 0; pos < 48000; pos += 256, ++step) {
            s.frequency = step % 2 ? 20.0 : 18000.0;
            f.process(l.data() + pos, r.data() + pos, std::min(256, 48000 - pos), s);
        }
        for (float v : l) { finiteAll = finiteAll && finite(v); biggest = std::max(biggest, static_cast<double>(std::abs(v))); }
        check(finiteAll && biggest < 100.0, "hard cutoff sweeps at high resonance stay finite and bounded (" + std::to_string(biggest) + ")");
    }
    // Tail: more resonance and lower cutoff ring longer, and the reported tail covers the ringing.
    check(filterTailSeconds(200.0, 10.0, false) > filterTailSeconds(200.0, 0.7, false), "resonance lengthens the tail");
    check(filterTailSeconds(100.0, 5.0, false) > filterTailSeconds(5000.0, 5.0, false), "a lower cutoff rings longer");
    check(filterTailSeconds(20.0, 10.0, true) <= 5.0 && filterTailSeconds(20000.0, 0.5, false) >= 0.05, "tail stays within 50 ms and 5 s");
    {
        MultimodeFilter f; f.prepare(rate);
        MultimodeFilter::Settings s; s.frequency = 200.0; s.resonance = 10.0;
        const int tail = static_cast<int>(filterTailSeconds(200.0, 10.0, false) * rate);
        std::vector<float> l(static_cast<std::size_t>(tail + 4800), 0.0f), r = l;
        l[0] = r[0] = 1.0f;
        f.process(l.data(), r.data(), static_cast<int>(l.size()), s);
        const double ring = peakOf(l, 0, 4800), after = peakOf(l, tail, tail + 4800);
        check(after < ring * 1.0e-3, "the ringing has fallen 60 dB by the end of the reported tail");
    }
}

// Amplitude of the component at `frequency` in x[from, from + n), from a Hann-windowed DFT bin.
static double toneAmplitude(const std::vector<float>& x, int from, int n, double frequency, double sampleRate = rate) {
    double re = 0, im = 0, windowSum = 0;
    for (int i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * pi * i / (n - 1)), phase = 2.0 * pi * frequency * i / sampleRate;
        re += w * x[static_cast<std::size_t>(from + i)] * std::cos(phase);
        im -= w * x[static_cast<std::size_t>(from + i)] * std::sin(phase);
        windowSum += w;
    }
    return 2.0 * std::sqrt(re * re + im * im) / windowSum;
}

static void saturatorTests() {
    using Curve = SaturationCurve;
    // Oversampling filter: flat in the audio band, at least 80 dB down where aliases would come from.
    {
        Oversampler4x o;
        double ripple = 0, stop = -300;
        for (double f = 0.001; f <= 0.38; f += 0.001) ripple = std::max(ripple, std::abs(o.responseDb(f)));
        for (double f = 0.52; f <= 2.0; f += 0.001) stop = std::max(stop, o.responseDb(f));
        check(ripple < 0.01, "oversampling is flat to 0.38 of the rate (worst " + std::to_string(ripple) + " dB)");
        check(stop < -80.0, "oversampling rejects aliases by 80 dB (worst " + std::to_string(stop) + " dB)");
        near(o.responseDb(0.0), 0.0, 1e-9, "unity at DC");
    }
    // Curves: unit small-signal gain, silence stays silent, and their characteristic shapes.
    for (Curve c : {Curve::soft, Curve::warm, Curve::hard}) {
        near(saturate(c, 0.0), 0.0, 1e-15, "a curve keeps silence silent");
        near((saturate(c, 1e-6) - saturate(c, -1e-6)) / 2e-6, 1.0, 1e-6, "a curve has unit gain for small signals");
    }
    near(0.2913126124515909, std::tanh(0.3), 1e-15, "warm curve offset constant");
    near(0.9151369618266292, 1.0 - std::tanh(0.3) * std::tanh(0.3), 1e-15, "warm curve slope constant");
    check(std::abs(saturate(Curve::warm, 0.8)) != std::abs(saturate(Curve::warm, -0.8)), "warm is asymmetric");
    near(saturate(Curve::soft, 0.8), -saturate(Curve::soft, -0.8), 1e-15, "soft is symmetric");
    check(saturate(Curve::hard, 3.0) == 1.0 && saturate(Curve::hard, -3.0) == -1.0, "hard clips at +/-1");

    auto run = [](Saturator::Settings s, std::vector<float> l, int block = 512) {
        Saturator sat; sat.prepare(rate);
        auto r = l;
        for (int pos = 0; pos < static_cast<int>(l.size()); pos += block) {
            const int n = std::min(block, static_cast<int>(l.size()) - pos);
            sat.process(l.data() + pos, r.data() + pos, n, s);
        }
        return l;
    };
    // Latency: at low level the saturator is clean and exactly `latency` samples late.
    {
        Saturator::Settings s; s.driveDb = 0.0;
        const double a = 0.001;
        const auto input = sine(1000.0, a, 9600);
        const auto out = run(s, input);
        auto errorAt = [&](int delay) {
            double worst = 0;
            for (int i = 4800; i < 9600; ++i) worst = std::max(worst, std::abs(static_cast<double>(out[static_cast<std::size_t>(i)] - input[static_cast<std::size_t>(i - delay)])));
            return worst;
        };
        check(errorAt(Saturator::latency) < 0.01 * a, "a quiet signal comes out clean, exactly " + std::to_string(Saturator::latency) + " samples late");
        check(errorAt(Saturator::latency - 1) > 0.05 * a && errorAt(Saturator::latency + 1) > 0.05 * a, "...not a sample more or less");
    }
    // Mix 0 is the dry signal delayed by the latency, bit-exact; mix 50 % lines the two up (no comb filtering).
    {
        Saturator::Settings s; s.mix = 0.0; s.driveDb = 24.0;
        const auto input = noise(4800, 0.7, 2);
        const auto out = run(s, input);
        bool exact = true;
        for (int i = 0; i < 4800; ++i) exact = exact && out[static_cast<std::size_t>(i)] == (i < Saturator::latency ? 0.0f : input[static_cast<std::size_t>(i - Saturator::latency)]);
        check(exact, "mix 0 is the dry signal delayed by the latency, bit-exact");
        Saturator::Settings half; half.mix = 0.5; half.driveDb = 0.0;
        const auto quiet = sine(3000.0, 0.001, 9600);
        const auto blended = run(half, quiet);
        near(peakOf(blended, 4800, 9600), 0.001, 0.00002, "dry and wet line up at 50 % mix (no comb filtering)");
    }
    // Aliasing: a driven 7 kHz tone. Its 5th and 7th harmonics (35 and 49 kHz) would fold to
    // 13 kHz and 1 kHz at 48 kHz; oversampled they are removed. A naive curve shows them.
    {
        Saturator::Settings s; s.driveDb = 12.0;
        const auto input = sine(7000.0, 0.5, 24000);
        const auto out = run(s, input);
        const double fundamental = toneAmplitude(out, 9600, 14400, 7000.0);
        const double alias13 = gainToDb(toneAmplitude(out, 9600, 14400, 13000.0) / fundamental);
        const double alias1 = gainToDb(toneAmplitude(out, 9600, 14400, 1000.0) / fundamental);
        std::vector<float> naive(input.size());
        for (std::size_t i = 0; i < input.size(); ++i) naive[i] = static_cast<float>(std::tanh(input[i] * dbToGain(12.0)));
        const double naiveFundamental = toneAmplitude(naive, 9600, 14400, 7000.0);
        const double naive13 = gainToDb(toneAmplitude(naive, 9600, 14400, 13000.0) / naiveFundamental);
        check(naive13 > -50.0, "without oversampling the 13 kHz alias is audible (" + std::to_string(naive13) + " dB)");
        check(alias13 < -80.0 && alias1 < -80.0, "oversampled, the aliases are gone (13 kHz " + std::to_string(alias13) + " dB, 1 kHz " + std::to_string(alias1) + " dB)");
    }
    // Harmonics: drive adds odd harmonics; only the warm curve adds even ones.
    {
        auto harmonics = [&](Curve c, double driveDb) {
            Saturator::Settings s; s.curve = c; s.driveDb = driveDb;
            const auto out = run(s, sine(1000.0, 0.5, 24000));
            const double f = toneAmplitude(out, 9600, 14400, 1000.0);
            return std::pair<double, double>{gainToDb(toneAmplitude(out, 9600, 14400, 2000.0) / f), gainToDb(toneAmplitude(out, 9600, 14400, 3000.0) / f)};
        };
        const auto light = harmonics(Curve::soft, 0.0), heavy = harmonics(Curve::soft, 18.0), warm = harmonics(Curve::warm, 12.0);
        check(heavy.second > light.second + 20.0, "more drive, more 3rd harmonic");
        check(light.first < -90.0 && heavy.first < -90.0, "soft adds no even harmonics");
        check(warm.first > -40.0, "warm adds a 2nd harmonic (" + std::to_string(warm.first) + " dB)");
    }
    // Hard clipping a tone gives a square wave at the clip level; removing its harmonics above
    // the audio band leaves the usual band-limited overshoot (about 9 %), not more.
    {
        Saturator::Settings s; s.curve = Curve::hard; s.driveDb = 36.0;
        const auto out = run(s, sine(100.0, 0.9, 9600));
        const double top = peakOf(out, 4800, 9600);
        check(top > 0.95 && top < 1.2, "hard clipping a tone stays near the clip level (" + std::to_string(top) + ")");
    }
    // The warm curve's DC is removed.
    {
        Saturator::Settings s; s.curve = Curve::warm; s.driveDb = 18.0;
        const auto out = run(s, sine(200.0, 0.8, 96000));
        double mean = 0; for (int i = 48000; i < 96000; ++i) mean += out[static_cast<std::size_t>(i)];
        mean /= 48000.0;
        check(std::abs(mean) < 0.002, "no DC offset from the asymmetric curve (" + std::to_string(mean) + ")");
    }
    // Tone darkens the result.
    {
        Saturator::Settings open; open.driveDb = 12.0;
        Saturator::Settings dark = open; dark.toneHz = 1000.0;
        const auto input = sine(5000.0, 0.5, 24000);
        const double bright = toneAmplitude(run(open, input), 9600, 14400, 5000.0), dull = toneAmplitude(run(dark, input), 9600, 14400, 5000.0);
        check(gainToDb(dull / bright) < -12.0, "a 1 kHz tone setting darkens a 5 kHz signal");
    }
    // Changing character crossfades: no click.
    {
        Saturator sat; sat.prepare(rate);
        Saturator::Settings s; s.driveDb = 6.0;
        auto l = sine(100.0, 0.5, 24000), r = l;
        // Switch at a peak of the tone (sample 12120 of a 480-sample period), where the curves differ most.
        sat.process(l.data(), r.data(), 12120 - Saturator::latency, s);
        s.curve = Curve::hard;
        sat.process(l.data() + 12120 - Saturator::latency, r.data() + 12120 - Saturator::latency, 11880 + Saturator::latency, s);
        double jump = 0;
        for (int i = 11000; i < 13500; ++i) jump = std::max(jump, static_cast<double>(std::abs(l[static_cast<std::size_t>(i)] - l[static_cast<std::size_t>(i - 1)])));
        check(sat.activeCurve() == Curve::hard && jump < 0.03, "switching soft to hard does not click (largest step " + std::to_string(jump) + ")");
        double sideJump = 0;
        for (int i = 11000; i < 13500; ++i) sideJump = std::max(sideJump, static_cast<double>(std::abs(r[static_cast<std::size_t>(i)] - r[static_cast<std::size_t>(i - 1)])));
        check(sideJump < 0.03, "...on both channels");
    }
    // Settled settings: the block size makes no difference.
    {
        Saturator::Settings s; s.curve = Curve::warm; s.driveDb = 15.0; s.toneHz = 6000.0; s.mix = 0.7; s.outputDb = -3.0;
        const auto input = noise(9000, 0.5, 9);
        const auto reference = run(s, input, 9000);
        for (int block : {512, 37, 1}) {
            const auto out = run(s, input, block);
            double worst = 0;
            for (std::size_t i = 0; i < out.size(); ++i) worst = std::max(worst, static_cast<double>(std::abs(out[i] - reference[i])));
            check(worst < 1e-6, "saturator block size " + std::to_string(block) + " sounds the same (" + std::to_string(worst) + ")");
        }
    }
}

static void chorusTests() {
    const auto input = sine(440, .5, 48000);
    const auto run = [&](StereoChorus::Settings settings, int block) {
        StereoChorus chorus; chorus.prepare(rate); auto l = input, r = input;
        for (int at = 0; at < 48000; at += block) chorus.process(l.data() + at, r.data() + at, std::min(block, 48000 - at), settings);
        return std::pair{l, r};
    };
    const auto dry = run({.8, .5, 0}, 37); check(dry.first == input && dry.second == input, "chorus mix zero is exact dry pass-through");
    const auto reference = run({.8, .8, .5}, 48000);
    double stereo = 0, changed = 0;
    for (int i = 2000; i < 48000; ++i) { stereo += std::abs(reference.first[i] - reference.second[i]); changed += std::abs(reference.first[i] - input[i]); }
    check(stereo > 100 && changed > 100, "chorus modulates delay and widens mono input");
    for (int block : {1, 37, 512}) { const auto split = run({.8, .8, .5}, block); check(split == reference, "chorus timing independent of block size"); }
    StereoChorus chorus; chorus.prepare(rate); std::vector<float> l(48000), r(48000); l[0] = 1;
    chorus.process(l.data(), r.data(), 48000, {.8, 0, 1});
    near(l[960], 1, 1e-6, "zero-depth chorus wet delay is 20 milliseconds");
    bool silent = true; for (int i = 0; i < 48000; ++i) silent = silent && r[i] == 0 && (i < 1600 || l[i] == 0);
    check(silent, "chorus has no crossfeed and bounded tail");
    chorus.reset(); l.assign(48000, 0); r = l; chorus.process(l.data(), r.data(), 48000, {.8, .5, .5});
    check(l == r && l == std::vector<float>(48000), "chorus reset clears delay history");
    for (double sr : {8000., 44100., 96000., 192000.}) {
        chorus.prepare(sr); l = input; r = input; chorus.process(l.data(), r.data(), 48000, {5, 1, 1});
        bool valid = true; for (float sample : l) valid = valid && finite(sample) && std::abs(sample) < 1;
        check(valid, "chorus stays bounded at supported sample rates");
    }
}

static void phaserTests() {
    const auto input = sine(440, .3, 48000);
    const auto run = [&](int block, bool dry) {
        StereoPhaser effect; effect.prepare(rate); auto l = input, r = input;
        for (int at = 0; at < 48000;) {
            const int count = std::min({block, 48000 - at, at < 24000 ? 24000 - at : 48000 - at});
            const StereoPhaser::Settings s = at < 24000 ? StereoPhaser::Settings{.5, .7, .3, dry ? 0. : .5} : StereoPhaser::Settings{3, 1, .8, dry ? 0. : .7};
            effect.process(l.data() + at, r.data() + at, count, s); at += count;
        }
        return std::pair{l, r};
    };
    const auto dry = run(37, true); check(dry.first == input && dry.second == input, "phaser zero mix is exact dry pass-through");
    const auto reference = run(48000, false); double stereo = 0, changed = 0;
    for (int i = 2000; i < 48000; ++i) { stereo += std::abs(reference.first[i] - reference.second[i]); changed += std::abs(reference.first[i] - input[i]); }
    check(stereo > 100 && changed > 100, "phaser sweeps phase and widens mono input");
    for (int block : {1, 37, 512}) check(run(block, false) == reference, "phaser modulation and parameter smoothing independent of host block size");
    StereoPhaser effect; effect.prepare(rate); std::vector<float> l(48000), r(48000); l[0] = 1;
    effect.process(l.data(), r.data(), 48000, {.5, 0, 0, 1}); double energy = 0;
    for (int i = 0; i < 48000; ++i) { energy += l[i] * l[i]; check(r[i] == 0, "phaser has no channel crossfeed"); }
    near(energy, 1, 1e-5, "static zero-feedback wet phaser is all-pass");
    check(std::abs(l[0] - 1) > .1, "all-pass changes phase rather than returning dry signal");
    effect.reset(); l = input; r = input; effect.process(l.data(), r.data(), 48000, {.5, 0, 0, 1}); const auto first = l;
    effect.reset(); l = input; r = input; effect.process(l.data(), r.data(), 48000, {.5, 0, 0, 1}); check(l == first, "phaser reset clears filters, feedback and LFO state");
    for (double sr : {8000., 44100., 96000., 192000.}) {
        effect.prepare(sr); const int samples = static_cast<int>(sr * 2.1); l.assign(samples, 0); r.assign(samples, 0); l[0] = r[0] = .1f;
        effect.process(l.data(), r.data(), samples, {5, 1, .85, 1}); bool valid = true; double tail = 0;
        for (int i = 0; i < samples; ++i) { valid = valid && finite(l[i]) && finite(r[i]) && std::abs(l[i]) < 10 && std::abs(r[i]) < 10; if (i >= static_cast<int>(sr * StereoPhaser::tailSeconds)) tail = std::max({tail, static_cast<double>(std::abs(l[i])), static_cast<double>(std::abs(r[i]))}); }
        check(valid && tail < 1e-5, "maximum phaser feedback stays bounded and decays within declared tail at supported sample rates");
    }
}

static void transientTests() {
    for (double sr : {8000., 44100., 48000., 96000., 192000.}) {
        const int count = static_cast<int>(sr * .4), drop = static_cast<int>(sr * .05);
        std::vector<float> input(count, .02f);
        std::fill(input.begin(), input.begin() + drop, .4f);
        const auto render = [&](TransientShaper::Settings settings, int block) {
            TransientShaper effect; effect.prepare(sr); auto l = input, r = input;
            for (auto& v : r) v *= .25f;
            for (int at = 0; at < count; at += block) effect.process(l.data() + at, r.data() + at, std::min(block, count - at), settings);
            return std::pair{l, r};
        };
        check(render({}, 37).first == input, "neutral transient shaper is exact identity");
        check(render({12, 12, 0, 12}, 37).first == input, "zero mix is exact dry including trim");
        const auto boost = render({12, 0, 1, 0}, 512), cut = render({-12, 0, 1, 0}, 512);
        check(boost.first[0] > input[0] * 3 && cut.first[0] < input[0] * .4f, "attack boosts or softens the onset at every sample rate");
        const int decay = drop + static_cast<int>(sr * .04);
        const auto more = render({0, 12, 1, 0}, 512), less = render({0, -12, 1, 0}, 512);
        check(more.first[decay] > input[decay] * 2 && less.first[decay] < input[decay] * .5f, "sustain boosts or reduces the decay separately from attack");
        const auto reference = render({9, -7, .8, -2}, 512);
        for (int block : {1, 37, 1024}) check(render({9, -7, .8, -2}, block) == reference, "transient response independent of host block size");
        bool linked = true;
        for (int i = 0; i < count; ++i) linked = linked && reference.second[i] == reference.first[i] * .25f;
        check(linked, "linked gain preserves stereo ratios");
        TransientShaper effect; effect.prepare(sr); auto l = input, r = input;
        effect.process(l.data(), r.data(), count, {12, 12, 1, 12}); const auto first = l;
        effect.reset(); l = input; r = input; effect.process(l.data(), r.data(), count, {12, 12, 1, 12});
        check(l == first, "reset clears detector and smoothing history");
        l.assign(count, 0); r = l; effect.process(l.data(), r.data(), count, {12, 12, 1, 12});
        check(l == std::vector<float>(count, 0) && r == l, "silent input produces no tail or noise");
    }
    TransientShaper effect; effect.prepare(rate);
    // A constant signal isolates smoothing from detector movement.
    effect.reset(); std::vector<float> l(48000, .1f), r = l;
    effect.process(l.data(), r.data(), 24000, {});
    effect.process(l.data() + 24000, r.data() + 24000, 24000, {0, 0, 1, 12});
    check(l[24000] > .1f && l[24000] < .102f && l.back() > .39f, "output trim ramps rather than stepping on automation");
    l = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), .1f}; r = l;
    effect.reset(); effect.process(l.data(), r.data(), 3, {std::numeric_limits<double>::infinity(), 100, 2, -100});
    check(finite(l[0]) && finite(l[1]) && finite(l[2]), "invalid input and settings cannot poison transient detector");
}

static void crusherTests() {
    const auto input = noise(4096, .8, 42);
    const auto render = [&](int block, double mix) {
        BitCrusher e; e.prepare(rate); auto l = input, r = input;
        for (auto& v : r) v = -v;
        for (int at = 0; at < 4096; at += block) e.process(l.data() + at, r.data() + at, std::min(block, 4096 - at), {4, 7, mix});
        return std::pair{l, r};
    };
    check(render(37, 0).first == input, "crusher zero mix is exact dry");
    const auto crushed = render(512, 1);
    for (int block : {1, 37, 1024}) check(render(block, 1) == crushed, "crusher clock independent of block boundaries");
    bool quantised = true, held = true, stereo = true;
    for (int i = 0; i < 4096; ++i) {
        quantised = quantised && std::abs(crushed.first[i] * 8 - std::round(crushed.first[i] * 8)) < 1e-6;
        held = held && (i % 7 == 0 || crushed.first[i] == crushed.first[i - 1]);
        stereo = stereo && crushed.first[i] == -crushed.second[i];
    }
    check(quantised && held && stereo, "crusher applies signed four-bit grid and shared stereo hold clock");
    BitCrusher e; e.prepare(rate); float l[]{.3f, .4f}, r[]{-.3f, -.4f};
    e.process(l, r, 2, {4, 32, 1}); e.reset(); l[0] = .6f; r[0] = -.6f;
    e.process(l, r, 1, {4, 32, 1}); near(l[0], .625, 1e-6, "reset forgets held audio");
    float silence[64]{}, other[64]{}; e.process(silence, other, 64, {4, 32, 1});
    check(silence[63] == 0 && other[63] == 0, "held sample decays to silence within maximum hold");
}

static void imagerTests() {
    const auto inputL = noise(4096, .7, 31), inputR = noise(4096, .7, 32);
    const auto render = [&](StereoImager::Settings settings, int block, bool mono = false) {
        StereoImager e; e.prepare(rate); auto l = inputL, r = mono ? inputL : inputR;
        for (int at = 0; at < 4096; at += block) e.process(l.data() + at, r.data() + at, std::min(block, 4096 - at), settings);
        return std::pair{l, r};
    };
    check(render({}, 37) == std::pair{inputL, inputR}, "imager defaults are exact identity");
    check(render({2, 0, 12}, 37) == std::pair{inputL, inputR}, "imager zero mix bypasses width and trim exactly");
    const auto collapsed = render({0, 1, 0}, 512), wide = render({2, 1, 0}, 512);
    bool mono = true, mid = true, side = true;
    for (int i = 0; i < 4096; ++i) {
        const double expectedMid = (static_cast<double>(inputL[i]) + inputR[i]) * .5;
        mono = mono && collapsed.first[i] == collapsed.second[i] && std::abs(collapsed.first[i] - expectedMid) < 1e-7;
        mid = mid && std::abs((wide.first[i] + wide.second[i]) * .5 - expectedMid) < 1e-7;
        side = side && std::abs((wide.first[i] - wide.second[i]) - 2 * (inputL[i] - inputR[i])) < 5e-7;
    }
    check(mono && mid && side, "imager collapses to mono, preserves mid and doubles side at maximum width");
    const auto unchangedMono = render({2, 1, 0}, 37, true);
    check(unchangedMono.first == inputL && unchangedMono.second == inputL, "width does not create side information from mono");
    const auto reference = render({1.7, .6, -3}, 512);
    for (int block : {1, 37, 1024}) check(render({1.7, .6, -3}, block) == reference, "imager independent of host block size");
    for (double sr : {8000., 44100., 48000., 96000., 192000.}) {
        StereoImager e; e.prepare(sr); std::vector<float> l(40000, .5f), r(40000, -.5f);
        e.process(l.data(), r.data(), 20000, {}); e.process(l.data() + 20000, r.data() + 20000, 20000, {0, 1, 0});
        check(l[20000] > .48f && l[20000] < .5f && std::abs(l.back()) < 1e-5, "width automation ramps smoothly at supported rates");
        e.reset(); l.assign(40000, .5f); r.assign(40000, -.5f); e.process(l.data(), r.data(), 40000, {0, 1, 0});
        check(l.front() == 0 && r.back() == 0, "imager reset uses fresh settings without old control history");
    }
}

static void flangerTests() {
    const auto input = noise(24000, .3, 48);
    const auto render = [&](int block, bool dry) {
        StereoFlanger e; e.prepare(rate); auto l = input, r = input;
        for (int at = 0; at < 24000;) {
            const int n = std::min({block, 24000 - at, at < 12000 ? 12000 - at : 24000 - at});
            const auto settings = at < 12000 ? StereoFlanger::Settings{.25, .7, .35, dry ? 0. : .5} : StereoFlanger::Settings{5, 1, -.85, dry ? 0. : .75};
            e.process(l.data() + at, r.data() + at, n, settings); at += n;
        }
        return std::pair{l, r};
    };
    check(render(37, true) == std::pair{input, input}, "flanger zero mix is exact dry during parameter changes");
    const auto reference = render(512, false);
    for (int block : {1, 37, 1024}) check(render(block, false) == reference, "flanger modulation and smoothing independent of host block boundaries");
    double stereo = 0, changed = 0;
    for (int i = 0; i < 24000; ++i) { stereo += std::abs(reference.first[i] - reference.second[i]); changed += std::abs(reference.first[i] - input[i]); }
    check(stereo > 1 && changed > 1, "flanger modulates stereo delay rather than returning dry audio");
    StereoFlanger e; e.prepare(8000);
    for (double feedback : {0., .5, -.5}) {
        e.reset(); std::vector<float> l(100), r(100); l[0] = 1;
        e.process(l.data(), r.data(), 100, {1, 0, feedback, 1});
        near(l[26], 1, 1e-6, "zero-depth flanger delays by 3.25 ms");
        near(l[52], feedback, 1e-6, "flanger feedback repeats with requested sign and gain");
        near(l[78], feedback * feedback, 1e-6, "feedback loop continues at the correct interval");
        check(std::all_of(r.begin(), r.end(), [](float v) { return v == 0; }), "flanger channels have no crossfeed");
    }
    e.prepare(rate); auto l = input, r = input; e.process(l.data(), r.data(), 24000, {}); const auto first = l;
    e.reset(); l = input; r = input; e.process(l.data(), r.data(), 24000, {}); check(l == first, "flanger reset clears delay, modulation and control history");
    for (double sr : {8000., 44100., 48000., 96000., 192000.}) for (double feedback : {-.85, .85}) {
        e.prepare(sr); const int count = static_cast<int>(sr * .6); l.assign(count, 0); r.assign(count, 0); l[0] = 1;
        e.process(l.data(), r.data(), count, {5, 1, feedback, 1});
        bool valid = true; double tail = 0;
        for (int i = 0; i < count; ++i) {
            valid = valid && finite(l[i]) && std::abs(l[i]) <= 1.000001f && r[i] == 0;
            if (i >= static_cast<int>(sr * StereoFlanger::tailSeconds)) tail = std::max(tail, static_cast<double>(std::abs(l[i])));
        }
        check(valid && tail < 1e-5, "maximum signed feedback stays bounded and decays within declared tail across sample rates");
    }
    e.prepare(rate); l = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), .2f}; r = l;
    e.process(l.data(), r.data(), 3, {std::numeric_limits<double>::quiet_NaN(), 100, -100, 1});
    check(std::all_of(l.begin(), l.end(), [](float v) { return finite(v); }), "flanger sanitises invalid inputs and settings");
}

static void deesserTests() {
    const auto high = sine(8000, .6, 24000), low = sine(100, .2, 24000);
    const auto energy = [](const std::vector<float>& x) { double sum = 0; for (int i = 12000; i < 24000; ++i) sum += x[i] * x[i]; return sum; };
    const auto render = [&](const std::vector<float>& inL, const std::vector<float>& inR, DeEsser::Settings settings) {
        DeEsser e; e.prepare(rate); auto l = inL, r = inR; e.process(l.data(), r.data(), static_cast<int>(l.size()), settings); return std::pair{l, r};
    };
    const auto shaped = render(high, low, {4000, -30, 12, 1});
    check(energy(shaped.first) < energy(high) * .45 && energy(shaped.second) > energy(low) * .98, "de-esser reduces high-frequency content without ducking low-frequency content in other channel");
    check(render(high, low, {4000, -60, 18, 0}) == std::pair{high, low}, "de-esser zero mix is exact dry");
    check(render(high, low, {4000, -60, 0, 1}) == std::pair{high, low}, "zero maximum reduction is exact identity");
    const auto quiet = sine(8000, .001, 24000);
    check(render(quiet, quiet, {4000, -18, 12, 1}) == std::pair{quiet, quiet}, "below-threshold audio remains exact dry");
    auto loud = sine(8000, .8, 24000), quarter = loud; for (auto& v : quarter) v *= .25f;
    const auto linked = render(loud, quarter, {4000, -12, 12, 1}); bool stereo = true;
    for (int i = 0; i < 24000; ++i) stereo = stereo && std::abs(linked.second[i] - linked.first[i] * .25f) < 1e-7;
    check(stereo && energy(linked.second) < energy(quarter) * .8, "one detector gain preserves stereo ratio even when quieter channel is below threshold");
    const auto mid = sine(3000, .6, 24000);
    check(energy(render(mid, mid, {2000, -30, 12, 1}).first) < energy(render(mid, mid, {12000, -30, 12, 1}).first) * .8, "frequency control selects the affected high band");
    const auto input = noise(24000, .5, 74);
    const auto automated = [&](int block) {
        DeEsser e; e.prepare(rate); auto l = input, r = input;
        for (int at = 0; at < 24000;) {
            const int n = std::min({block, 24000 - at, at < 12000 ? 12000 - at : 24000 - at});
            e.process(l.data() + at, r.data() + at, n, at < 12000 ? DeEsser::Settings{4000, -30, 12, 1} : DeEsser::Settings{9000, -18, 4, .6}); at += n;
        }
        return std::pair{l, r};
    };
    const auto reference = automated(512); for (int block : {1, 37, 1024}) check(automated(block) == reference, "de-esser detector, filter and smoothing independent of host block boundaries");
    DeEsser e; e.prepare(rate); auto l = high, r = high; e.process(l.data(), r.data(), 24000, {4000, -30, 12, 1}); const auto first = l;
    check(e.reductionDb() > 11.9 && e.reductionDb() <= 12.000001, "maximum reduction bounds detector gain");
    l.assign(24000, 0); r = l; e.process(l.data(), r.data(), 24000, {4000, -30, 12, 1});
    check(peakOf(l, static_cast<int>(rate * DeEsser::tailSeconds), 24000) < 1e-5 && e.reductionDb() < 1e-5, "filter tail and detector recover after sibilant burst");
    e.reset(); l = high; r = high; e.process(l.data(), r.data(), 24000, {4000, -30, 12, 1}); check(l == first, "de-esser reset clears filter, detector and gain history");
    for (double sr : {8000., 44100., 48000., 96000., 192000.}) for (double cutoff : {2000., 12000.}) {
        e.prepare(sr); const int count = static_cast<int>(sr * .03); l.assign(count, 0); r = l; l[0] = 1;
        e.process(l.data(), r.data(), count, {cutoff, -60, 18, 1}); bool valid = true;
        for (int i = 0; i < count; ++i) valid = valid && finite(l[i]) && std::abs(l[i]) < 2 && r[i] == 0;
        check(valid && peakOf(l, static_cast<int>(sr * DeEsser::tailSeconds), count) < 1e-5, "de-esser split stays stable, has no crossfeed and respects tail with Nyquist-clamped frequency at supported sample rates");
    }
    e.prepare(rate); l = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), .2f}; r = l;
    e.process(l.data(), r.data(), 3, {std::numeric_limits<double>::quiet_NaN(), -100, 100, 1});
    check(std::all_of(l.begin(), l.end(), [](float v) { return finite(v); }), "de-esser sanitises invalid inputs and settings");
}

static void utilityTests() {
    const auto inputL = noise(48000, .4, 3), inputR = noise(48000, .4, 7);
    const auto render = [&](Utility::Settings settings, int block) {
        Utility e; e.prepare(rate); auto l = inputL, r = inputR;
        for (int at = 0; at < 48000; at += block) e.process(l.data() + at, r.data() + at, std::min(block, 48000 - at), settings);
        return std::pair{l, r};
    };
    check(render({}, 37) == std::pair{inputL, inputR}, "utility defaults are exact identity");
    {
        auto out = render({.gainDb = -6}, 64);
        near(peakOf(out.first, 0, 48000), peakOf(inputL, 0, 48000) * dbToGain(-6), 1e-3, "utility gain scales both channels");
    }
    {
        auto out = render({.mono = true}, 64);
        bool same = true; for (int i = 0; i < 48000; ++i) same = same && out.first[static_cast<std::size_t>(i)] == out.second[static_cast<std::size_t>(i)];
        check(same, "utility mono folds left and right together");
    }
    {
        auto out = render({.invertLeft = true, .invertRight = true}, 64);
        bool flipped = true;
        for (int i = 0; i < 48000; ++i)
            flipped = flipped && out.first[static_cast<std::size_t>(i)] == -inputL[static_cast<std::size_t>(i)]
                && out.second[static_cast<std::size_t>(i)] == -inputR[static_cast<std::size_t>(i)];
        check(flipped, "utility polarity invert flips both channels");
    }
    {
        auto out = render({.width = 0}, 64);
        bool mono = true; for (int i = 0; i < 48000; ++i) mono = mono && out.first[static_cast<std::size_t>(i)] == out.second[static_cast<std::size_t>(i)];
        check(mono, "utility zero width collapses to mid");
    }
    for (int block : {1, 37, 1024}) check(render({.gainDb = 3, .balance = .25, .width = 1.4}, block) == render({.gainDb = 3, .balance = .25, .width = 1.4}, 512),
                                          "utility independent of host block size");
}

static void autoPanTests() {
    std::vector<float> input(48000, .5f);
    const auto render = [&](AutoPan::Settings settings, int block) {
        AutoPan e; e.prepare(rate); auto l = input, r = input;
        for (int at = 0; at < 48000; at += block) e.process(l.data() + at, r.data() + at, std::min(block, 48000 - at), settings);
        return std::pair{l, r};
    };
    check(render({1, 0, 180, 1}, 37) == std::pair{input, input}, "auto pan zero depth is exact dry");
    check(render({1, .8, 180, 0}, 37) == std::pair{input, input}, "auto pan zero mix is exact dry");
    {
        auto out = render({2, 1, 180, 1}, 64);
        int leftLouder = 0, rightLouder = 0;
        for (int i = 0; i < 48000; ++i) {
            if (out.first[static_cast<std::size_t>(i)] > out.second[static_cast<std::size_t>(i)] + 1e-4f) ++leftLouder;
            if (out.second[static_cast<std::size_t>(i)] > out.first[static_cast<std::size_t>(i)] + 1e-4f) ++rightLouder;
        }
        check(leftLouder > 1000 && rightLouder > 1000, "auto pan with 180 phase swings between left and right");
    }
    for (int block : {1, 37, 512}) check(render({1.5, .7, 90, 1}, block) == render({1.5, .7, 90, 1}, 256),
                                         "auto pan independent of host block size");
}

static void overdriveTests() {
    const auto input = sine(220, .4, 48000);
    const auto render = [&](Overdrive::Settings settings, int block) {
        Overdrive e; e.prepare(rate); auto l = input, r = input;
        for (int at = 0; at < 48000; at += block) e.process(l.data() + at, r.data() + at, std::min(block, 48000 - at), settings);
        return std::pair{l, r};
    };
    check(render({0, 20000, 0, 0, 0}, 37) == std::pair{input, input}, "overdrive zero mix is exact dry");
    {
        auto clean = render({0, 20000, 0, 1, 0}, 64), driven = render({24, 20000, 0, 1, 0}, 64);
        check(peakOf(driven.first, 1000, 40000) > peakOf(clean.first, 1000, 40000), "overdrive drive raises the wet level before trim");
        bool richer = false;
        for (int i = 1000; i < 40000; ++i)
            if (std::abs(driven.first[static_cast<std::size_t>(i)]) != std::abs(clean.first[static_cast<std::size_t>(i)])) richer = true;
        check(richer, "overdrive changes the waveform");
    }
    {
        Overdrive e; e.prepare(rate); std::vector<float> l(48000, .9f), r = l;
        e.process(l.data(), r.data(), 48000, {36, 8000, .8, 1, 0});
        bool valid = true; for (float v : l) valid = valid && finite(v) && std::abs(v) <= 1.01f;
        check(valid, "overdrive stays bounded with heavy drive and dynamics");
    }
    for (int block : {1, 37, 1024}) check(render({18, 5000, .4, .8, -3}, block) == render({18, 5000, .4, .8, -3}, 256),
                                          "overdrive independent of host block size");
}

static void ringModTests() {
    const auto input = sine(440, .5, 24000);
    const auto render = [&](RingModulator::Settings settings, int block = 512) {
        RingModulator e; e.prepare(rate); auto l = input, r = input;
        for (int at = 0; at < 24000;) {
            const int n = std::min(block, 24000 - at);
            e.process(l.data() + at, r.data() + at, n, settings); at += n;
        }
        return std::pair{l, r};
    };
    check(render({200, 0, 1, 0}) == std::pair{input, input}, "ring mod zero mix is exact dry");
    const auto wet = render({200, 0, 1, 1});
    check(wet.first != input && wet.second != input, "ring mod wet path changes both channels");
    bool stereo = false;
    for (int i = 1000; i < 24000; ++i) if (std::abs(wet.first[static_cast<std::size_t>(i)] - wet.second[static_cast<std::size_t>(i)]) > 1e-6f) { stereo = true; break; }
    check(stereo, "ring mod width offsets the right carrier phase");
    const auto mono = render({200, 0, 0, 1});
    bool matched = true;
    for (int i = 0; i < 24000; ++i) matched = matched && std::abs(mono.first[static_cast<std::size_t>(i)] - mono.second[static_cast<std::size_t>(i)]) < 1e-6f;
    check(matched, "ring mod zero width keeps stereo carriers in phase");
    const auto reference = render({440, 10, .5, .8}, 512);
    for (int block : {1, 37, 1024}) check(render({440, 10, .5, .8}, block) == reference, "ring mod independent of host block size");
    RingModulator e; e.prepare(rate); auto l = input, r = input; e.process(l.data(), r.data(), 24000, {300, 0, 1, 1}); const auto first = l;
    e.reset(); l = input; r = input; e.process(l.data(), r.data(), 24000, {300, 0, 1, 1}); check(l == first, "ring mod reset clears carrier phase and control history");
    e.prepare(rate); l = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), .2f}; r = l;
    e.process(l.data(), r.data(), 3, {std::numeric_limits<double>::quiet_NaN(), 1000, -1, 2});
    check(std::all_of(l.begin(), l.end(), [](float v) { return finite(v); }), "ring mod sanitises invalid inputs and settings");
}

static void softClipTests() {
    const auto quiet = sine(440, .1, 24000), loud = sine(440, .9, 24000);
    const auto render = [&](const std::vector<float>& in, SoftClipper::Settings settings) {
        SoftClipper e; e.prepare(rate); auto l = in, r = in; e.process(l.data(), r.data(), static_cast<int>(l.size()), settings); return std::pair{l, r};
    };
    check(render(quiet, {0, 0, 0, 0}) == std::pair{quiet, quiet}, "soft clip zero mix is exact dry");
    const auto clipped = render(loud, {18, -6, 1, 0});
    check(peakOf(clipped.first, 1000, 24000) < peakOf(loud, 1000, 24000) * .95, "soft clip reduces peaks under drive and ceiling");
    check(peakOf(clipped.first, 1000, 24000) <= dbToGain(-6) + 1e-3, "soft clip respects the ceiling envelope");
    SoftClipper e; e.prepare(rate); auto l = loud, r = loud;
    for (int at = 0; at < 24000;) {
        const int n = std::min(37, 24000 - at);
        e.process(l.data() + at, r.data() + at, n, {12, -3, 1, -6}); at += n;
    }
    const auto blocked = l;
    e.reset(); l = loud; r = loud;
    for (int at = 0; at < 24000;) {
        const int n = std::min(512, 24000 - at);
        e.process(l.data() + at, r.data() + at, n, {12, -3, 1, -6}); at += n;
    }
    check(l == blocked, "soft clip reset clears control history and is block-size independent after reset");
    e.prepare(rate); l = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), .2f}; r = l;
    e.process(l.data(), r.data(), 3, {100, 10, -1, 50});
    check(std::all_of(l.begin(), l.end(), [](float v) { return finite(v); }), "soft clip sanitises invalid inputs and settings");
}

static void vinylTests() {
    const auto input = sine(220, .4, 24000);
    const auto render = [&](Vinyl::Settings settings, int block = 512) {
        Vinyl e; e.prepare(rate); auto l = input, r = input;
        for (int at = 0; at < 24000;) {
            const int n = std::min(block, 24000 - at);
            e.process(l.data() + at, r.data() + at, n, settings); at += n;
        }
        return std::pair{l, r};
    };
    check(render({1, 1, 1, 0}) == std::pair{input, input}, "vinyl zero mix is exact dry");
    const auto wet = render({.8, .5, 0, 1});
    check(wet.first != input, "vinyl wow/flutter wet path changes the signal");
    bool delayed = false;
    for (int i = 0; i < 400; ++i) if (std::abs(wet.first[static_cast<std::size_t>(i)]) < 1e-4f) { delayed = true; break; }
    check(delayed, "vinyl wet path starts from the delay line (leading silence)");
    const auto noisy = render({0, 0, 1, 1});
    check(noisy.first != input, "vinyl noise alone colours the wet path");
    const auto reference = render({.4, .3, .2, .7}, 512);
    for (int block : {1, 37, 1024}) check(render({.4, .3, .2, .7}, block) == reference, "vinyl independent of host block size");
    Vinyl e; e.prepare(rate); auto l = input, r = input; e.process(l.data(), r.data(), 24000, {.5, .4, .1, 1}); const auto first = l;
    e.reset(); l = input; r = input; e.process(l.data(), r.data(), 24000, {.5, .4, .1, 1}); check(l == first, "vinyl reset clears delay, LFOs, noise and control history");
    e.prepare(rate); l = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), .2f}; r = l;
    e.process(l.data(), r.data(), 3, {2, -1, 5, -2});
    check(std::all_of(l.begin(), l.end(), [](float v) { return finite(v); }), "vinyl sanitises invalid inputs and settings");
}

static void autoFilterTests() {
    const auto input = sine(880, .5, 24000);
    const auto render = [&](AutoFilter::Settings settings, int block = 512) {
        AutoFilter e; e.prepare(rate); auto l = input, r = input;
        for (int at = 0; at < 24000;) {
            const int n = std::min(block, 24000 - at);
            e.process(l.data() + at, r.data() + at, n, settings); at += n;
        }
        return std::pair{l, r};
    };
    AutoFilter::Settings dry{}; dry.mix = 0;
    check(render(dry) == std::pair{input, input}, "auto filter zero mix is exact dry");
    AutoFilter::Settings staticFilter{}; staticFilter.depthOctaves = 0; staticFilter.frequency = 400; staticFilter.mix = 1;
    const auto filtered = render(staticFilter);
    check(filtered.first != input && peakOf(filtered.first, 1000, 24000) < peakOf(input, 1000, 24000), "auto filter with zero depth still filters");
    AutoFilter::Settings moving = staticFilter; moving.depthOctaves = 2; moving.rateHz = 4;
    const auto modulated = render(moving);
    check(modulated.first != filtered.first, "auto filter LFO depth modulates the cutoff");
    AutoFilter::Settings triangle = moving; triangle.shape = AutoFilter::Shape::triangle;
    check(render(triangle).first != modulated.first, "auto filter triangle shape differs from sine");
    const auto reference = render(moving, 512);
    for (int block : {1, 37, 1024}) check(render(moving, block) == reference, "auto filter independent of host block size");
    AutoFilter e; e.prepare(rate); auto l = input, r = input; e.process(l.data(), r.data(), 24000, moving); const auto first = l;
    e.reset(); l = input; r = input; e.process(l.data(), r.data(), 24000, moving); check(l == first, "auto filter reset clears LFO phase, filter state and control history");
    AutoFilter::Settings steep = moving; steep.steep = true; steep.mode = FilterMode::highPass;
    check(render(steep).first != modulated.first, "auto filter mode and slope change the response");
    e.prepare(rate); l = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), .2f}; r = l;
    AutoFilter::Settings bad{}; bad.frequency = std::numeric_limits<double>::quiet_NaN(); bad.rateHz = -1; bad.depthOctaves = 99; bad.mix = 2;
    e.process(l.data(), r.data(), 3, bad);
    check(std::all_of(l.begin(), l.end(), [](float v) { return finite(v); }), "auto filter sanitises invalid inputs and settings");
}

static void cabinetAmpTests() {
    const auto input = sine(220, .45, 24000);
    const auto render = [&](CabinetAmp::Settings settings, int block = 512) {
        CabinetAmp e; e.prepare(rate); auto l = input, r = input;
        for (int at = 0; at < 24000;) {
            const int n = std::min(block, 24000 - at);
            e.process(l.data() + at, r.data() + at, n, settings); at += n;
        }
        return std::pair{l, r};
    };
    CabinetAmp::Settings dry{}; dry.mix = 0; dry.driveDb = 24;
    check(render(dry) == std::pair{input, input}, "cabinet/amp zero mix is exact dry");
    CabinetAmp::Settings crunch{}; crunch.driveDb = 24; crunch.character = CabinetAmp::Character::crunch;
    crunch.cab = CabinetAmp::Cab::closed2x12; crunch.mix = 1;
    const auto wet = render(crunch);
    check(wet.first != input && wet.second != input, "cabinet/amp wet path colours both channels");
    CabinetAmp::Settings clean = crunch; clean.character = CabinetAmp::Character::clean; clean.driveDb = 6;
    check(render(clean).first != wet.first, "cabinet/amp character changes the saturation curve");
    CabinetAmp::Settings open = crunch; open.cab = CabinetAmp::Cab::openBack;
    check(render(open).first != wet.first, "cabinet/amp cab type changes the filter bank");
    CabinetAmp::Settings dull = crunch; dull.tone = 0.05;
    CabinetAmp::Settings bright = crunch; bright.tone = 0.95;
    check(render(dull).first != render(bright).first, "cabinet/amp tone tilts presence");
    {
        CabinetAmp e; e.prepare(rate); std::vector<float> l(24000, .95f), r = l;
        e.process(l.data(), r.data(), 24000, {36, CabinetAmp::Character::hot, CabinetAmp::Cab::closed4x12, .8, 1, 0});
        bool valid = true; for (float v : l) valid = valid && finite(v) && std::abs(v) <= 1.05f;
        check(valid, "cabinet/amp stays bounded with heavy hot drive");
    }
    const auto reference = render(crunch, 512);
    for (int block : {1, 37, 1024}) check(render(crunch, block) == reference, "cabinet/amp independent of host block size");
    CabinetAmp e; e.prepare(rate); auto l = input, r = input; e.process(l.data(), r.data(), 24000, crunch); const auto first = l;
    e.reset(); l = input; r = input; e.process(l.data(), r.data(), 24000, crunch); check(l == first, "cabinet/amp reset clears filter state and control history");
    e.prepare(rate); l = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), .2f}; r = l;
    CabinetAmp::Settings bad{}; bad.driveDb = 100; bad.tone = -2; bad.mix = 5; bad.outputDb = 99;
    e.process(l.data(), r.data(), 3, bad);
    check(std::all_of(l.begin(), l.end(), [](float v) { return finite(v); }), "cabinet/amp sanitises invalid inputs and settings");
}

static void beatRepeatTests() {
    const auto input = sine(220, .45, 48000);
    const auto render = [&](BeatRepeat::Settings settings, int block = 512) {
        BeatRepeat e; e.prepare(rate); auto l = input, r = input;
        for (int at = 0; at < 48000;) {
            const int n = std::min(block, 48000 - at);
            e.process(l.data() + at, r.data() + at, n, settings); at += n;
        }
        return std::pair{l, r};
    };
    BeatRepeat::Settings dry{}; dry.mix = 0; dry.gate = 1; dry.interval = 1; dry.bpm = 120;
    check(render(dry) == std::pair{input, input}, "beat repeat zero mix is exact dry");
    BeatRepeat::Settings gatedOff = dry; gatedOff.mix = 1; gatedOff.gate = 0;
    check(render(gatedOff) == std::pair{input, input}, "beat repeat zero gate is exact dry");
    BeatRepeat::Settings wet{}; wet.mix = 1; wet.gate = 1; wet.interval = 1; wet.variation = 0; wet.bpm = 120;
    const auto stutter = render(wet);
    check(stutter.first != input && stutter.second != input, "beat repeat wet path changes both channels");
    BeatRepeat::Settings shortGrid = wet; shortGrid.interval = 0; // 1/32
    BeatRepeat::Settings longGrid = wet; longGrid.interval = 4; // 1/4
    check(render(shortGrid).first != render(longGrid).first, "beat repeat interval changes the capture grid");
    BeatRepeat::Settings varied = wet; varied.variation = 1;
    check(render(varied).first != stutter.first, "beat repeat variation changes loop pitch");
    {
        BeatRepeat e; e.prepare(rate); std::vector<float> l(48000, .95f), r = l;
        e.process(l.data(), r.data(), 48000, {7, 1, 1, 1, 60});
        bool valid = true; for (float v : l) valid = valid && finite(v) && std::abs(v) <= 1.05f;
        check(valid, "beat repeat stays bounded on long interval with full variation");
    }
    const auto reference = render(wet, 512);
    for (int block : {1, 37, 1024}) check(render(wet, block) == reference, "beat repeat independent of host block size");
    BeatRepeat e; e.prepare(rate); auto l = input, r = input; e.process(l.data(), r.data(), 48000, wet); const auto first = l;
    e.reset(); l = input; r = input; e.process(l.data(), r.data(), 48000, wet); check(l == first, "beat repeat reset clears history and control state");
    e.prepare(rate); l = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), .2f}; r = l;
    BeatRepeat::Settings bad{}; bad.interval = 99; bad.gate = 5; bad.variation = -2; bad.mix = 8; bad.bpm = -10;
    e.process(l.data(), r.data(), 3, bad);
    check(std::all_of(l.begin(), l.end(), [](float v) { return finite(v); }), "beat repeat sanitises invalid inputs and settings");
}

static void grainDelayTests() {
    const auto input = sine(220, .45, 48000);
    const auto render = [&](GrainDelay::Settings settings, int block = 512) {
        GrainDelay e; e.prepare(rate); auto l = input, r = input;
        for (int at = 0; at < 48000;) {
            const int n = std::min(block, 48000 - at);
            e.process(l.data() + at, r.data() + at, n, settings); at += n;
        }
        return std::pair{l, r};
    };
    GrainDelay::Settings dry{}; dry.mix = 0; dry.sizeMs = 40; dry.density = 1; dry.pitch = 0;
    check(render(dry) == std::pair{input, input}, "grain delay zero mix is exact dry");
    GrainDelay::Settings wet{}; wet.mix = 1; wet.sizeMs = 40; wet.density = 0.8; wet.pitch = 0;
    const auto cloud = render(wet);
    check(cloud.first != input && cloud.second != input, "grain delay wet path changes both channels");
    GrainDelay::Settings shortGrain = wet; shortGrain.sizeMs = 8;
    GrainDelay::Settings longGrain = wet; longGrain.sizeMs = 120;
    check(render(shortGrain).first != render(longGrain).first, "grain delay size changes the grain window");
    GrainDelay::Settings down = wet; down.pitch = -12; down.density = 0; // density 0 → no pitch scatter
    GrainDelay::Settings up = wet; up.pitch = 12; up.density = 0;
    check(render(down).first != render(up).first, "grain delay pitch changes grain playback rate");
    GrainDelay::Settings sparse = wet; sparse.density = 0;
    GrainDelay::Settings dense = wet; dense.density = 1;
    check(render(sparse).first != render(dense).first, "grain delay density changes spawn rate");
    {
        GrainDelay e; e.prepare(rate); std::vector<float> l(48000, .95f), r = l;
        e.process(l.data(), r.data(), 48000, {150, 12, 1, 1});
        bool valid = true; for (float v : l) valid = valid && finite(v) && std::abs(v) <= 1.25f;
        check(valid, "grain delay stays bounded on dense pitched grains");
    }
    const auto reference = render(wet, 512);
    for (int block : {1, 37, 1024}) check(render(wet, block) == reference, "grain delay independent of host block size");
    GrainDelay e; e.prepare(rate); auto l = input, r = input; e.process(l.data(), r.data(), 48000, wet); const auto first = l;
    e.reset(); l = input; r = input; e.process(l.data(), r.data(), 48000, wet); check(l == first, "grain delay reset clears history and grains");
    e.prepare(rate); l = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), .2f}; r = l;
    GrainDelay::Settings bad{}; bad.sizeMs = 999; bad.pitch = 99; bad.density = -2; bad.mix = 8;
    e.process(l.data(), r.data(), 3, bad);
    check(std::all_of(l.begin(), l.end(), [](float v) { return finite(v); }), "grain delay sanitises invalid inputs and settings");
}

#include "MultibandDspTests.h"
#include "ConvolutionDspTests.h"
#include "LiveDenoiseTests.h"

int main() {
    convolutionTests();
    multibandTests();
    deesserTests();
    flangerTests();
    imagerTests();
    crusherTests();
    transientTests();
    phaserTests();
    chorusTests();
    utilityTests();
    autoPanTests();
    overdriveTests();
    smootherTests();
    biquadTests();
    eqTests();
    compressorCurveTests();
    compressorTests();
    delayLineTests();
    delayTests();
    slidingMinimumTests();
    limiterTests();
    truePeakLimiterTests();
    filterTests();
    saturatorTests();
    ringModTests();
    softClipTests();
    vinylTests();
    autoFilterTests();
    cabinetAmpTests();
    beatRepeatTests();
    grainDelayTests();
    livedenoisetests::all();
    if (failures) { std::fprintf(stderr, "%d check(s) failed\n", failures); return 1; }
    std::puts("PASS: stock DSP (EQ, compressor, delay, limiter, filter, saturator, utility, autopan, overdrive, ring mod, soft clip, vinyl, auto filter, cabinet/amp, beat repeat, grain delay, live denoise)");
    return 0;
}

// Stock effects as hosted processors: parameters, state, rack integration, latency
// compensation, real-time safety and editor panels.
#include "PluginHost.h"
#include "AppearancePrefs.h"
#include "ConvolutionImport.h"
#include "AudioFileWrite.h"
#include "SessionProject.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <set>
#include <string>
#include <thread>

// Count heap allocations made on the calling thread so the audio path can be proven allocation-free.
static thread_local std::size_t allocations{};
void* operator new(std::size_t n) { ++allocations; if (auto* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace alien;

static int failures = 0;
static void check(bool ok, const std::string& message) {
    if (!ok) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message.c_str()); }
}
static void checkNear(double actual, double expected, double tolerance, const std::string& message) {
    if (!(std::abs(actual - expected) <= tolerance)) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s (got %.6f, expected %.6f +/- %.6f)\n", message.c_str(), actual, expected, tolerance);
    }
}

constexpr double rate = 48000.0;

struct FixedTempo final : juce::AudioPlayHead {
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm(bpm); return p; }
    double bpm{120.0};
};

static void setParam(stock::Effect& e, const char* id, double realValue) {
    auto* p = e.parameters.getParameter(id);
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(realValue)));
}
static double getParam(stock::Effect& e, const char* id) { return *e.parameters.getRawParameterValue(id); }

static std::unique_ptr<stock::Effect> make(const char* id, double sampleRate = rate) {
    auto e = stock::create(id);
    e->setRateAndBufferSizeDetails(sampleRate, 512);
    e->prepareToPlay(sampleRate, 512);
    return e;
}
// Runs `input` through an effect in blocks of `block` samples (left only mirrored to right when `mono`).
static void process(juce::AudioProcessor& e, std::vector<float>& l, std::vector<float>& r, int block = 512) {
    juce::MidiBuffer midi;
    for (std::size_t pos = 0; pos < l.size(); pos += static_cast<std::size_t>(block)) {
        const int n = static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(block), l.size() - pos));
        float* ptrs[]{l.data() + pos, r.data() + pos};
        juce::AudioBuffer<float> view(ptrs, 2, n);
        e.processBlock(view, midi);
    }
}
static std::vector<float> noise(int count, double amplitude, unsigned seed = 1) {
    std::mt19937 gen(seed); std::uniform_real_distribution<double> d(-1.0, 1.0);
    std::vector<float> x(static_cast<std::size_t>(count));
    for (auto& v : x) v = static_cast<float>(d(gen) * amplitude);
    return x;
}
static std::vector<float> sine(double f, double a, int count, double sr = rate) {
    std::vector<float> x(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) x[static_cast<std::size_t>(i)] = static_cast<float>(a * std::sin(2.0 * dsp::pi * f * i / sr));
    return x;
}
static double peak(const std::vector<float>& x, int from, int to) {
    double p = 0; for (int i = from; i < to; ++i) p = std::max(p, static_cast<double>(std::abs(x[static_cast<std::size_t>(i)]))); return p;
}
static bool allFinite(const std::vector<float>& x) { for (float v : x) if (!dsp::finite(v)) return false; return true; }

// ---------------------------------------------------------------------------
static void catalogueTests() {
    check(stock::catalog.size() == 40, "forty stock effects");
    std::set<juce::String> names, ids;
    for (const auto& info : stock::catalog) {
        auto e = stock::create(info.id);
        check(e != nullptr, std::string("create ") + info.id);
        if (!e) continue;
        check(e->getName() == info.name, std::string("name of ") + info.id);
        check(e->getTotalNumInputChannels() == 2 && e->getTotalNumOutputChannels() == 2, std::string("stereo in/out: ") + info.id);
        check(!e->acceptsMidi() && !e->producesMidi(), std::string("no MIDI: ") + info.id);
        names.insert(info.name); ids.insert(info.id);
        const auto description = stock::describe(info);
        auto xml = description.createXml();
        juce::PluginDescription back;
        check(back.loadFromXml(*xml) && stock::isStock(back) && back.fileOrIdentifier == info.id && !back.isInstrument, std::string("description round trip: ") + info.id);
        check(PluginState{xml->toString(), {}, false}.valid(), std::string("description is a valid rack entry: ") + info.id);
        check(e->hasEditor(), std::string("has an editor: ") + info.id);
    }
    check(names.size() == stock::catalog.size() && ids.size() == stock::catalog.size(), "names and ids are unique");
    check(stock::create("nonsense") == nullptr && stock::create("") == nullptr, "unknown ids create nothing");
    juce::PluginDescription vst; vst.pluginFormatName = "VST3";
    check(!stock::isStock(vst), "a VST3 is not a stock effect");
}

static void parameterTests() {
    for (const auto& info : stock::catalog) {
        auto e = stock::create(info.id);
        int count = 0;
        for (auto* p : e->getParameters()) {
            ++count;
            const float def = p->getDefaultValue();
            check(def >= 0.0f && def <= 1.0f, std::string(info.id) + ": default in range for " + p->getName(64).toStdString());
            check(p->getText(def, 64).isNotEmpty(), std::string(info.id) + ": parameter has text " + p->getName(64).toStdString());
            check(p->getParameterIndex() >= 0, "indexed");
        }
        check(count >= 3, std::string(info.id) + " exposes parameters for automation");
    }
    // Typed values.
    auto eq = stock::create("eq");
    auto* freq = eq->parameters.getParameter(stock::eq::lowFreq);
    checkNear(freq->convertFrom0to1(freq->getValueForText("250")), 250, 0.5, "typed Hz");
    auto* high = eq->parameters.getParameter(stock::eq::highFreq);
    checkNear(high->convertFrom0to1(high->getValueForText("12k")), 12000, 1, "typed kHz");
    checkNear(high->convertFrom0to1(high->getValueForText("1.5 kHz")), 1500, 1, "typed kHz with unit");
    auto comp = stock::create("compressor");
    auto* release = comp->parameters.getParameter(stock::comp::release);
    checkNear(release->convertFrom0to1(release->getValueForText("1.5 s")), 1500, 1, "typed seconds");
    checkNear(release->convertFrom0to1(release->getValueForText("250 ms")), 250, 0.5, "typed milliseconds");
    check(stock::formatMilliseconds(552.238f) == "552 ms" && stock::formatMilliseconds(99.94f) == "99.9 ms" && stock::formatMilliseconds(1250.0f) == "1.25 s", "times are shown to about three figures");
    check(stock::formatFrequency(552.238f) == "552 Hz" && stock::formatFrequency(80.0f) == "80.0 Hz" && stock::formatFrequency(12000.0f) == "12.0 kHz", "so are frequencies");
    auto* mix = comp->parameters.getParameter(stock::comp::mix);
    checkNear(mix->convertFrom0to1(mix->getValueForText("40%")), 0.4, 0.001, "typed percent");
    check(mix->getText(mix->convertTo0to1(0.4f), 32) == "40 %", "percent text");
    auto* threshold = comp->parameters.getParameter(stock::comp::threshold);
    check(threshold->getText(threshold->convertTo0to1(-18.0f), 32) == "-18.0 dB", "dB text");
    auto dly = stock::create("delay");
    auto* tone = dly->parameters.getParameter(stock::delay::tone);
    check(tone->getText(1.0f, 32) == "Open", "open tone");
    checkNear(tone->convertFrom0to1(tone->getValueForText("open")), 20000, 1, "typed Open");
    // Out-of-range typed values clamp rather than escape the range.
    check(threshold->getValueForText("-500") == 0.0f && threshold->getValueForText("50") == 1.0f, "typed values are clamped to the range");
}

// ---------------------------------------------------------------------------
static void processingTests() {
    // Defaults leave a quiet signal alone (EQ flat, compressor below threshold, 0% wet where applicable).
    {
        auto e = make("eq"); auto l = noise(4096, 0.5, 2), r = noise(4096, 0.5, 3); const auto l0 = l, r0 = r;
        process(*e, l, r, 100);
        check(l == l0 && r == r0, "default EQ is transparent");
    }
    {
        auto e = make("compressor"); auto l = noise(4096, 0.05, 2), r = noise(4096, 0.05, 3); const auto l0 = l, r0 = r;
        process(*e, l, r, 100);
        check(l == l0 && r == r0, "default compressor does nothing below the threshold");
    }
    for (const char* id : {"reverb", "delay"}) {
        auto e = make(id); setParam(*e, "mix", 0.0);
        auto l = noise(4096, 0.5, 2), r = noise(4096, 0.5, 3); const auto l0 = l, r0 = r;
        process(*e, l, r, 300);
        check(l == l0 && r == r0, std::string(id) + " at 0% mix passes the dry signal bit-exactly");
    }
    // EQ: a +12 dB bell is +12 dB.
    {
        auto e = make("eq"); setParam(*e, stock::eq::m1Freq, 1000); setParam(*e, stock::eq::m1Gain, 12);
        auto l = sine(1000, 0.1, 24000), r = l; process(*e, l, r);
        checkNear(20 * std::log10(peak(l, 12000, 24000) / 0.1), 12.0, 0.1, "EQ band gain through the processor");
    }
    // Compressor: the same static curve as the kernel, and the meter moves.
    {
        auto e = make("compressor");
        setParam(*e, stock::comp::threshold, -18); setParam(*e, stock::comp::ratio, 4); setParam(*e, stock::comp::knee, 0);
        setParam(*e, stock::comp::attack, 5); setParam(*e, stock::comp::release, 50);
        auto l = sine(1000, dsp::dbToGain(-6), 48000 * 2), r = l; process(*e, l, r);
        checkNear(dsp::gainToDb(peak(l, 48000 * 2 - 9600, 48000 * 2)), -18 + 12.0 / 4.0, 0.35, "compressor steady-state level");
        check(dynamic_cast<stock::CompressorEffect&>(*e).gainReductionDb() > 5.0f, "compressor reports gain reduction");
    }
    // Compressor: the attack knob sets the attack and the release knob the release (not the other way round).
    {
        const double target = dsp::compressorReductionDb(dsp::gainToDb(0.5), -30, 10, 0);
        auto e = make("compressor");
        setParam(*e, stock::comp::threshold, -30); setParam(*e, stock::comp::ratio, 10); setParam(*e, stock::comp::knee, 0);
        setParam(*e, stock::comp::attack, 1); setParam(*e, stock::comp::release, 1000);
        const int loud = 48000, quiet = 48000;
        std::vector<float> l(static_cast<std::size_t>(loud + quiet), 0.001f), r;
        for (int i = 0; i < loud; ++i) l[static_cast<std::size_t>(i)] = 0.5f;
        r = l; process(*e, l, r, 128);
        checkNear(-dsp::gainToDb(l[960] / 0.5) / target, 1.0, 0.08, "a 1 ms attack has almost fully clamped down after 20 ms");
        const double remaining = -dsp::gainToDb(l[static_cast<std::size_t>(loud + 4800)] / 0.001) / target;
        check(remaining > 0.7 && remaining < 0.95, "a 1000 ms release is still mostly clamped 100 ms after the signal stops (" + std::to_string(remaining) + " of the reduction left)");
        auto f = make("compressor");
        setParam(*f, stock::comp::threshold, -30); setParam(*f, stock::comp::ratio, 10); setParam(*f, stock::comp::knee, 0);
        setParam(*f, stock::comp::attack, 200); setParam(*f, stock::comp::release, 5);
        std::vector<float> a(static_cast<std::size_t>(loud + quiet), 0.001f), b;
        for (int i = 0; i < loud; ++i) a[static_cast<std::size_t>(i)] = 0.5f;
        b = a; process(*f, a, b, 128);
        check(-dsp::gainToDb(a[960] / 0.5) / target < 0.2, "a 200 ms attack has barely started after 20 ms");
        check(-dsp::gainToDb(a[static_cast<std::size_t>(loud + 4800)] / 0.001) / target < 0.05, "a 5 ms release has let go entirely 100 ms after the signal stops");
    }
    // Delay: an impulse comes back at the set time; tempo sync reads the host tempo.
    {
        auto e = make("delay"); setParam(*e, stock::delay::time, 10); setParam(*e, stock::delay::feedback, 0);
        setParam(*e, stock::delay::mix, 1); setParam(*e, stock::delay::tone, 20000);
        std::vector<float> l(4000, 0.0f), r(4000, 0.0f); l[0] = 1.0f; process(*e, l, r, 333);
        checkNear(l[480], 1.0, 1e-5, "delay echo at the set time, whatever the block size");
    }
    {
        auto e = make("delay"); FixedTempo tempo; tempo.bpm = 120; e->setPlayHead(&tempo);
        setParam(*e, stock::delay::sync, 1); setParam(*e, stock::delay::division, 2); // 1/8 note
        setParam(*e, stock::delay::feedback, 0); setParam(*e, stock::delay::mix, 1); setParam(*e, stock::delay::tone, 20000);
        std::vector<float> l(20000, 0.0f), r(20000, 0.0f); l[0] = 1.0f; process(*e, l, r);
        checkNear(l[12000], 1.0, 1e-5, "1/8 note at 120 BPM is 250 ms (12000 samples)");
        auto f = make("delay"); tempo.bpm = 60; f->setPlayHead(&tempo);
        setParam(*f, stock::delay::sync, 1); setParam(*f, stock::delay::division, 4);
        setParam(*f, stock::delay::feedback, 0); setParam(*f, stock::delay::mix, 1); setParam(*f, stock::delay::tone, 20000);
        std::vector<float> a(60000, 0.0f), b(60000, 0.0f); a[0] = 1.0f; process(*f, a, b);
        checkNear(a[48000], 1.0, 1e-5, "a quarter note at 60 BPM is one second");
        check(e->getTailLengthSeconds() >= 0.25, "delay tail covers at least one repeat");
        check(f->getTailLengthSeconds() >= 1.0, "delay tail follows the tempo-synced time (a quarter note at 60 BPM is 1 s)");
    }
    {   // Without a tempo the delay assumes 120 BPM.
        auto e = make("delay");
        setParam(*e, stock::delay::sync, 1); setParam(*e, stock::delay::division, 4);
        setParam(*e, stock::delay::feedback, 0); setParam(*e, stock::delay::mix, 1); setParam(*e, stock::delay::tone, 20000);
        std::vector<float> l(30000, 0.0f), r(30000, 0.0f); l[0] = 1.0f; process(*e, l, r);
        checkNear(l[24000], 1.0, 1e-5, "default tempo is 120 BPM");
    }
    // Limiter: ceiling holds, latency is reported and applied.
    {
        auto e = make("limiter"); setParam(*e, stock::limiter::ceiling, -6);
        check(e->getLatencySamples() == 95, "limiter reports 95 samples of latency at 48 kHz");
        auto l = noise(48000, 8.0, 5), r = noise(48000, 8.0, 6); process(*e, l, r, 211);
        check(peak(l, 0, 48000) <= dsp::dbToGain(-6) + 1e-6 && peak(r, 0, 48000) <= dsp::dbToGain(-6) + 1e-6, "limiter ceiling through the processor");
        check(dynamic_cast<stock::LimiterEffect&>(*e).gainReductionDb() > 10.0f, "limiter reports gain reduction");
        auto e44 = make("limiter", 44100); check(e44->getLatencySamples() == 87, "limiter latency follows the sample rate");
    }
    // Limiter true peak: off by default, saved with the state, and it holds the ceiling between samples.
    {
        auto e = make("limiter");
        check(getParam(*e, stock::limiter::truePeak) == 0.0, "limiter true peak is off by default, so an older project sounds as it did");
        setParam(*e, stock::limiter::ceiling, -1); setParam(*e, stock::limiter::truePeak, 1);
        check(e->getLatencySamples() == 95, "true peak does not change the reported latency");
        std::vector<float> l(48000), r;
        for (int i = 0; i < 48000; ++i) l[static_cast<std::size_t>(i)] = static_cast<float>(std::sin(3.14159265358979323846 * 0.5 * i + 3.14159265358979323846 / 4.0));
        r = l; process(*e, l, r, 211);
        double truePeak = 0;   // steady section only: a dead stop makes the filter ring
        for (int i = 24012; i < 48000; ++i)
            for (const auto& phase : alien::TruePeak48k::coefficients) {
                double v = 0; for (int tap = 0; tap < alien::TruePeak48k::taps; ++tap) v += phase[tap] * l[static_cast<std::size_t>(i - tap)];
                truePeak = std::max(truePeak, std::abs(v) / 8192.0);
            }
        check(truePeak <= dsp::dbToGain(-1) * 1.012 && truePeak > dsp::dbToGain(-1) * 0.97, "limiter true peak holds the ceiling between samples through the processor");
        juce::MemoryBlock saved; e->getStateInformation(saved);
        auto restored = make("limiter"); restored->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        check(getParam(*restored, stock::limiter::truePeak) == 1.0, "limiter true peak survives the saved state");
    }
    // Reverb.
    {
        auto e = make("reverb"); setParam(*e, stock::reverb::mix, 1); setParam(*e, stock::reverb::preDelay, 20); setParam(*e, stock::reverb::width, 1);
        std::vector<float> l(48000, 0.0f), r(48000, 0.0f); l[0] = 1.0f; process(*e, l, r, 128);
        check(peak(l, 0, 960) < 1e-9 && peak(r, 0, 960) < 1e-9, "nothing comes out before the pre-delay");
        check(peak(l, 960, 4000) > 1e-4 || peak(r, 960, 4000) > 1e-4, "the reverb sounds after the pre-delay");
        // The comb filters are silent for their first ~1100 samples anyway, so the pre-delay shows as a shift of the onset.
        auto onset = [](const std::vector<float>& a, const std::vector<float>& b) { for (std::size_t i = 0; i < a.size(); ++i) if (std::abs(a[i]) > 1e-9f || std::abs(b[i]) > 1e-9f) return static_cast<int>(i); return -1; };
        auto dry0 = make("reverb"); setParam(*dry0, stock::reverb::mix, 1); setParam(*dry0, stock::reverb::preDelay, 0);
        std::vector<float> p0(24000, 0.0f), q0(24000, 0.0f); p0[0] = 1.0f; process(*dry0, p0, q0, 128);
        auto dry50 = make("reverb"); setParam(*dry50, stock::reverb::mix, 1); setParam(*dry50, stock::reverb::preDelay, 50);
        std::vector<float> p50(24000, 0.0f), q50(24000, 0.0f); p50[0] = 1.0f; process(*dry50, p50, q50, 128);
        const int shift = onset(p50, q50) - onset(p0, q0);
        check(onset(p0, q0) > 0 && onset(p50, q50) > 0, "the reverb produces sound with and without pre-delay");
        check(std::abs(shift - 2400) <= 2, "a 50 ms pre-delay delays the reverb by 2400 samples (shifted by " + std::to_string(shift) + ")");
        auto f = make("reverb"); setParam(*f, stock::reverb::mix, 1); setParam(*f, stock::reverb::width, 0); setParam(*f, stock::reverb::preDelay, 0);
        auto a = noise(8000, 0.4, 7), b = noise(8000, 0.4, 8); process(*f, a, b);
        double worst = 0; for (int i = 0; i < 8000; ++i) worst = std::max(worst, static_cast<double>(std::abs(a[static_cast<std::size_t>(i)] - b[static_cast<std::size_t>(i)])));
        check(worst < 1e-6, "width 0 is mono");
    }
}

static void reverbLevelAndTailTests() {
    // At 100% wet, steady noise comes out at about the level it went in.
    {
        auto e = make("reverb"); setParam(*e, stock::reverb::mix, 1); setParam(*e, stock::reverb::preDelay, 0);
        auto l = noise(96000, 0.3, 21), r = noise(96000, 0.3, 22); const auto l0 = l, r0 = r; process(*e, l, r);
        double in = 0, out = 0; for (int i = 48000; i < 96000; ++i) { in += l0[static_cast<std::size_t>(i)] * l0[static_cast<std::size_t>(i)] + r0[static_cast<std::size_t>(i)] * r0[static_cast<std::size_t>(i)]; out += l[static_cast<std::size_t>(i)] * l[static_cast<std::size_t>(i)] + r[static_cast<std::size_t>(i)] * r[static_cast<std::size_t>(i)]; }
        checkNear(10 * std::log10(out / in), 0.0, 4.0, "wet reverb level is comparable to the input level");
    }
    // The reported tail covers the real decay (to -60 dB) without being absurdly long.
    for (double size : {0.0, 0.5, 1.0}) for (double damping : {0.0, 0.5}) {
        auto e = make("reverb"); setParam(*e, stock::reverb::mix, 1); setParam(*e, stock::reverb::size, size);
        setParam(*e, stock::reverb::damping, damping); setParam(*e, stock::reverb::preDelay, 0);
        const int total = 48000 * 40;
        std::vector<float> l(static_cast<std::size_t>(total), 0.0f), r = l; l[0] = 1.0f; process(*e, l, r, 512);
        // block RMS envelope
        const int win = 480; double top = 0; std::vector<double> env;
        for (int i = 0; i + win <= total; i += win) { double s = 0; for (int k = 0; k < win; ++k) s += l[static_cast<std::size_t>(i + k)] * l[static_cast<std::size_t>(i + k)] + r[static_cast<std::size_t>(i + k)] * r[static_cast<std::size_t>(i + k)]; env.push_back(std::sqrt(s / win)); top = std::max(top, env.back()); }
        double last = 0; for (std::size_t k = 0; k < env.size(); ++k) if (env[k] > top * 1e-3) last = (k + 1) * win / rate;
        const double tail = e->getTailLengthSeconds();
        check(last <= tail, "reverb tail covers the decay: size " + std::to_string(size) + " damping " + std::to_string(damping) + " decays by " + std::to_string(last) + " s, claims " + std::to_string(tail));
        check(tail <= std::max(2.0 * last, last + 0.5), "reverb tail is not absurdly long: size " + std::to_string(size) + " claims " + std::to_string(tail) + " vs " + std::to_string(last));
    }
}

static void reverbPreDelayTailTest() {
    auto a = make("reverb"), b = make("reverb");
    setParam(*a, stock::reverb::preDelay, 0); setParam(*b, stock::reverb::preDelay, 100);
    checkNear(b->getTailLengthSeconds() - a->getTailLengthSeconds(), 0.1, 1e-4, "the reported reverb tail grows by the pre-delay");
    // ...and that is real: with 100 ms pre-delay the sound really does last 100 ms longer, and the claim still covers it.
    auto e = make("reverb"); setParam(*e, stock::reverb::mix, 1); setParam(*e, stock::reverb::size, 0.5); setParam(*e, stock::reverb::damping, 0.5); setParam(*e, stock::reverb::preDelay, 100);
    const int total = 48000 * 12;
    std::vector<float> l(static_cast<std::size_t>(total), 0.0f), r = l; l[0] = 1.0f; process(*e, l, r, 512);
    const int win = 480; double top = 0; std::vector<double> env;
    for (int i = 0; i + win <= total; i += win) { double s = 0; for (int k = 0; k < win; ++k) s += l[static_cast<std::size_t>(i + k)] * l[static_cast<std::size_t>(i + k)] + r[static_cast<std::size_t>(i + k)] * r[static_cast<std::size_t>(i + k)]; env.push_back(std::sqrt(s / win)); top = std::max(top, env.back()); }
    double last = 0; for (std::size_t k = 0; k < env.size(); ++k) if (env[k] > top * 1e-3) last = (k + 1) * win / rate;
    check(last <= e->getTailLengthSeconds(), "the reverb tail covers the decay including a 100 ms pre-delay (decays by " + std::to_string(last) + " s, claims " + std::to_string(e->getTailLengthSeconds()) + ")");
}

// ---------------------------------------------------------------------------
static void robustnessTests() {
    // Hostile input never poisons an effect; it recovers with clean input.
    for (const auto& info : stock::catalog) {
        auto e = make(info.id);
        for (const char* id : {"mix"}) if (e->parameters.getParameter(id)) setParam(*e, id, 1.0);
        if (std::string(info.id) == "delay") setParam(*e, stock::delay::feedback, 0.9);
        std::vector<float> l = noise(1024, 0.5, 4), r = noise(1024, 0.5, 5);
        l[10] = std::numeric_limits<float>::quiet_NaN(); r[20] = std::numeric_limits<float>::infinity();
        l[30] = -std::numeric_limits<float>::infinity(); r[40] = std::numeric_limits<float>::quiet_NaN();
        process(*e, l, r);
        check(allFinite(l) && allFinite(r), std::string(info.id) + ": NaN/Inf input gives finite output");
        std::vector<float> a(48000 * 2, 0.0f), b(48000 * 2, 0.0f);
        process(*e, a, b);
        check(allFinite(a) && allFinite(b), std::string(info.id) + ": stays finite afterwards");
    }
    // Random parameters never give NaN or runaway output.
    std::mt19937 gen(5); std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    for (const auto& info : stock::catalog) {
        bool ok = true; double biggest = 0;
        for (int round = 0; round < 60 && ok; ++round) {
            auto e = make(info.id, round % 2 ? 44100.0 : 96000.0);
            for (auto* p : e->getParameters()) p->setValueNotifyingHost(unit(gen));
            auto l = noise(6000, 2.0, static_cast<unsigned>(round)), r = noise(6000, 2.0, static_cast<unsigned>(round + 99));
            process(*e, l, r, 1 + static_cast<int>(unit(gen) * 600));
            ok = allFinite(l) && allFinite(r);
            biggest = std::max({biggest, peak(l, 0, 6000), peak(r, 0, 6000)});
            ok = ok && biggest < 1.0e5;
        }
        check(ok, std::string(info.id) + ": random parameters stay finite and bounded (largest " + std::to_string(biggest) + ")");
    }
    // Moving parameters from another thread while the audio thread runs.
    for (const auto& info : stock::catalog) {
        auto e = make(info.id);
        std::atomic<bool> stop{false}, bad{false};
        std::thread editor([&] {
            std::mt19937 g(1); std::uniform_real_distribution<float> u(0.0f, 1.0f);
            while (!stop.load()) for (auto* p : e->getParameters()) p->setValueNotifyingHost(u(g));
        });
        auto l = noise(512, 1.0, 1), r = noise(512, 1.0, 2);
        juce::MidiBuffer midi;
        for (int i = 0; i < 3000; ++i) {
            auto a = l, b = r; float* ptrs[]{a.data(), b.data()}; juce::AudioBuffer<float> view(ptrs, 2, 512);
            e->processBlock(view, midi);
            for (float v : a) if (!dsp::finite(v)) bad = true;
        }
        stop = true; editor.join();
        check(!bad.load(), std::string(info.id) + ": editing parameters during playback is safe");
    }
}

static void allocationTests() {
    for (const auto& info : stock::catalog) {
        auto e = make(info.id);
        FixedTempo tempo; e->setPlayHead(&tempo);
        if (std::string(info.id) == "delay") { setParam(*e, stock::delay::sync, 1); setParam(*e, stock::delay::pingPong, 1); }
        std::mt19937 gen(3); std::uniform_real_distribution<float> unit(0.0f, 1.0f);
        auto l = noise(512, 0.8, 1), r = noise(512, 0.8, 2);
        juce::MidiBuffer midi;
        std::size_t used = 0;
        for (int i = 0; i < 400; ++i) {
            if (i % 10 == 0) for (auto* p : e->getParameters()) p->setValueNotifyingHost(unit(gen)); // edits happen off the audio thread
            auto a = l, b = r; float* ptrs[]{a.data(), b.data()}; juce::AudioBuffer<float> view(ptrs, 2, 512);
            const auto before = allocations;
            e->processBlock(view, midi);
            used += allocations - before;
        }
        check(used == 0, std::string(info.id) + ": processBlock allocated " + std::to_string(used) + " time(s)");
    }
}

static void filterEffectTests() {
    // Through the hosted processor: the controls reach the filter.
    auto e = make("filter");
    auto& filterEffect = static_cast<stock::FilterEffect&>(*e);
    check(filterEffect.settings().mode == dsp::FilterMode::lowPass && !filterEffect.settings().steep, "starts as a 12 dB/oct low-pass");
    checkNear(filterEffect.settings().frequency, 1000.0, 0.5, "default cutoff 1 kHz");
    auto l = sine(10000.0, 0.5, 9600), r = l;
    process(*e, l, r);
    check(peak(l, 4800, 9600) < 0.5 * dsp::dbToGain(-35.0), "the default low-pass removes 10 kHz");
    setParam(*e, stock::filter::mode, 1.0); // High-pass
    check(filterEffect.settings().mode == dsp::FilterMode::highPass, "the mode parameter selects high-pass");
    auto h = sine(10000.0, 0.5, 9600), hr = h;
    process(*e, h, hr);
    checkNear(peak(h, 4800, 9600), 0.5, 0.02, "...which passes 10 kHz");
    setParam(*e, stock::filter::slope, 1.0);
    check(filterEffect.settings().steep, "the slope parameter selects 24 dB/oct");
    auto* cutoff = e->parameters.getParameter(stock::filter::cutoff);
    checkNear(cutoff->convertFrom0to1(cutoff->getValueForText("2.5k")), 2500.0, 2.0, "typed cutoff in kHz");
    check(cutoff->getText(cutoff->convertTo0to1(250.0f), 32) == "250 Hz", "cutoff text");
    auto* mode = e->parameters.getParameter(stock::filter::mode);
    check(mode->getText(mode->convertTo0to1(3.0f), 32) == "Notch", "mode text");
    setParam(*e, stock::filter::mode, 0.0); setParam(*e, stock::filter::slope, 0.0);
    setParam(*e, stock::filter::cutoff, 200.0);
    setParam(*e, stock::filter::resonance, 0.7071);
    const double plain = e->getTailLengthSeconds();
    setParam(*e, stock::filter::resonance, 10.0);
    check(e->getTailLengthSeconds() > plain, "the reported tail grows with resonance, so exports keep the ringing");
    check(e->getLatencySamples() == 0, "the filter adds no latency");
}

static void saturatorEffectTests() {
    auto e = make("saturator");
    auto& sat = static_cast<stock::SaturatorEffect&>(*e);
    check(e->getLatencySamples() == dsp::Saturator::latency, "the saturator reports its oversampling latency");
    check(sat.settings().curve == dsp::SaturationCurve::soft && std::abs(sat.settings().driveDb - 6.0) < 1e-4 && sat.settings().toneHz >= 19999.0,
          "starts soft, +6 dB drive, tone open");
    setParam(*e, stock::saturator::character, 2.0);
    check(sat.settings().curve == dsp::SaturationCurve::hard, "the character parameter selects hard");
    auto* tone = e->parameters.getParameter(stock::saturator::tone);
    check(tone->getText(1.0f, 32) == "Open", "open tone text");
    checkNear(tone->convertFrom0to1(tone->getValueForText("3k")), 3000.0, 2.0, "typed tone");
    auto* drive = e->parameters.getParameter(stock::saturator::drive);
    check(drive->getText(drive->convertTo0to1(12.0f), 32) == "12.0 dB", "drive text");
    // In a rack, latency compensation lines a saturated track up with a dry one.
    setParam(*e, stock::saturator::mix, 0.0);
    std::vector<float> l(2048, 0.0f), r(2048, 0.0f);
    l[100] = r[100] = 1.0f;
    process(*e, l, r);
    check(l[static_cast<std::size_t>(100 + dsp::Saturator::latency)] == 1.0f, "a click comes out exactly the reported latency later");
}

// The Echo starts on its settings: new, or after a reset, nothing glides from an older value.
using EchoSettings = std::vector<std::pair<const char*, double>>;
static void setEcho(stock::Effect& e, const EchoSettings& settings) { for (const auto& [id, value] : settings) setParam(e, id, value); }

static void echoStartTests() {
    namespace echo = stock::echo;
    const EchoSettings plain{{echo::time, 200}, {echo::feedback, 0.5}, {echo::modDepth, 0}, {echo::spread, 0}, {echo::mix, 1}};
    const auto runTone = [](stock::Effect& e) {   // 20 ms of sound at the very start, then silence
        auto l = sine(1000, 0.5, 960); l.resize(48000, 0.0f);
        auto r = l; process(e, l, r);
        return std::pair{l, r};
    };
    const auto checkStart = [&](stock::Effect& e, const std::string& when) {
        const auto [l, r] = runTone(e);
        for (const auto* side : {&l, &r}) {
            check(peak(*side, 0, 960) < 1e-6, when + ": at full Mix the dry sound is not heard");
            check(peak(*side, 960, 9600) < 1e-6, when + ": silence until the first repeat is due");
            checkNear(peak(*side, 9600, 10560), 0.5, 0.001, when + ": the first repeat comes on time, at full level");
        }
    };
    auto fresh = make("echo");
    setEcho(*fresh, plain);
    checkStart(*fresh, "new Echo");

    auto used = make("echo");
    setEcho(*used, {{echo::time, 20}, {echo::feedback, 0}, {echo::mix, 0}});
    { auto l = noise(48000, 0.5, 1), r = l; process(*used, l, r); }
    used->reset();
    setEcho(*used, plain);
    checkStart(*used, "Echo after a reset");

    // Every setting, not only Time and Mix: what is heard does not depend on what was set before the reset.
    const EchoSettings all{{echo::time, 10}, {echo::feedback, 0.8}, {echo::hpHz, 700}, {echo::lpHz, 2500},
                           {echo::modRate, 7}, {echo::modDepth, 0.9}, {echo::spread, 0.8}, {echo::mix, 0.6}};
    auto settled = make("echo");                    // already on these settings before the reset
    setEcho(*settled, all);
    { std::vector<float> l(96000, 0.0f), r = l; process(*settled, l, r); }
    settled->reset();
    const auto expected = runTone(*settled);
    auto first = make("echo");
    setEcho(*first, all);
    check(runTone(*first) == expected, "a new Echo starts on every one of its settings");
    for (const auto& [id, value] : all) {           // one at a time, so each setting is proven on its own
        auto e = make("echo");
        setEcho(*e, all);
        auto* p = e->parameters.getParameter(id);
        p->setValueNotifyingHost(p->getValue() < 0.5f ? 1.0f : 0.0f);
        { std::vector<float> l(96000, 0.0f), r = l; process(*e, l, r); }
        e->reset();
        setParam(*e, id, value);
        check(runTone(*e) == expected, std::string("after a reset the Echo starts on its new setting: ") + id);
    }
}

// Only a start jumps: a setting changed while sound is playing still glides.
static void echoGlideTests() {
    namespace echo = stock::echo;
    const auto biggestStep = [](const std::vector<float>& x) {
        double step = 0; for (std::size_t i = 1; i < x.size(); ++i) step = std::max(step, static_cast<double>(std::abs(x[i] - x[i - 1])));
        return step;
    };
    {   // Mix from dry to wet under a steady level, before any repeat arrives: a fade, not a cut.
        auto e = make("echo");
        setEcho(*e, {{echo::time, 2000}, {echo::modDepth, 0}, {echo::mix, 0}});
        std::vector<float> l(4800, 0.5f), r = l; process(*e, l, r);
        check(peak(l, 0, 4800) == 0.5 && biggestStep(l) == 0.0, "at no Mix the Echo passes the sound untouched");
        setParam(*e, echo::mix, 1);
        std::vector<float> after(24000, 0.5f), other = after; process(*e, after, other);
        check(after.front() > 0.49f && biggestStep(after) < 0.005 && std::abs(after.back()) < 1e-6f, "Mix glides while sound is playing");
    }
    {   // Time under a rising line: the repeat slides to its new place, so the line never jumps.
        auto e = make("echo");
        setEcho(*e, {{echo::time, 100}, {echo::feedback, 0}, {echo::modDepth, 0}, {echo::mix, 1}});
        const auto rising = [](int from) { std::vector<float> x(48000); for (int i = 0; i < 48000; ++i) x[static_cast<std::size_t>(i)] = static_cast<float>((from + i) * 1.0e-5); return x; };
        auto l = rising(0), r = l; process(*e, l, r);
        const float last = l.back();
        setParam(*e, echo::time, 200);
        auto after = rising(48000), other = after; process(*e, after, other);
        check(std::abs(after.front() - last) < 1e-4 && biggestStep(after) < 1e-4, "Time glides while sound is playing");
        checkNear(after.back(), (95999 - 9600) * 1.0e-5, 1e-4, "and arrives at the new Time");
    }
}

// ---------------------------------------------------------------------------
// The looper's buttons act on a press, so they load released whatever was saved.
static bool momentary(const juce::String& id) {
    for (const auto* ids : {&stock::looper::record, &stock::looper::mute, &stock::looper::undo, &stock::looper::clear})
        for (const char* button : *ids) if (id == button) return true;
    return id == stock::looper::stop || id == stock::denoise::learn;   // a saved denoiser opens with Learn off
}

static void stateTests() {
    std::mt19937 gen(11); std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    for (const auto& info : stock::catalog) {
        auto a = make(info.id);
        for (auto* p : a->getParameters()) p->setValueNotifyingHost(unit(gen));
        juce::MemoryBlock saved; a->getStateInformation(saved);
        check(saved.getSize() > 0, std::string(info.id) + ": state is written");
        auto b = make(info.id);
        b->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        bool same = true; // compare what the audio thread sees (switches and choices snap to their steps)
        for (auto* p : a->getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p); ranged && !momentary(ranged->paramID))
                same = same && std::abs(*a->parameters.getRawParameterValue(ranged->paramID) - *b->parameters.getRawParameterValue(ranged->paramID)) < 1e-4f;
        check(same, std::string(info.id) + ": parameters survive a state round trip");
        auto l1 = noise(3000, 0.5, 1), r1 = noise(3000, 0.5, 2), l2 = l1, r2 = r1;
        process(*a, l1, r1); process(*b, l2, r2);
        double worst = 0; for (std::size_t i = 0; i < l1.size(); ++i) worst = std::max(worst, static_cast<double>(std::abs(l1[i] - l2[i])));
        check(worst < 1e-5, std::string(info.id) + ": restored effect sounds identical (" + std::to_string(worst) + ")");
        // Garbage, empty and foreign state must not crash or leave values out of range.
        auto c = make(info.id);
        const std::vector<float> before = [&] { std::vector<float> v; for (auto* p : c->getParameters()) v.push_back(p->getValue()); return v; }();
        std::vector<unsigned char> junk(500); for (auto& byte : junk) byte = static_cast<unsigned char>(unit(gen) * 255);
        c->setStateInformation(junk.data(), static_cast<int>(junk.size()));
        c->setStateInformation(junk.data(), 0);
        c->setStateInformation(nullptr, 0);
        auto other = make(std::string(info.id) == "eq" ? "delay" : "eq");
        juce::MemoryBlock foreign; other->getStateInformation(foreign);
        c->setStateInformation(foreign.getData(), static_cast<int>(foreign.getSize()));
        bool unchanged = true; int i = 0;
        for (auto* p : c->getParameters()) { unchanged = unchanged && p->getValue() == before[static_cast<std::size_t>(i++)]; }
        check(unchanged, std::string(info.id) + ": junk or another effect's state is ignored");
    }
    // A state with only some parameters leaves the rest valid.
    {
        auto e = make("compressor");
        juce::XmlElement root(e->parameters.state.getType().toString());
        auto* p = root.createNewChildElement("PARAM"); p->setAttribute("id", stock::comp::threshold); p->setAttribute("value", -30.0);
        juce::MemoryBlock block; juce::AudioProcessor::copyXmlToBinary(root, block);
        e->setStateInformation(block.getData(), static_cast<int>(block.getSize()));
        checkNear(getParam(*e, stock::comp::threshold), -30.0, 1e-4, "partial state sets the parameters it names");
        check(getParam(*e, stock::comp::ratio) >= 1.0 && getParam(*e, stock::comp::ratio) <= 20.0, "...and leaves the others in range");
    }
    // Values outside the range in a saved file are clamped.
    {
        auto e = make("limiter");
        juce::XmlElement root(e->parameters.state.getType().toString());
        auto* p = root.createNewChildElement("PARAM"); p->setAttribute("id", stock::limiter::ceiling); p->setAttribute("value", 900.0);
        juce::MemoryBlock block; juce::AudioProcessor::copyXmlToBinary(root, block);
        e->setStateInformation(block.getData(), static_cast<int>(block.getSize()));
        check(getParam(*e, stock::limiter::ceiling) <= 0.0, "an out-of-range saved value cannot raise the ceiling above 0 dBFS");
        check(getParam(*e, stock::limiter::truePeak) == 0.0, "a saved state without true peak leaves it off");
    }
}

// ---------------------------------------------------------------------------
static PluginState stockState(const char* id, bool bypass = false) {
    for (const auto& info : stock::catalog)
        if (std::string(info.id) == id) return {stock::describe(info).createXml()->toString(), {}, bypass};
    return {};
}

static void chorusHostTests() {
    auto runtime = std::make_unique<PluginRuntime>(); runtime->prepare(48000); PluginHost host(*runtime);
    std::vector<PluginRackState> racks(1); PluginRackState master; racks[0].effects = {stockState("chorus")};
    check(host.restore(racks, master, 48000).isEmpty(), "chorus restores in track rack");
    const auto instance = racks[0].effects[0].instanceId;
    const auto bindings = host.parameterBindings();
    for (const char* id : {stock::chorus::rate, stock::chorus::depth, stock::chorus::mix}) {
        const auto* binding = automation::resolve({instance, id}, bindings);
        check(binding && binding->slot == 0, std::string("chorus exposes stable automation binding: ") + id);
    }
    auto* chorus = dynamic_cast<stock::ChorusEffect*>(runtime->racks[0].effects[0].processor.get());
    check(chorus && chorus->getLatencySamples() == 0 && chorus->getTailLengthSeconds() >= .028, "chorus reports dry-path latency and bounded tail");
    setParam(*chorus, stock::chorus::depth, .8); host.snapshot(racks, master);
    std::vector<automation::ParameterLane> lanes;
    for (const char* id : {stock::chorus::rate, stock::chorus::depth, stock::chorus::mix}) {
        automation::ParameterLane lane; lane.target = {instance, id}; lane.points = {{0, .75f, automation::Curve::hold}}; lanes.push_back(std::move(lane));
    }
    const auto allocationsBefore = allocations; const int changed = runtime->applyParameterAutomation(lanes, 0);
    const bool allocated = allocations != allocationsBefore;
    check(changed == 3 && !allocated, "chorus automation applies all controls without allocating");
    for (const char* id : {stock::chorus::rate, stock::chorus::depth, stock::chorus::mix}) checkNear(chorus->parameters.getParameter(id)->getValue(), .75, 1e-6, "chorus receives normalized automation");
    auto saved = racks[0].effects[0]; check(host.restore(racks, master, 48000).isEmpty(), "saved chorus restores");
    chorus = dynamic_cast<stock::ChorusEffect*>(runtime->racks[0].effects[0].processor.get());
    checkNear(getParam(*chorus, stock::chorus::depth), .8, 1e-6, "chorus host snapshot retains depth");
    master.effects = {saved}; racks[0].effects.clear(); check(host.restore(racks, master, 48000).isEmpty(), "chorus can move to master rack with identity and state");
}

static void phaserHostTests() {
    auto runtime = std::make_unique<PluginRuntime>(); runtime->prepare(48000); PluginHost host(*runtime);
    std::vector<PluginRackState> racks(1); PluginRackState master; racks[0].effects = {stockState("phaser")};
    check(host.restore(racks, master, 48000).isEmpty(), "phaser restores in track rack");
    const auto instance = racks[0].effects[0].instanceId; const auto bindings = host.parameterBindings();
    std::vector<automation::ParameterLane> lanes;
    for (const char* id : {stock::phaser::rate, stock::phaser::depth, stock::phaser::feedback, stock::phaser::mix}) {
        check(automation::resolve({instance, id}, bindings) != nullptr, "phaser exposes persistent automation target");
        automation::ParameterLane lane; lane.target = {instance, id}; lane.points = {{0, .75f, automation::Curve::hold}}; lanes.push_back(std::move(lane));
    }
    host.changed.store(false);
    const auto before = allocations; const int changed = runtime->applyParameterAutomation(lanes, 0); const bool allocated = allocations != before;
    check(changed == 4 && !allocated, "phaser automation applies all controls without allocating");
    auto* effect = dynamic_cast<stock::PhaserEffect*>(runtime->racks[0].effects[0].processor.get());
    check(effect && effect->getLatencySamples() == 0 && effect->getTailLengthSeconds() >= 2, "phaser reports zero dry latency and conservative feedback tail");
    for (const char* id : {stock::phaser::rate, stock::phaser::depth, stock::phaser::feedback, stock::phaser::mix}) checkNear(effect->parameters.getParameter(id)->getValue(), .75, 1e-6, "phaser receives runtime automation");
    checkNear(effect->settings().depth, .75, 1e-6, "phaser DSP sees automated depth rather than stale APVTS cache");
    checkNear(effect->settings().feedback, .75 * .85, 1e-6, "phaser DSP sees automated feedback");
    std::unique_ptr<juce::AudioProcessorEditor> editor(effect->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::PhaserEditor*>(editor.get()); check(panel != nullptr, "phaser custom editor available");
    if (panel) { panel->refreshFromParameters(); checkNear(panel->knob(1).slider.getValue(), .75, 1e-6, "phaser editor follows host automation on message thread"); }
    editor.reset();
    host.snapshot(racks, master); check(!host.changed.load(), "phaser automation/editor refresh/snapshot do not emit user edit events"); master.effects = racks[0].effects; racks[0].effects.clear();
    check(host.restore(racks, master, 48000).isEmpty(), "phaser moves to master with saved state");
    effect = dynamic_cast<stock::PhaserEffect*>(runtime->racks[PluginRuntime::masterIndex].effects[0].processor.get());
    check(effect && std::abs(effect->parameters.getParameter(stock::phaser::feedback)->getValue() - .75f) < 1e-6, "phaser state survives host snapshot/restore");
}

// Host automation calls setValue without listener notifications (none may run on the audio
// thread). Every stock effect must still play, show and save the automated settings, and none
// of that may look like a user edit (issue #179).
static void silentAutomationTests() {
    const auto load = [](const std::vector<float>& l, const std::vector<float>& r, int split) {
        // Loud, then quiet: a gate, compressor or limiter sounds different on each half.
        auto left = l, right = r;
        for (std::size_t i = static_cast<std::size_t>(split); i < left.size(); ++i) { left[i] *= .01f; right[i] *= .01f; }
        return std::pair{left, right};
    };
    const int length = 24000, split = 12000;
    const auto input = load(noise(length, .3, 7), noise(length, .3, 8), split);
    const auto render = [&](juce::AudioProcessor& e) { auto l = input.first, r = input.second; process(e, l, r); return std::pair{l, r}; };
    const auto difference = [](const std::pair<std::vector<float>, std::vector<float>>& a, const std::pair<std::vector<float>, std::vector<float>>& b) {
        double d = 0;
        for (std::size_t i = 0; i < a.first.size(); ++i)
            d = std::max({d, static_cast<double>(std::abs(a.first[i] - b.first[i])), static_cast<double>(std::abs(a.second[i] - b.second[i]))});
        return d;
    };
    for (const auto& info : stock::catalog) {
        const std::string name = info.id;
        auto runtime = std::make_unique<PluginRuntime>(); runtime->prepare(48000); PluginHost host(*runtime);
        std::vector<PluginRackState> racks(1); PluginRackState master; racks[0].effects = {stockState(info.id)};
        check(host.restore(racks, master, 48000).isEmpty(), name + " restores in a track rack");
        auto* automated = dynamic_cast<stock::Effect*>(runtime->racks[0].effects[0].processor.get());
        if (automated == nullptr) { check(false, name + " is hosted as a stock effect"); continue; }
        automated->prepareToPlay(rate, 512);
        // Every control moved well away from its default: by automation on one instance, by
        // ordinary notifying host edits on a reference instance.
        auto reference = make(info.id), untouched = make(info.id);
        reference->setPlayHead(automated->getPlayHead()); untouched->setPlayHead(automated->getPlayHead()); // same tempo for a synced delay
        const auto instance = racks[0].effects[0].instanceId;
        std::vector<automation::ParameterLane> lanes;
        const auto& params = automated->getParameters();
        const int paramCount = params.size();   // restoring below replaces `automated`, and `params` with it
        int automatable = 0;
        for (int i = 0; i < params.size(); ++i) {
            const auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(params[i]);
            const float target = params[i]->getDefaultValue() < .5f ? .8f : .2f;
            automation::ParameterLane lane; lane.target = {instance, ranged->paramID.toStdString()};
            lane.points = {{0, target, automation::Curve::hold}}; lanes.push_back(std::move(lane));
            // A lane for a control that cannot be automated (the denoiser's Learn) must change nothing.
            if (!ranged->isAutomatable()) continue;
            ++automatable;
            reference->getParameters()[i]->setValueNotifyingHost(target);
        }
        check(automatable == params.size() || name == "denoise", name + " lets every control be automated");
        host.changed.store(false);
        const auto before = allocations;
        const int changed = runtime->applyParameterAutomation(lanes, 0);
        const bool allocated = allocations != before; // before building any message string
        check(changed == automatable && !allocated, name + " automation applies every control without allocating");

        const auto heard = render(*automated), expected = render(*reference), plain = render(*untouched);
        // Pitch correction leaves unpitched input (this noise) alone whatever its settings; pitchCorrectTests shows its
        // settings changing a pitched note.
        if (name != "pitchcorrect") check(difference(expected, plain) > 1e-3, name + " test settings are audibly different from the defaults");
        checkNear(difference(heard, expected), 0.0, 1e-6, name + " plays automated settings rather than a stale parameter cache");

        std::unique_ptr<juce::AudioProcessorEditor> editor(automated->createEditorAndMakeActive());
        if (auto* panel = dynamic_cast<stock::EffectEditor*>(editor.get())) {
            panel->refreshFromParameters();
            for (std::size_t k = 0; k < panel->knobCount(); ++k) {
                auto& parameter = panel->knob(k).parameter();
                const double shown = panel->knob(k).slider.getValue(), actual = parameter.convertFrom0to1(parameter.getValue());
                checkNear(shown, actual, 1e-4 * std::max(1.0, std::abs(actual)), name + " editor knob follows automation: " + parameter.paramID.toStdString());
            }
            if (auto* d = dynamic_cast<stock::DelayEditor*>(panel))
                check(d->syncButton().getToggleState() == (reference->parameters.getParameter(stock::delay::sync)->getValue() >= .5f),
                      "delay sync button follows automation");
            if (auto* f = dynamic_cast<stock::FilterEditor*>(panel))
                check(f->modeBox().getSelectedItemIndex() == static_cast<int>(static_cast<stock::FilterEffect&>(*reference).settings().mode),
                      "filter mode menu follows automation");
            if (auto* s = dynamic_cast<stock::SaturatorEditor*>(panel))
                check(s->characterBox().getSelectedItemIndex() == static_cast<int>(static_cast<stock::SaturatorEffect&>(*reference).settings().curve),
                      "saturator character menu follows automation");
        } else check(false, name + " has a stock editor");
        editor.reset();

        host.snapshot(racks, master);
        check(!host.changed.load(), name + " automation, editor refresh and snapshot are not user edits");
        check(host.restore(racks, master, 48000).isEmpty(), name + " restores from a snapshot taken during automation");
        auto* restored = dynamic_cast<stock::Effect*>(runtime->racks[0].effects[0].processor.get());
        // Plain values: a switch set to 0.8 reports 0.8 until it is saved, and "on" after.
        const auto plainAt = [](stock::Effect& e, int i) { return stock::plainValue(*dynamic_cast<juce::RangedAudioParameter*>(e.getParameters()[i])); };
        for (int i = 0; restored != nullptr && i < paramCount; ++i) {
            const auto* control = dynamic_cast<juce::RangedAudioParameter*>(reference->getParameters()[i]);
            const double expected = momentary(control->paramID) ? 0.0 : plainAt(*reference, i);
            checkNear(plainAt(*restored, i), expected, 1e-5 * std::max(1.0, std::abs(expected)),
                      name + " saves the automated value of parameter " + std::to_string(i));
        }
    }
}

static void hostTests() {
    // instantiatePlugin
    {
        juce::String error;
        auto plugin = instantiatePlugin(stockState("compressor"), false, 48000, error);
        check(plugin && error.isEmpty() && plugin->getName() == "Alien Compressor", "a stock effect is created from its rack entry");
        check(!instantiatePlugin(stockState("eq"), true, 48000, error) && error.isNotEmpty(), "stock effects are refused in the instrument slot");
        auto unknown = stockState("eq");
        unknown.descriptionXml = unknown.descriptionXml.replace("\"eq\"", "\"warp-drive\"");
        check(!instantiatePlugin(unknown, false, 48000, error) && error.contains("Unknown stock effect"), "an unknown stock effect is reported, not substituted");
        auto badState = stockState("eq"); badState.stateBase64 = "!!!not base64!!!";
        check(!instantiatePlugin(badState, false, 48000, error) && error.isNotEmpty(), "corrupt saved state is reported");
        juce::PluginDescription vst; vst.name = "x"; vst.pluginFormatName = "VST3"; vst.fileOrIdentifier = "/missing.vst3";
        check(!instantiatePlugin({vst.createXml()->toString(), {}, false}, false, 48000, error) && error.isNotEmpty(), "a missing VST3 still fails cleanly");
        juce::PluginDescription clap; clap.name = "x"; clap.pluginFormatName = "CLAP"; clap.fileOrIdentifier = "/x.clap";
        check(!instantiatePlugin({clap.createXml()->toString(), {}, false}, false, 48000, error)
              && error.containsIgnoreCase("hosted"), "CLAP descriptions are refused until a CLAP host path exists");
        juce::PluginDescription au; au.name = "x"; au.pluginFormatName = "AudioUnit"; au.fileOrIdentifier = "AudioUnit:Demo/aufx,demo,Alns";
       #if JUCE_PLUGINHOST_AU
        check(isHostedPluginFormat(au.pluginFormatName), "AudioUnit is a hosted format when AU hosting is compiled in");
        // No real AU binary in CI; a fake factory proves the gate accepts the format name.
        auto factory = [](const juce::PluginDescription&, double, int, juce::String& err) -> std::unique_ptr<juce::AudioProcessor> {
            err = "probe-only"; return {};
        };
        check(!instantiatePlugin({au.createXml()->toString(), {}, false}, false, 48000, error, factory)
              && error == "probe-only", "AudioUnit descriptions pass the hosted-format gate");
       #else
        check(!instantiatePlugin({au.createXml()->toString(), {}, false}, false, 48000, error)
              && error.containsIgnoreCase("hosted"), "AudioUnit descriptions are refused when AU hosting is off");
       #endif
    }
    // An effect this build does not know stays in the project untouched and does not stop the rest of the rack.
    {
        auto runtime = std::make_unique<PluginRuntime>();
        runtime->prepare(48000);
        PluginHost host(*runtime);
        std::vector<PluginRackState> racks(1); PluginRackState master;
        auto future = stockState("eq"); future.descriptionXml = future.descriptionXml.replace("\"eq\"", "\"warp-drive\""); future.stateBase64 = "YWJj";
        racks[0].effects = {future, stockState("limiter")};
        const auto errors = host.restore(racks, master, 48000);
        check(errors.contains("Unknown stock effect"), "an unknown stock effect is reported when the rack loads");
        check(runtime->racks[0].effectCount == 2 && !runtime->racks[0].effects[0].processor && runtime->racks[0].effects[1].processor, "...and the rest of the rack still loads");
        check(!automation::resolve({future.instanceId, "cutoff"}, host.parameterBindings()), "missing plugin has no runtime parameter binding");
        host.snapshot(racks, master);
        check(racks[0].effects[0] == future, "...its saved description and state are kept for a build that knows it");
        runtime->begin(512, 120, true, 0);
        for (int i = 0; i < 512; ++i) { runtime->tracks[0].setSample(0, i, 0.25f); runtime->tracks[0].setSample(1, i, 0.25f); }
        runtime->effectsAndAlign(512); // the limiter after the placeholder delays the track by its 95 samples
        checkNear(runtime->tracks[0].getSample(0, 400), 0.25, 1e-6, "audio passes through a placeholder slot");
    }
    // A rack with stock effects restores, edits are noticed, and state survives snapshot and restore.
    {
        auto runtime = std::make_unique<PluginRuntime>();
        runtime->prepare(48000);
        PluginHost host(*runtime);
        std::vector<PluginRackState> racks(2); PluginRackState master;
        racks[0].effects = {stockState("eq"), stockState("compressor"), stockState("limiter")};
        master.effects = {stockState("reverb")};
        check(host.restore(racks, master, 48000).isEmpty(), "stock effects restore without errors");
        check(runtime->racks[0].effectCount == 3 && runtime->racks[0].effects[1].processor && runtime->racks[PluginRuntime::masterIndex].effectCount == 1, "effects are placed in the racks");
        check(runtime->rackLatency(runtime->racks[0]) == 95, "rack latency includes the limiter");
        const automation::ParameterTarget target{racks[0].effects[1].instanceId, stock::comp::threshold};
        const auto bindings = host.parameterBindings();
        const auto* bound = automation::resolve(target, bindings);
        check(bound && bound->rack == 0 && bound->slot == 1, "stable stock parameter ID resolves to runtime slot");
        std::swap(racks[0].effects[0], racks[0].effects[1]);
        check(host.restore(racks, master, 48000).isEmpty(), "reordered stock effects restore");
        const auto reordered = host.parameterBindings();
        bound = automation::resolve(target, reordered);
        check(bound && bound->slot == 0, "binding follows effect reorder");
        auto savedEffect = racks[0].effects[0];
        racks[0].effects[0] = stockState("compressor");
        check(host.restore(racks, master, 48000).isEmpty()
            && !automation::resolve(target, host.parameterBindings()), "replacement cannot inherit old automation");
        check(automation::resolve(target, bindings) != nullptr, "owned binding snapshot survives runtime reload");
        racks[0].effects[0] = savedEffect;
        std::swap(racks[0].effects[0], racks[0].effects[1]);
        check(host.restore(racks, master, 48000).isEmpty(), "original order restored");
        host.changed.store(false);
        auto* comp = dynamic_cast<stock::CompressorEffect*>(runtime->racks[0].effects[1].processor.get());
        setParam(*comp, stock::comp::threshold, -33);
        check(host.changed.load(), "editing a stock effect marks the project as changed");
        host.snapshot(racks, master);
        check(racks[0].effects[1].instanceId == target.instance, "state snapshot preserves persistent identity");
        check(racks[0].effects[1].stateBase64.isNotEmpty() && racks[0].effects[1].descriptionXml == stockState("compressor").descriptionXml, "snapshot keeps the identity and stores parameters");
        PluginHost second(*runtime);
        check(second.restore(racks, master, 48000).isEmpty(), "restoring from the snapshot works");
        checkNear(getParam(dynamic_cast<stock::Effect&>(*runtime->racks[0].effects[1].processor), stock::comp::threshold), -33.0, 1e-3, "parameter values survive snapshot and restore");
        // Project file round trip, including bypass.
        SessionProjectData project; project.plugins[0] = racks[0]; project.plugins[0].effects[0].bypass = true; project.masterPlugins = master;
        juce::String error; SessionProjectData parsed;
        check(parseSessionProject(serializeSessionProject(project), parsed, error) && parsed.plugins[0] == project.plugins[0] && parsed.masterPlugins == master, "stock effects survive the project file");
    }
    // Processing through the runtime: order, bypass, master.
    {
        auto runtime = std::make_unique<PluginRuntime>();
        runtime->prepare(48000);
        PluginHost host(*runtime);
        std::vector<PluginRackState> racks(1); PluginRackState master;
        racks[0].effects = {stockState("eq")};
        check(host.restore(racks, master, 48000).isEmpty(), "restore");
        auto* eq = dynamic_cast<stock::Effect*>(runtime->racks[0].effects[0].processor.get());
        setParam(*eq, stock::eq::output, -6.0206);
        runtime->begin(64, 120, true, 0);
        for (int i = 0; i < 64; ++i) { runtime->tracks[0].setSample(0, i, 0.5f); runtime->tracks[0].setSample(1, i, 0.5f); }
        runtime->effectsAndAlign(64);
        checkNear(runtime->tracks[0].getSample(0, 63), 0.25, 2e-3, "an EQ in a track rack processes that track");
        runtime->racks[0].effects[0].bypass = true;
        runtime->begin(64, 120, true, 0);
        for (int i = 0; i < 64; ++i) { runtime->tracks[0].setSample(0, i, 0.5f); runtime->tracks[0].setSample(1, i, 0.5f); }
        runtime->effectsAndAlign(64);
        check(runtime->tracks[0].getSample(0, 63) == 0.5f, "bypass leaves the audio untouched");
    }
    // Latency compensation across tracks.
    {
        auto runtime = std::make_unique<PluginRuntime>();
        runtime->prepare(48000);
        PluginHost host(*runtime);
        std::vector<PluginRackState> racks(2); PluginRackState master;
        racks[0].effects = {stockState("limiter")};
        check(host.restore(racks, master, 48000).isEmpty(), "restore");
        runtime->begin(512, 120, true, 0);
        for (int t = 0; t < 2; ++t) { runtime->tracks[static_cast<std::size_t>(t)].setSample(0, 0, 0.5f); runtime->tracks[static_cast<std::size_t>(t)].setSample(1, 0, 0.5f); }
        runtime->effectsAndAlign(512);
        checkNear(runtime->tracks[0].getSample(0, 95), 0.5, 1e-6, "the limited track arrives 95 samples late...");
        checkNear(runtime->tracks[1].getSample(0, 95), 0.5, 1e-6, "...and the other track is delayed to match");
        checkNear(runtime->tracks[1].getSample(0, 0), 0.0, 1e-9, "nothing arrives early");
    }
}

// ---------------------------------------------------------------------------
static bool imageHasDetail(const juce::Image& image) {
    if (image.isNull() || image.getWidth() < 50 || image.getHeight() < 50) return false;
    std::set<juce::uint32> colours;
    for (int y = 0; y < image.getHeight(); y += 3) for (int x = 0; x < image.getWidth(); x += 3) colours.insert(image.getPixelAt(x, y).getARGB());
    return colours.size() > 8;
}

static void editorTests() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    const char* snapshotDirectory = std::getenv("ALIEN_SNAPSHOT_DIR");
    for (const auto& info : stock::catalog) {
        auto e = make(info.id);
        std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
        check(editor != nullptr && editor->getWidth() >= 300 && editor->getHeight() >= 200, std::string(info.id) + ": editor opens at a sensible size");
        if (!editor) continue;
        auto* base = dynamic_cast<stock::EffectEditor*>(editor.get());
        check(base != nullptr && base->knobCount() >= 3, std::string(info.id) + ": editor has knobs");
        if (!base) continue;
        // Every knob drives its parameter, and the parameter drives the knob.
        for (std::size_t k = 0; k < base->knobCount(); ++k) {
            auto& slider = base->knob(k).slider;
            const double mid = 0.5 * (slider.getMinimum() + slider.getMaximum());
            slider.setValue(mid, juce::sendNotificationSync);
            check(std::abs(slider.getValue() - mid) < (slider.getMaximum() - slider.getMinimum()) * 0.02, std::string(info.id) + ": knob holds its value");
        }
        for (std::size_t k = 0; k < base->knobCount(); ++k) { // every control has been laid out inside the window
            const auto bounds = base->knob(k).getBounds();
            check(bounds.getWidth() >= 40 && bounds.getHeight() >= 60 && editor->getLocalBounds().contains(bounds), std::string(info.id) + ": knob " + std::to_string(k) + " is laid out inside the editor");
            for (std::size_t other = 0; other < k; ++other)
                check(!bounds.intersects(base->knob(other).getBounds()), std::string(info.id) + ": knob " + std::to_string(k) + " does not cover knob " + std::to_string(other));
        }
        for (int step = 0; step < 4; ++step) { // the editor repaints without trouble while the sound runs
            auto l = noise(512, 0.5, static_cast<unsigned>(step)), r = l; process(*e, l, r); base->repaint();
        }
        const auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
        check(imageHasDetail(image), std::string(info.id) + ": editor draws real content");
        if (snapshotDirectory) {
            juce::File(snapshotDirectory).createDirectory();
            juce::File file = juce::File(snapshotDirectory).getChildFile(juce::String(info.id) + ".png");
            juce::FileOutputStream out(file); out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(image, out);
        }
    }
    // Moving a knob moves the parameter.
    {
        auto e = make("compressor");
        std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
        auto* base = dynamic_cast<stock::EffectEditor*>(editor.get());
        auto& threshold = base->knob(0).slider;
        threshold.setValue(-40.0, juce::sendNotificationSync);
        checkNear(getParam(*e, stock::comp::threshold), -40.0, 0.05, "turning the threshold knob sets the parameter");
        setParam(*e, stock::comp::threshold, -12.0);
        checkNear(threshold.getValue(), -12.0, 0.05, "changing the parameter (automation, undo) moves the knob");
        checkNear(threshold.getDoubleClickReturnValue(), -18.0, 0.01, "double-clicking a knob returns it to the default");
    }
    // EQ curve: coordinates invert, the curve matches the filters, and moving a handle edits the bands.
    {
        for (double hz : {20.0, 100.0, 1000.0, 20000.0}) checkNear(stock::eqmap::xToFrequency(stock::eqmap::frequencyToX(hz, 600.0f), 600.0f), hz, hz * 1e-4, "frequency to x and back");
        for (double db : {-18.0, -5.0, 0.0, 7.5, 18.0}) checkNear(stock::eqmap::yToGain(stock::eqmap::gainToY(db, 200.0f), 200.0f), db, 1e-4, "gain to y and back");
        auto e = make("eq");
        std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
        auto* eqEditor = dynamic_cast<stock::EqEditor*>(editor.get());
        check(eqEditor != nullptr, "EQ editor type");
        auto& curve = eqEditor->response();
        checkNear(curve.responseDb(1000.0), 0.0, 1e-9, "a flat EQ draws a flat curve");
        curve.moveBand(1, 2000.0, 9.0);
        checkNear(getParam(*e, stock::eq::m1Freq), 2000.0, 1.0, "dragging a handle sets the band frequency");
        checkNear(getParam(*e, stock::eq::m1Gain), 9.0, 0.01, "...and its gain");
        checkNear(curve.responseDb(2000.0), 9.0, 0.3, "the curve follows the band");
        curve.moveBand(0, 10.0, 99.0); // beyond the limits: clamped
        check(getParam(*e, stock::eq::lowFreq) >= 20.0 && getParam(*e, stock::eq::lowGain) <= 18.0, "dragging beyond the edge is clamped");
    }
    // Filter curve and mode controls.
    {
        auto e = make("filter");
        std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
        auto* filterEditor = dynamic_cast<stock::FilterEditor*>(editor.get());
        check(filterEditor != nullptr, "filter editor type");
        auto& curve = filterEditor->response();
        checkNear(curve.responseDb(1000.0), -3.0103, 0.05, "the curve shows -3 dB at the default cutoff");
        curve.moveHandle(4000.0, 4.0);
        checkNear(getParam(*e, stock::filter::cutoff), 4000.0, 4.0, "dragging the handle sets the cutoff");
        checkNear(getParam(*e, stock::filter::resonance), 4.0, 0.01, "...and the resonance");
        checkNear(curve.responseDb(4000.0), 20.0 * std::log10(4.0), 0.3, "the curve follows the resonance");
        filterEditor->modeBox().setSelectedId(3, juce::sendNotificationSync);
        check(static_cast<stock::FilterEffect&>(*e).settings().mode == dsp::FilterMode::bandPass, "the mode menu selects band-pass");
        filterEditor->slopeBox().setSelectedId(2, juce::sendNotificationSync);
        check(static_cast<stock::FilterEffect&>(*e).settings().steep, "the slope menu selects 24 dB/oct");
        setParam(*e, stock::filter::mode, 3.0);
        check(filterEditor->modeBox().getSelectedId() == 4, "changing the parameter (automation, undo) moves the menu");
        const auto bounds = filterEditor->modeBox().getBounds();
        check(!bounds.isEmpty() && editor->getLocalBounds().contains(bounds) && editor->getLocalBounds().contains(filterEditor->slopeBox().getBounds()),
              "mode and slope menus are laid out inside the editor");
    }
    // Saturator shape display and character menu.
    {
        auto e = make("saturator");
        std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
        auto* satEditor = dynamic_cast<stock::SaturatorEditor*>(editor.get());
        check(satEditor != nullptr, "saturator editor type");
        auto& shape = satEditor->display();
        checkNear(shape.outputFor(0.25), std::tanh(0.25 * dsp::dbToGain(6.0)), 1e-6, "the display shows the soft curve at the current drive");
        satEditor->characterBox().setSelectedId(3, juce::sendNotificationSync);
        check(static_cast<stock::SaturatorEffect&>(*e).settings().curve == dsp::SaturationCurve::hard, "the character menu selects hard");
        checkNear(shape.outputFor(0.9), 1.0, 1e-9, "...and the display follows it");
        setParam(*e, stock::saturator::character, 1.0);
        check(satEditor->characterBox().getSelectedId() == 2, "changing the parameter (automation, undo) moves the menu");
        check(editor->getLocalBounds().contains(satEditor->characterBox().getBounds()) && !satEditor->characterBox().getBounds().isEmpty(),
              "the character menu is laid out inside the editor");
    }
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

static void transientHostTests() {
    auto effect = make("transient"); auto l = noise(4096, .3, 6), r = l; const auto original = l;
    process(*effect, l, r, 37); check(l == original && r == original, "transient processor defaults are transparent");
    check(effect->getLatencySamples() == 0 && effect->getTailLengthSeconds() == 0, "transient effect has no latency or generated tail");
    auto* processor = dynamic_cast<stock::TransientEffect*>(effect.get());
    auto* parameter = effect->parameters.getParameter(stock::transient::attack);
    parameter->setValue(.875f); // Host automation does not notify APVTS listeners.
    checkNear(processor->settings().attackDb, 9, 1e-6, "transient DSP reads host-automated attack directly");
    std::unique_ptr<juce::AudioProcessorEditor> editor(effect->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::TransientEditor*>(editor.get()); check(panel != nullptr, "transient custom editor available");
    if (panel) {
        panel->refreshFromParameters(); checkNear(panel->knob(0).slider.getValue(), 9, 1e-6, "transient editor follows automation");
        panel->knob(1).slider.setValue(-6, juce::sendNotificationSync);
        checkNear(processor->settings().sustainDb, -6, 1e-6, "sustain knob changes processor parameter");
    }
}

static void flangerParameterTests() {
    auto effect = make("flanger");
    check(effect->getLatencySamples() == 0 && effect->getTailLengthSeconds() == dsp::StereoFlanger::tailSeconds, "flanger host latency and feedback tail are reported");
    auto* feedback = effect->parameters.getParameter(stock::flanger::feedback);
    checkNear(feedback->convertFrom0to1(feedback->getValueForText("-65%")), -.65, 1e-6, "flanger accepts signed feedback percentages");
}

static void convolutionHostTests() {
    auto effect = make("convolution");
    check(effect->getLatencySamples() == dsp::ConvolutionReverb::latency && effect->getTailLengthSeconds() > .3, "convolution reports FIR latency and conservative tail");
    auto* tone = effect->parameters.getParameter(stock::convolution::tone);
    checkNear(tone->convertFrom0to1(tone->getValueForText("3k")), 3000, 1, "convolution tone accepts kHz input");
    setParam(*effect, stock::convolution::mix, 0);
    juce::MemoryBlock saved; effect->getStateInformation(saved);
    auto runtime = std::make_unique<PluginRuntime>(); runtime->prepare(rate); PluginHost host(*runtime);
    std::vector<PluginRackState> racks(2); PluginRackState master;
    racks[0].effects = {stockState("convolution")}; racks[0].effects[0].stateBase64 = saved.toBase64Encoding();
    check(host.restore(racks, master, rate).isEmpty(), "convolution restores in host rack");
    check(runtime->rackLatency(runtime->racks[0]) == dsp::ConvolutionReverb::latency, "host sees convolution latency");
    runtime->begin(512, 120, true, 0);
    for (int t = 0; t < 2; ++t) { runtime->tracks[t].setSample(0, 0, .5f); runtime->tracks[t].setSample(1, 0, .5f); }
    runtime->effectsAndAlign(512);
    checkNear(runtime->tracks[0].getSample(0, 0), 0, 1e-9, "convolution dry path does not arrive early");
    checkNear(runtime->tracks[1].getSample(0, 0), 0, 1e-9, "parallel track is delayed to convolution latency");
    runtime->begin(512, 120, true, 512); runtime->effectsAndAlign(512);
    checkNear(runtime->tracks[0].getSample(0, 0), .5, 1e-7, "convolution dry impulse arrives after one partition");
    checkNear(runtime->tracks[1].getSample(0, 0), .5, 1e-7, "host compensation aligns the other track exactly");
}

static void convolutionResponseStateTests() {
    auto effect = make("convolution");
    auto& convolution = static_cast<stock::ConvolutionEffect&>(*effect);
    juce::MemoryBlock chamber;
    effect->getStateInformation(chamber);
    setParam(*effect, stock::convolution::mix, 1);
    const auto wav = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("AlienImpulse", ".wav", false);
    SessionAudioClip impulse;
    impulse.sampleRate = rate; impulse.channels = 2; impulse.frames = 2;
    impulse.left = {.5f, .25f}; impulse.right = {-.25f, .125f};
    impulse.buildWaveform();
    std::atomic<bool> cancel{false};
    juce::String error;
    check(writeClipWav(wav, impulse, cancel, error), "write stereo impulse fixture");
    auto response = decodeConvolutionWav(wav);
    check(response.error.isEmpty() && response.left.size() == 2 && response.right.size() == 2,
          "decode a short stereo WAV");
    impulse.frames = static_cast<std::size_t>(rate) + 1;
    impulse.left.resize(impulse.frames); impulse.right.resize(impulse.frames);
    impulse.buildWaveform();
    check(writeClipWav(wav, impulse, cancel, error) && decodeConvolutionWav(wav).error.isNotEmpty(),
          "reject a WAV over one second");
    check(wav.deleteFile() && decodeConvolutionWav(wav).error.isNotEmpty(), "reject a missing WAV");
    {
        juce::AudioBuffer<float> irBuf(2, 2);
        irBuf.setSample(0, 0, .5f); irBuf.setSample(0, 1, .25f);
        irBuf.setSample(1, 0, -.25f); irBuf.setSample(1, 1, .125f);
        auto writeIr = [&](const juce::File& target, juce::AudioFormat& fmt) {
            target.deleteFile();
            std::unique_ptr<juce::OutputStream> s(target.createOutputStream());
            if (!s) return false;
            auto w = fmt.createWriterFor(s, juce::AudioFormatWriterOptions().withSampleRate(rate).withNumChannels(2).withBitsPerSample(24));
            const bool ok = w && w->writeFromAudioSampleBuffer(irBuf, 0, irBuf.getNumSamples());
            w.reset();
            return ok;
        };
        juce::FlacAudioFormat flacFmt; juce::AiffAudioFormat aiffFmt;
        const auto irFlac = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienImpulse", ".flac", false);
        const auto irAiff = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienImpulse", ".aiff", false);
        const auto badIr = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienImpulse", ".txt", false);
        check(writeIr(irFlac, flacFmt) && writeIr(irAiff, aiffFmt), "write FLAC and AIFF impulse fixtures");
        const auto decFlac = decodeConvolutionWav(irFlac);
        const auto decAiff = decodeConvolutionWav(irAiff);
        check(decFlac.error.isEmpty() && decFlac.left.size() == 2 && decFlac.right.size() == 2, "decode stereo FLAC impulse response");
        check(decAiff.error.isEmpty() && decAiff.left.size() == 2 && decAiff.right.size() == 2, "decode stereo AIFF impulse response");
        badIr.replaceWithText("not audio");
        check(decodeConvolutionWav(badIr).error.isNotEmpty(), "reject non-audio impulse response extension");
        irFlac.deleteFile(); irAiff.deleteFile(); badIr.deleteFile();
    }
    check(convolution.setResponseForNextPrepare(response.rate, std::move(response.left), std::move(response.right)),
          "valid stereo impulse can be staged");
    check(!convolution.setResponseForNextPrepare(rate, {2.f}), "invalid staging preserves saved response");
    check(effect->getTailLengthSeconds() > .3, "staging does not replace the prepared chamber");

    juce::MemoryBlock custom;
    effect->getStateInformation(custom);
    SessionProjectData project, loaded;
    project.plugins[0].effects = {stockState("convolution")};
    project.plugins[0].effects[0].stateBase64 = custom.toBase64Encoding();
    if (!parseSessionProject(serializeSessionProject(project), loaded, error)) {
        check(false, "project accepts embedded convolution response");
        return;
    }
    auto runtime = std::make_unique<PluginRuntime>();
    runtime->prepare(rate);
    PluginHost host(*runtime);
    const std::vector<PluginRackState> racks{loaded.plugins[0]};
    if (host.restore(racks, loaded.masterPlugins, rate).isNotEmpty()) {
        check(false, "host restores a project with an embedded response");
        return;
    }
    auto& restored = *runtime->racks[0].effects[0].processor;
    checkNear(restored.getTailLengthSeconds(), .05 + (512 + 2) / rate, 1e-12, "host prepares the restored custom tail");
    check(restored.getLatencySamples() == dsp::ConvolutionReverb::latency, "custom response preserves host latency");
    std::vector<float> left(1024), right(1024);
    left[0] = right[0] = 1;
    process(restored, left, right);
    const double smoothing = 1 - std::exp(-2 * dsp::pi * 10000 / rate);
    checkNear(left[512], .5 * smoothing, 2e-7, "embedded left coefficient and full wet mix survive project restore");
    checkNear(right[512], -.25 * smoothing, 2e-7, "embedded right coefficient survives project restore");

    auto& restoredConvolution = static_cast<stock::ConvolutionEffect&>(restored);
    check(restoredConvolution.useChamberForNextPrepare(), "reset a custom response");
    restored.prepareToPlay(rate, 512);
    check(restored.getTailLengthSeconds() > .3 && !restoredConvolution.useChamberForNextPrepare(),
          "reset restores the chamber and repeating it is a no-op");

    auto corrupt = juce::AudioProcessor::getXmlFromBinary(custom.getData(), static_cast<int>(custom.getSize()));
    corrupt->deleteAllChildElementsWithTagName("ConvolutionResponseV1");
    corrupt->createNewChildElement("ConvolutionResponseV1")->addTextElement("AAAA");
    juce::MemoryBlock damaged;
    juce::AudioProcessor::copyXmlToBinary(*corrupt, damaged);
    for (const auto* state : {&damaged, &chamber}) {
        restored.setStateInformation(state->getData(), static_cast<int>(state->getSize()));
        restored.prepareToPlay(rate, 512);
        check(restored.getTailLengthSeconds() > .3, "malformed or legacy state prepares the chamber");
        restored.setStateInformation(custom.getData(), static_cast<int>(custom.getSize()));
        restored.prepareToPlay(rate, 512);
    }
}
static void multibandParameterTests() {
    auto effect = make("multiband");
    check(effect->getLatencySamples() == 0 && effect->getTailLengthSeconds() == dsp::MultibandCompressor::tailSeconds, "multiband reports zero latency and bounded filter tail");
    check(effect->getParameters().size() == 8, "multiband exposes eight stable controls");
    auto* release = effect->parameters.getParameter(stock::multiband::release);
    checkNear(release->convertFrom0to1(release->getValueForText("1 s")), 1000, .1, "multiband release accepts seconds");
    auto* threshold = effect->parameters.getParameter(stock::multiband::mid);
    checkNear(threshold->convertFrom0to1(threshold->getValueForText("-24 dBFS")), -24, .01, "multiband threshold accepts dBFS input");
    setParam(*effect, stock::multiband::ratio, 1);
    const auto input = noise(24000, .8); auto l = input, r = input; process(*effect, l, r);
    check(l == input && r == input, "hosted multiband ratio one is exact unity");
}
static void deesserParameterTests() {
    auto effect = make("deesser");
    check(effect->getLatencySamples() == 0 && effect->getTailLengthSeconds() == dsp::DeEsser::tailSeconds, "de-esser reports zero latency and bounded filter tail");
    auto* frequency = effect->parameters.getParameter(stock::deesser::frequency);
    checkNear(frequency->convertFrom0to1(frequency->getValueForText("6k")), 6000, .1, "de-esser frequency accepts kHz input");
}

// INTEL-01 pitch correction: a note 455 Hz (a little sharp of A4, flat of A#4) is pulled to A4 in C major and to A#4
// with every semitone allowed; silence stays silent; the delay is reported as latency.
static void pitchCorrectTests() {
    const auto frequencyOf = [](const std::vector<float>& x, double rate, std::size_t from) {
        int rises = 0; std::size_t first = 0, last = 0;
        for (std::size_t i = from + 1; i < x.size(); ++i) if (x[i - 1] < 0.0f && x[i] >= 0.0f) { if (rises == 0) first = i; last = i; ++rises; }
        return rises > 1 ? (rises - 1) * rate / static_cast<double>(last - first) : 0.0;
    };
    const double rate = 48000.0;
    const auto run = [&](ScaleType scale) {
        dsp::PitchCorrector corrector; corrector.prepare(rate);
        std::vector<float> l(static_cast<std::size_t>(1.5 * rate)), r;
        for (std::size_t i = 0; i < l.size(); ++i) l[i] = 0.4f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 455.0 * static_cast<double>(i) / rate));
        r = l;
        for (std::size_t at = 0; at < l.size(); at += 480) corrector.process(l.data() + at, r.data() + at, static_cast<int>(std::min<std::size_t>(480, l.size() - at)), {0, scale, 0.0f, 1.0f});
        return frequencyOf(l, rate, static_cast<std::size_t>(0.75 * rate));
    };
    const double major = run(ScaleType::major), chromatic = run(ScaleType::chromatic);
    checkNear(major, 440.0, 3.0, "455 Hz in C major is pulled to A4");
    checkNear(chromatic, 466.16, 3.0, "455 Hz with every semitone allowed goes to A#4");
    {
        dsp::PitchCorrector corrector; corrector.prepare(rate);
        std::vector<float> l(4800, 0.0f), r(4800, 0.0f);
        corrector.process(l.data(), r.data(), 4800, {0, ScaleType::major, 20.0f, 1.0f});
        bool silent = true; for (const float v : l) silent = silent && v == 0.0f;
        check(silent && corrector.currentRatio() == 1.0, "silence stays silent and asks for no correction");
    }
    auto e = make("pitchcorrect");
    check(e->getLatencySamples() == static_cast<int>(rate * dsp::PitchCorrector::windowSeconds) / 2, "the shifter's delay is reported as latency");
    // Source Project: the project scale (C major here) in place of the effect's own Key and Scale (chromatic here).
    const auto hosted = [&](bool project) {
        auto fx = make("pitchcorrect");
        setParam(*fx, stock::pitchcorrect::scale, 9);   // chromatic
        setParam(*fx, stock::pitchcorrect::speed, 0);
        setParam(*fx, stock::pitchcorrect::source, project ? 1.0f : 0.0f);
        std::vector<float> l(static_cast<std::size_t>(1.5 * rate)), r;
        for (std::size_t i = 0; i < l.size(); ++i) l[i] = 0.4f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 455.0 * static_cast<double>(i) / rate));
        r = l;
        process(*fx, l, r);
        return frequencyOf(l, rate, static_cast<std::size_t>(0.75 * rate));
    };
    stock::projectScaleClasses.store(static_cast<std::uint16_t>(0b101010110101));   // C major: C D E F G A B
    checkNear(hosted(true), 440.0, 3.0, "with the Project source, the project's C major pulls 455 Hz to A4");
    checkNear(hosted(false), 466.16, 3.0, "with its own chromatic scale it goes to A#4");
    stock::projectScaleClasses.store(0);
    checkNear(hosted(true), 466.16, 3.0, "with no project scale, Project falls back to the effect's own scale");
}

// ---- Looper ---------------------------------------------------------------

struct Loop {
    std::unique_ptr<stock::Effect> effect;
    stock::LooperEffect& looper;
    explicit Loop(double sampleRate = rate) : effect(make("looper", sampleRate)), looper(static_cast<stock::LooperEffect&>(*effect)) {
        setParam(*effect, stock::looper::snap, 0);
        setParam(*effect, stock::looper::dry, 0);
    }
    std::vector<float> run(int frames, float input = 0.0f) {
        std::vector<float> l(static_cast<std::size_t>(frames), input), r = l;
        process(*effect, l, r);
        return l;
    }
    void press(const char* id, float input = 0.0f) {
        setParam(*effect, id, 1); run(64, input);
        setParam(*effect, id, 0); run(64, input);
    }
    void take(int lane, int frames, float value) {
        press(stock::looper::record[static_cast<std::size_t>(lane)], value);
        run(frames - 128, value);
        press(stock::looper::record[static_cast<std::size_t>(lane)]);
    }
    juce::MemoryBlock state() { juce::MemoryBlock b; effect->getStateInformation(b); return b; }
    void restore(const juce::MemoryBlock& b) { effect->setStateInformation(b.getData(), static_cast<int>(b.getSize())); }
};

static void looperTriggerTests() {
    using State = dsp::Looper::State;
    Loop loop;
    setParam(*loop.effect, stock::looper::record[0], 1);
    loop.run(48000, 0.5f);
    check(loop.looper.engine().state(0) == State::recording, "looper: a held button presses once");
    setParam(*loop.effect, stock::looper::record[0], 0);
    loop.run(64, 0.5f);
    loop.press(stock::looper::record[0]);
    check(loop.looper.engine().state(0) == State::playing, "looper: the next press plays");
    check(loop.looper.engine().length(0) == 48064, "looper: the take is as long as it was recorded");
    checkNear(loop.run(48000)[20000], 0.5, 1.0e-4, "looper: and it plays back");
}

static void looperButtonTests() {
    Loop loop;
    std::unique_ptr<juce::AudioProcessorEditor> editor(loop.effect->createEditorAndMakeActive());
    juce::Button* record = nullptr;
    for (auto* child : editor->getChildren())
        if (child->getTitle() == "Record 1") record = dynamic_cast<juce::Button*>(child);
    check(record != nullptr, "looper: the editor has a record button for lane 1");
    if (record == nullptr) return;
    record->setState(juce::Button::buttonDown);
    check(getParam(*loop.effect, stock::looper::record[0]) == 1, "looper: holding a button holds its parameter");
    loop.run(4800, 0.5f);
    record->setState(juce::Button::buttonNormal);
    check(getParam(*loop.effect, stock::looper::record[0]) == 0, "looper: letting go releases it");
    loop.run(4800, 0.5f);
    check(loop.looper.engine().state(0) == dsp::Looper::State::recording, "looper: one click is one press");
}

static void looperReviewTests() {
    using State = dsp::Looper::State;
    {   // A footswitch tap can be over before the audio thread runs again.
        Loop loop;
        const auto tap = [&] { setParam(*loop.effect, stock::looper::record[0], 1); setParam(*loop.effect, stock::looper::record[0], 0); };
        tap(); loop.run(4800, 0.5f);
        check(loop.looper.engine().state(0) == State::recording, "looper: a tap between blocks still presses");
        tap(); tap(); loop.run(64); loop.run(64); loop.run(64); loop.run(64);
        check(loop.looper.engine().state(0) == State::overdubbing, "looper: two quick taps are two presses");
    }
    {   // Saved for the first time while being overdubbed.
        Loop loop;
        loop.take(0, 48000, 0.5f);
        loop.press(stock::looper::record[0], 0.25f);
        const auto saved = loop.state();
        Loop other;
        other.restore(saved);
        check(other.looper.engine().state(0) == State::playing, "looper: a lane being overdubbed is still saved");
        checkNear(other.run(48000)[20000], 0.5, 1.0e-3, "looper: as it was before this overdub");
    }
    {   // A cleared take must not come back.
        Loop loop;
        loop.take(0, 48000, 0.5f);
        loop.state();
        loop.press(stock::looper::clear[0]);
        loop.take(0, 24000, 0.25f);
        loop.press(stock::looper::record[0]);
        Loop other;
        other.restore(loop.state());
        check(other.looper.engine().length(0) == loop.looper.engine().length(0), "looper: the new take is the one saved");
        checkNear(other.run(20000)[10000], 0.25, 1.0e-3, "looper: not the cleared one");
    }
    {   // A rate change followed by an overdub must not mix rates in one save.
        Loop loop;
        loop.take(0, 48000, 0.5f);
        loop.state();
        loop.effect->prepareToPlay(96000.0, 512);
        loop.press(stock::looper::record[0]);
        const auto saved = loop.state();
        Loop other(96000.0);
        other.restore(saved);
        check(other.looper.engine().length(0) == loop.looper.engine().length(0), "looper: same length after a rate change and save");
        checkNear(other.run(90000)[70000], 0.5, 1.0e-3, "looper: and the whole loop is there");
    }
}

struct ChangeCounter final : juce::AudioProcessorListener {
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& d) override { if (d.nonParameterStateChanged) ++count; }
    int count{};
};

static void looperStateTests() {
    Loop source;
    ChangeCounter changes;
    source.effect->addListener(&changes);
    source.take(0, 24000, 0.25f);
    source.effect->removeListener(&changes);
    check(changes.count >= 1, "looper: a new loop tells the host the state changed");
    source.run(24000 - 128);
    source.press(stock::looper::record[0], 0.75f);
    source.run(24000 - 128, 0.75f);
    source.press(stock::looper::record[0]);          // 0.25 + 0.75 + 0.75 in places: past full scale
    source.run(24000 - 128);
    source.press(stock::looper::record[0], 0.75f);
    source.run(24000 - 128, 0.75f);
    source.press(stock::looper::record[0]);
    source.take(1, 24000, 0.125f);
    source.press(stock::looper::mute[1]);
    const auto saved = source.state();

    Loop copy;
    copy.restore(saved);
    check(copy.looper.engine().length(0) == 24000 && copy.looper.engine().length(1) == 24000, "looper: saved loops come back");
    check(copy.looper.engine().muted(1) && !copy.looper.engine().muted(0), "looper: with their mutes");
    checkNear(copy.run(24000)[10000], 1.75, 1.0e-4, "looper: and keep level past full scale");
    check(copy.state().getSize() == saved.getSize(), "looper: saving again writes the same audio");

    auto early = stock::create("looper");
    early->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    juce::MemoryBlock kept; early->getStateInformation(kept);
    check(kept.getSize() == saved.getSize(), "looper: loops loaded before prepare are not lost on save");
    early->prepareToPlay(rate, 512);
    check(static_cast<stock::LooperEffect&>(*early).engine().length(0) == 24000, "looper: and appear on prepare");

    Loop fast(96000.0);
    fast.restore(saved);
    check(fast.looper.engine().length(0) == 48000, "looper: another sample rate keeps the duration");
    source.effect->prepareToPlay(96000.0, 512);
    check(source.looper.engine().length(0) == 48000, "looper: a rate change keeps live loops");

    Loop damaged;
    damaged.take(0, 4800, 0.5f);
    juce::MemoryBlock broken(saved.getData(), saved.getSize() / 2);
    damaged.restore(broken);
    check(allFinite(damaged.run(4800)), "looper: a truncated state is survived");
    juce::MemoryBlock garbage(saved);
    for (std::size_t i = garbage.getSize() - 2000; i < garbage.getSize(); ++i) garbage[i] = static_cast<char>(i * 37);
    damaged.restore(garbage);
    check(allFinite(damaged.run(4800)), "looper: a damaged block is survived");

    Loop empty;
    const auto blank = empty.state();
    copy.restore(blank);
    check(copy.looper.engine().state(0) == dsp::Looper::State::empty, "looper: a state with no audio empties the lanes");

    Loop small;
    small.take(0, 4800, 0.5f);
    small.run(4800 - 128);
    auto wild = noise(4800, 0.9);
    auto wildRight = wild;
    setParam(*small.effect, stock::looper::record[1], 1);
    process(*small.effect, wild, wildRight);
    setParam(*small.effect, stock::looper::record[1], 0);
    small.run(64);
    small.press(stock::looper::record[1]);
    small.looper.saveBudget = 6000;
    const auto partial = small.state();
    check(partial.getSize() <= 6000 + 8192, "looper: the saved audio stays inside its budget");
    check(!small.looper.notSaved(0) && small.looper.notSaved(1), "looper: a lane that does not fit is flagged");
    Loop restored;
    restored.restore(partial);
    check(restored.looper.engine().length(0) == 4800 && restored.looper.engine().length(1) == 0, "looper: and the others are kept");

    Loop triggers;
    setParam(*triggers.effect, stock::looper::record[0], 1);
    const auto held = triggers.state();
    Loop loaded;
    loaded.restore(held);
    check(getParam(*loaded.effect, stock::looper::record[0]) == 0, "looper: buttons load released");
}

// REQ-20: the learned noise travels with the effect's state.
static void denoiseTests() {
    const auto hiss = noise(48000, 0.05, 1);
    const auto learn = [&](stock::Effect& e) {
        setParam(e, stock::denoise::learn, 1);
        auto l = hiss, r = hiss;
        process(e, l, r);
        setParam(e, stock::denoise::learn, 0);
        std::vector<float> a(512, 0.0f), b(512, 0.0f);
        process(e, a, b);
    };
    const auto level = [&](stock::Effect& e) {   // what is left of fresh hiss, once the effect has settled
        auto l = noise(48000, 0.05, 9), r = l;
        process(e, l, r);
        double sum = 0;
        for (std::size_t i = 24000; i < l.size(); ++i) sum += static_cast<double>(l[i]) * l[i];
        return std::sqrt(sum / 24000.0);
    };
    auto e = make("denoise");
    check(e->getLatencySamples() == dsp::LiveDenoiser::latency, "the denoiser reports its latency");
    const double before = level(*e);
    int told = 0;
    struct Listener final : juce::AudioProcessorListener {
        int& count; explicit Listener(int& c) : count(c) {}
        void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& d) override { count += d.nonParameterStateChanged ? 1 : 0; }
    } listener{told};
    e->addListener(&listener);
    learn(*e);
    check(told == 1, "learning tells the project once that there is something to save");
    check(level(*e) < before * 0.2, "the learned hiss is taken out");
    e->removeListener(&listener);

    juce::MemoryBlock saved;
    e->getStateInformation(saved);
    auto copy = make("denoise");
    copy->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    check(level(*copy) < before * 0.2, "a reopened project takes the same hiss out");
    juce::MemoryBlock again;
    copy->getStateInformation(again);
    check(again == saved, "saving what was opened writes the same state");

    setParam(*e, stock::denoise::learn, 1);
    juce::MemoryBlock during;
    e->getStateInformation(during);
    auto opened = make("denoise");
    opened->setStateInformation(during.getData(), static_cast<int>(during.getSize()));
    check(getParam(*opened, stock::denoise::learn) == 0.0 && level(*opened) < before * 0.2, "a state saved while learning opens with Learn off and the last noise");

    // A state with no noise clears it; a damaged noise is dropped, and the parameters still load.
    juce::MemoryBlock empty;
    make("denoise")->getStateInformation(empty);
    copy->setStateInformation(empty.getData(), static_cast<int>(empty.getSize()));
    check(level(*copy) > before * 0.9, "a state with no noise opens with none");
    for (const char* damage : {"", "AAAA", "not base64 at all"}) {
        auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
        check(xml != nullptr && xml->hasAttribute("noiseProfile"), "the noise is in the state");
        xml->setAttribute("noiseProfile", damage);
        juce::MemoryBlock bad;
        juce::AudioProcessor::copyXmlToBinary(*xml, bad);
        auto d = make("denoise");
        d->setStateInformation(bad.getData(), static_cast<int>(bad.getSize()));
        check(!static_cast<stock::DenoiseEffect&>(*d).denoiser().hasProfile() && level(*d) > before * 0.9, "a damaged noise is ignored");
    }

    // The editor says what to do next.
    auto fresh = make("denoise");
    std::unique_ptr<juce::AudioProcessorEditor> window(fresh->createEditorAndMakeActive());
    auto* editor = dynamic_cast<stock::DenoiseEditor*>(window.get());
    check(editor != nullptr, "the denoiser has its own editor");
    if (!editor) return;
    check(editor->note().startsWith("Nothing learned") && !editor->forgetButton().isEnabled(), "a new denoiser asks for the noise");
    editor->learnButton().setToggleState(true, juce::sendNotificationSync);
    check(getParam(*fresh, stock::denoise::learn) == 1.0, "Learn noise starts learning");
    editor->refreshFromParameters();
    check(editor->note().startsWith("Learning") && editor->learnButton().getButtonText() == "Stop learning", "...and the button now stops it");
    { auto l = hiss, r = hiss; process(*fresh, l, r); }
    editor->learnButton().setToggleState(false, juce::sendNotificationSync);
    { std::vector<float> l(512, 0.0f), r(512, 0.0f); process(*fresh, l, r); }
    editor->refreshFromParameters();
    check(editor->note().startsWith("The learned noise") && editor->forgetButton().isEnabled(), "...and says when it is at work");
    editor->forgetButton().onClick();
    check(!static_cast<stock::DenoiseEffect&>(*fresh).denoiser().hasProfile() && editor->note().startsWith("Nothing learned"), "Forget drops the noise");
}

// ---- The Silencers: the Compressor's skin -----------------------------------------
static void compressorLevelTests() {
    auto e = make("compressor");
    auto& comp = dynamic_cast<stock::CompressorEffect&>(*e);
    check(!comp.takeLevels().fresh, "no levels before any sound has been through the compressor");
    setParam(*e, stock::comp::threshold, -30); setParam(*e, stock::comp::ratio, 10); setParam(*e, stock::comp::knee, 0);
    setParam(*e, stock::comp::attack, 1);
    auto l = sine(1000, 0.5, 48000), r = std::vector<float>(48000, 0.0f); // the louder side counts
    process(*e, l, r);
    comp.takeLevels();                                    // drops the attack at the start
    auto l2 = sine(1000, 0.5, 4096), r2 = std::vector<float>(4096, 0.0f);
    process(*e, l2, r2, 64);                              // many short blocks between two reads
    const auto levels = comp.takeLevels();
    check(levels.fresh, "levels are fresh after a block");
    checkNear(levels.input, 0.5, 0.001, "input level is the peak of everything since the last read");
    checkNear(levels.output, peak(l2, 0, 4096), 1e-6, "output level is the peak of what the compressor sent out");
    check(levels.output > 0.0f && levels.output < levels.input * 0.6f, "a compressed signal reads lower going out than coming in");
    const auto after = comp.takeLevels();
    check(!after.fresh && after.input == 0.0f && after.output == 0.0f, "reading the levels starts the next reading from nothing");
}

// Every theme a Field Station face can appear in; High contrast never shows one.
static const std::vector<std::pair<const char*, ui::Palette>>& stationThemes() {
    static const std::vector<std::pair<const char*, ui::Palette>> themes{{"graphite", ui::graphitePalette()}, {"midnight", ui::midnightPalette()},
        {"nebula", ui::nebulaPalette()}, {"roswell", ui::roswellPalette()}, {"oled", ui::deepSpaceOledPalette()}, {"analog", ui::analog1984Palette()},
        {"outrun", ui::outrunSynthwavePalette()}, {"frost", ui::frostStudioPalette()}, {"light", ui::lightPalette()}};
    return themes;
}
static void checkStationKnobs(stock::EffectEditor& window) {
    auto* panel = &window;
    for (std::size_t k = 0; k < panel->knobCount(); ++k) {
        const auto r = panel->knob(k).getBounds();
        check(panel->getLocalBounds().contains(r) && r.getWidth() >= 40 && r.getHeight() >= 60, "a knob is inside the window and large enough");
        for (std::size_t other = 0; other < k; ++other) check(!r.intersects(panel->knob(other).getBounds()), "knobs do not overlap");
        const auto& slider = panel->knob(k).slider;
        const auto lettering = stock::station::lettering(stock::station::KnobLook::nameSize(static_cast<float>(r.getWidth()), static_cast<float>(r.getHeight() - slider.getTextBoxHeight())));
        check(juce::GlyphArrangement::getStringWidth(lettering, slider.getName().toUpperCase()) <= static_cast<float>(r.getWidth()),
              "a knob's whole name is shown: " + slider.getName().toStdString());
    }
}

static void compressorSkinTests() {
    namespace skin = stock::silencers;
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    // The window opens at full size where it fits, and shrinks to fit a smaller screen.
    checkNear(skin::scaleFor({0, 0, 1920, 1040}), 1.0, 1e-6, "full size on a 1920 x 1080 screen");
    for (const auto screen : {juce::Rectangle<int>(0, 0, 1366, 728), juce::Rectangle<int>(0, 0, 1280, 680), juce::Rectangle<int>(0, 0, 1024, 728)}) {
        const auto size = skin::sizeFor(skin::scaleFor(screen));
        check(size.x + 16 <= screen.getWidth() && size.y + 28 + 40 <= screen.getHeight(),
              "the window, its title bar and the MIDI Learn bar fit a " + std::to_string(screen.getWidth()) + " wide screen");
        check(size.x >= 700, "...without becoming tiny");
    }
    check(skin::sizeFor(skin::scaleFor({0, 0, 300, 200})).x >= 700, "a nonsense screen size cannot collapse the window");
    // The tie: one stripe per dB held back.
    check(skin::litStripes(0.0) == 0 && skin::litStripes(5.2) == 5 && skin::litStripes(60.0) == skin::stripes, "one tie stripe lights per dB held back");
    // Read-outs: rounded to the places asked for, and nothing held back is not "minus nothing".
    check(stock::station::decibels(-27.84, 0) == ui::utf8("\xe2\x80\x93" "28") && stock::station::decibels(-27.84, 1) == ui::utf8("\xe2\x80\x93" "27.8")
              && stock::station::decibels(-0.04, 1) == "0.0" && stock::station::decibels(-0.4, 0) == "0", "levels are rounded for reading");
    // The needles: quiet at the left stop, louder further right, never off the dial.
    check(skin::needleFor(0.0) == 0.0f && skin::needleFor(100.0) == 1.0f, "needles stay on the dial");
    check(skin::needleFor(0.1) < skin::needleFor(0.2) && skin::needleFor(0.2) < skin::needleFor(0.9), "a louder sound moves the needle further");

    const auto& themes = stationThemes();
    for (const auto& [name, palette] : themes) {   // High contrast never shows this face
        namespace station = stock::station;
        ui::applyPalette(palette);
        for (const auto colour : {ui::colours::warning, ui::colours::solo, ui::colours::accent, ui::colours::text})
            for (const auto behind : {station::plate(), station::screen()})
                check(ui::contrastRatio(station::readable(colour, behind), behind) >= 4.5, std::string("lettering on the panels and screens is readable: ") + name);
        check(ui::relativeLuminance(station::screen()) < 0.05, std::string("the screens stay dark: ") + name);
    }
    ui::applyPalette(ui::graphitePalette());

    auto e = make("compressor");
    setParam(*e, stock::comp::threshold, -30); setParam(*e, stock::comp::ratio, 10);
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::CompressorEditor*>(standard.get()) != nullptr, "the standard window opens unless Field Station is on");
    }
    ui::stationFaces = true;
    std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::SilencersEditor*>(editor.get());
    check(panel != nullptr, "The Silencers opens when Field Station is on");
    if (!panel) { editor.reset(); ui::stationFaces = false; juce::LookAndFeel::setDefaultLookAndFeel(nullptr); return; }
    check(panel->knobCount() == 7, "every compressor setting has a knob");
    checkStationKnobs(*panel);
    check(panel->needle(0) == 0.0f && panel->needle(1) == 0.0f && panel->litStripes() == 0, "the skin is at rest before any sound");
    for (int tick = 0; tick < 60; ++tick) {
        auto l = sine(1000, 0.5, 1600), r = l; process(*e, l, r); panel->refreshFromParameters();
    }
    checkNear(panel->needle(0), skin::needleFor(0.5), 0.02, "the left lens shows the level coming in");
    check(panel->needle(1) > 0.0f && panel->needle(1) < panel->needle(0) - 0.05f, "the right lens shows the lower level going out");
    check(panel->litStripes() >= 8, "the tie lights up while the sound is held back");
    for (int tick = 0; tick < 150; ++tick) panel->refreshFromParameters(); // audio stopped, or the effect was bypassed
    check(panel->needle(0) < 0.01f && panel->needle(1) < 0.01f && panel->litStripes() == 0, "needles and tie fall back when no sound arrives");

    // The skin follows the app theme, also while its window is open.
    const auto frame = [&] { return panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f).getPixelAt(panel->getWidth() / 4, panel->getHeight() - 12); };
    const auto graphite = frame();
    ui::applyPalette(ui::outrunSynthwavePalette());
    panel->refreshFromParameters();
    const auto outrun = frame();
    check(outrun != graphite && outrun.getRed() > outrun.getGreen() + 5, "the metal takes the new theme's tint");
    check(panel->knob(0).slider.findColour(juce::Slider::rotarySliderFillColourId) == ui::colours::warning, "the knobs take the new theme's colour");
    ui::applyPalette(ui::graphitePalette());

    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) { // pictures of every theme, for a person to look at
        setParam(*e, stock::comp::threshold, -24); setParam(*e, stock::comp::ratio, 4); setParam(*e, stock::comp::makeup, 4);
        for (const auto& [name, palette] : themes) {
            ui::applyPalette(palette);
            look.applyCurrentColours();
            panel->sendLookAndFeelChange();
            for (int tick = 0; tick < 40; ++tick) { auto l = sine(1000, 0.35, 1600), r = l; process(*e, l, r); panel->refreshFromParameters(); }
            const auto picture = panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f);
            juce::File(directory).createDirectory();
            juce::FileOutputStream out(juce::File(directory).getChildFile("silencers-" + juce::String(name) + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(picture, out);
        }
        ui::applyPalette(ui::graphitePalette());
        look.applyCurrentColours();
    }
    editor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

// What Missing Time draws is what the Echo does: when each repeat comes, how loud it is, and when it is gone.
static void missingTimeTests() {
    namespace skin = stock::missingtime;
    const auto hands = skin::handsFor(350.0, 0.4);
    check(hands.count == 6, "a hand for every repeat within one turn of the clock");
    checkNear(hands.hand[0].turn, 350.0 / 2400.0, 1e-6, "an hour on the clock is a fifth of a second");
    checkNear(hands.hand[2].turn, 3 * 350.0 / 2400.0, 1e-6, "repeats are evenly spaced");
    checkNear(hands.hand[0].level, 1.0, 1e-6, "the first repeat is at full level");
    checkNear(hands.hand[2].level, 0.16, 1e-6, "each later one is turned down by the feedback");
    check(skin::handsFor(350.0, 0.0).count == 1, "without feedback there is one repeat");
    check(skin::handsFor(2000.0, 0.95).count == 1, "the longest echo still has its hand on the clock");
    check(skin::handsFor(1.0, 0.95).count == skin::mostHands, "a very short echo does not crowd the clock");
    check(skin::handsFor(100.0, 0.1).count == 4, "a repeat too quiet to hear has no hand");
    check(skin::repeatsUntilGone(0.0) == 1 && skin::repeatsUntilGone(0.4) == 9, "repeats are counted until they are 60 dB down");
    for (const double feedback : {0.0, 0.4, 0.8})
        checkNear(skin::lostSeconds(350.0, feedback), dsp::delayTailSeconds(350.0, feedback), 1e-9, "the counter agrees with how long the effect rings on");
    check(skin::lostSeconds(2000.0, 0.95) > 100.0, "a very long echo is counted in full");
    check(skin::counter(3.15) == "03.15" && skin::counter(0.35) == "00.35" && skin::counter(99.996) == "100.0" && skin::counter(272.0) == "272.0", "the counter always has four figures");

    skin::Past past;
    past.add(0.1, 0.0f); past.add(0.1, 0.8f); past.add(0.1, 0.0f);
    check(past.heard(0.0) == 0.0f && past.heard(0.1) == 0.8f && past.heard(0.2) == 0.0f && past.heard(9.0) == 0.0f, "a sound is found again after exactly its delay");

    // The Echo itself, one short tone in: the first repeat after Time, the second quieter by Feedback.
    auto e = make("echo");
    auto& echoEffect = static_cast<stock::EchoEffect&>(*e);
    check(echoEffect.takeHeard().seconds == 0.0, "nothing heard before any sound");
    for (auto [id, value] : std::initializer_list<std::pair<const char*, float>>{{stock::echo::time, 200.0f}, {stock::echo::feedback, 0.5f}, {stock::echo::hpHz, 20.0f},
             {stock::echo::lpHz, 20000.0f}, {stock::echo::modDepth, 0.0f}, {stock::echo::spread, 0.0f}, {stock::echo::mix, 1.0f}})
        setParam(*e, id, value);
    auto l = std::vector<float>(48000, 0.0f), r = l;
    process(*e, l, r); echoEffect.takeHeard();   // the Echo's settings glide to their values when it starts
    const auto tone = sine(1000, 0.5, 960);
    std::copy(tone.begin(), tone.end(), r.begin());                                         // the louder side counts
    std::copy(tone.begin(), tone.end(), l.begin());
    process(*e, l, r);
    const auto heard = echoEffect.takeHeard();
    checkNear(heard.seconds, 1.0, 1e-6, "the editor learns how much time went by");
    checkNear(heard.peak, 0.5, 0.001, "and the level that went in, not the echo that came out");
    check(echoEffect.takeHeard().seconds == 0.0, "reading starts the next reading from nothing");
    check(peak(l, 0, 9500) < 0.001f, "no repeat before its hand");
    checkNear(peak(l, 9600, 9600 + 960), 0.5, 0.01, "the first repeat comes at the first hand, at full level");
    checkNear(peak(l, 19200, 19200 + 960), 0.25, 0.02, "the second at the second hand, turned down by the feedback");
}

static void missingTimeWindowTests() {
    namespace skin = stock::missingtime;
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto e = make("echo");
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::EchoEditor*>(standard.get()) != nullptr, "the Echo's standard window opens unless Field Station is on");
    }
    ui::stationFaces = true;
    { auto l = sine(1000, 0.5, 96000), r = l; process(*e, l, r); }                           // music was playing before the window opened
    std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::MissingTimeEditor*>(editor.get());
    check(panel != nullptr, "Missing Time opens when Field Station is on");
    if (!panel) { editor.reset(); ui::stationFaces = false; juce::LookAndFeel::setDefaultLookAndFeel(nullptr); return; }
    panel->refreshFromParameters();
    check(panel->handGlow(0) == 0.0f && panel->handGlow(1) == 0.0f && panel->handGlow(2) == 0.0f, "what played before the window opened does not light every hand at once");
    check(panel->knobCount() == static_cast<std::size_t>(e->getParameters().size()), "every Echo setting has a knob");
    checkStationKnobs(*panel);

    setParam(*e, stock::echo::time, 400); setParam(*e, stock::echo::feedback, 0.5f); setParam(*e, stock::echo::modDepth, 0);
    panel->refreshFromParameters();
    check(panel->hands() == 5, "the hands follow Time and Feedback");
    const auto tick = [&](double level) { auto l = sine(1000, level, 1600), r = l; process(*e, l, r); panel->refreshFromParameters(); };   // 1/30 s
    for (int i = 0; i < 90; ++i) tick(0.0);
    check(panel->handGlow(0) == 0.0f && panel->handGlow(1) == 0.0f, "the clock is dark in silence");
    tick(0.5); tick(0.5);
    check(panel->handGlow(0) > 0.4f && panel->handGlow(1) == 0.0f, "a sound lights the hand at twelve first");
    for (int i = 0; i < 9; ++i) tick(0.0);
    check(panel->handGlow(1) == 0.0f, "the first repeat's hand waits for its repeat");
    for (int i = 0; i < 3; ++i) tick(0.0);
    const float first = panel->handGlow(1);
    check(first > 0.4f && panel->handGlow(2) == 0.0f, "then lights as the repeat sounds");
    for (int i = 0; i < 12; ++i) tick(0.0);
    check(panel->handGlow(2) > 0.2f && panel->handGlow(2) < first, "the next lights later and less");
    for (int i = 0; i < 150; ++i) panel->refreshFromParameters();                            // audio stopped, or the effect was bypassed
    for (int hand = 0; hand <= panel->hands(); ++hand) check(panel->handGlow(hand) == 0.0f, "every hand goes dark when audio stops");

    const auto frame = [&] { return panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f).getPixelAt(panel->getWidth() / 4, panel->getHeight() - 12); };
    const auto graphite = frame();
    ui::applyPalette(ui::outrunSynthwavePalette());
    panel->refreshFromParameters();
    check(frame() != graphite, "the metal takes the new theme's tint");
    check(panel->knob(0).slider.findColour(juce::Slider::rotarySliderFillColourId) == ui::colours::solo, "the knobs take the new theme's colour");
    ui::applyPalette(ui::graphitePalette());

    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {   // pictures of every theme, for a person to look at
        setParam(*e, stock::echo::time, 350); setParam(*e, stock::echo::feedback, 0.62f);
        for (const auto& [name, palette] : stationThemes()) {
            ui::applyPalette(palette);
            look.applyCurrentColours();
            panel->sendLookAndFeelChange();
            for (int i = 0; i < 90; ++i) tick(i % 21 < 3 ? 0.5 : 0.0);
            const auto picture = panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f);
            juce::File(directory).createDirectory();
            juce::FileOutputStream out(juce::File(directory).getChildFile("missingtime-" + juce::String(name) + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(picture, out);
        }
        ui::applyPalette(ui::graphitePalette());
        look.applyCurrentColours();
    }
    editor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

// 6EQUJ5 marks one thing: the band that boosts most.
static void sixEquj5Tests() {
    namespace skin = stock::sixequj5;
    dsp::ParametricEq::Settings s;
    s.band = {{{100, 0, 0.7071}, {400, 0, 1}, {3000, 0, 1}, {8000, 0, 0.7071}}};
    check(skin::signalIn(s).band < 0, "a flat EQ has no signal");
    s.band[1].gainDb = -9; s.band[2].gainDb = 0.04;
    check(skin::signalIn(s).band < 0, "a cut is not a signal, nor is a boost that reads 0.0 dB");
    s.band[0].gainDb = 3; s.band[2].gainDb = 8.5; s.band[3].gainDb = 4;
    const auto signal = skin::signalIn(s);
    check(signal.band == 2 && signal.hz == 3000.0 && signal.db == 8.5, "the signal is the band with the biggest boost");
    s.band[0].gainDb = 8.5;
    check(skin::signalIn(s).band == 0, "of two equal boosts the lower band is marked");
    check(skin::strengthFor(0.1) > 0.2f && skin::strengthFor(3) < skin::strengthFor(9) && skin::strengthFor(18) <= 1.0f, "a bigger boost glows brighter");

    // The pen loop hangs under its handle and never leaves the screen, whatever the band and window size.
    for (const float scale : {0.6f, 1.0f}) {
        const auto glass = skin::glass * scale, plot = skin::plot * scale;
        for (const double hz : {20.0, 1000.0, 20000.0})
            for (const double db : {0.1, 6.0, 18.0}) {
                const juce::Point<float> handle(plot.getX() + stock::eqmap::frequencyToX(hz, plot.getWidth()), plot.getY() + stock::eqmap::gainToY(db, plot.getHeight()));
                const auto loop = skin::loopFor(plot, handle, scale);
                check(glass.contains(skin::penLoop(loop).getBounds().expanded(1.5f * scale)), "the loop stays on the screen");
                check(loop.getY() > handle.y + 12.0f * scale && std::abs(loop.getCentreX() - handle.x) < 0.01f, "the loop hangs under its handle");
                check(skin::letterPitch(loop, scale) >= 10.0f, "the six characters have room");
            }
        for (std::size_t i = 0; i < skin::topWords.size(); ++i)
            check(juce::GlyphArrangement::getStringWidth(stock::station::lettering(skin::topWordSize * scale), skin::topWords[i]) <= skin::topWordAreas[i].getWidth() * scale,
                  std::string("the read-out's words are shown whole: ") + skin::topWords[i]);
    }
    for (const auto& [name, palette] : stationThemes()) {
        ui::applyPalette(palette);
        for (int b = 0; b < 4; ++b) {
            check(ui::contrastRatio(skin::light(b), stock::station::screen()) >= 4.5, std::string("a band's light is readable on the screen: ") + name);
            for (int other = 0; other < b; ++other) check(skin::bandColour(b) != skin::bandColour(other), std::string("each band has its own colour: ") + name);
        }
    }
    ui::applyPalette(ui::graphitePalette());
}

static juce::MouseEvent mouseAt(juce::Component& target, juce::Point<float> position, juce::Point<float> down, int clicks = 1) {
    return {juce::Desktop::getInstance().getMainMouseSource(), position, juce::ModifierKeys::leftButtonModifier, juce::MouseInputSource::defaultPressure,
            juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
            &target, &target, juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), clicks, position != down};
}

static void sixEquj5WindowTests() {
    namespace skin = stock::sixequj5;
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto e = make("eq");
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::EqEditor*>(standard.get()) != nullptr, "the EQ's standard window opens unless Field Station is on");
    }
    ui::stationFaces = true;
    std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::SixEquj5Editor*>(editor.get());
    check(panel != nullptr, "6EQUJ5 opens when Field Station is on");
    if (!panel) { editor.reset(); ui::stationFaces = false; juce::LookAndFeel::setDefaultLookAndFeel(nullptr); return; }
    check(panel->knobCount() == static_cast<std::size_t>(e->getParameters().size()) && panel->knobCount() == 11, "every EQ setting has a knob");
    auto& curve = panel->response();
    const auto drag = [&](juce::Point<float> from, juce::Point<float> to) {
        curve.mouseDown(mouseAt(curve, from, from));
        curve.mouseDrag(mouseAt(curve, to, from));
        curve.mouseUp(mouseAt(curve, to, from));
        panel->refreshFromParameters();
    };
    // The handles work the same at the largest and the smallest size.
    for (const float scale : {1.0f, 0.6f}) {
        const std::string size = scale < 1.0f ? " (smallest window)" : "";
        const auto wanted = stock::station::Board::sizeFor(scale);
        panel->setSize(wanted.x, wanted.y);
        checkStationKnobs(*panel);
        check(!panel->getLocalBounds().isEmpty() && panel->getLocalBounds().contains(curve.getBounds()), "the curve is inside the window" + size);
        for (std::size_t k = 0; k < panel->knobCount(); ++k) check(!panel->knob(k).getBounds().intersects(curve.getBounds()), "no knob covers the curve" + size);
        for (const char* id : {stock::eq::lowGain, stock::eq::m1Gain, stock::eq::m2Gain, stock::eq::highGain}) setParam(*e, id, 0);
        setParam(*e, stock::eq::m1Freq, 400); setParam(*e, stock::eq::m1Q, 1);
        panel->refreshFromParameters();
        checkNear(curve.responseDb(1000.0), 0.0, 1e-9, "a flat EQ draws a flat curve" + size);
        check(panel->signal().band < 0, "and nothing is circled" + size);

        const auto area = curve.plot();
        const juce::Point<float> target(area.getX() + stock::eqmap::frequencyToX(2000.0, area.getWidth()), area.getY() + stock::eqmap::gainToY(9.0, area.getHeight()));
        drag(curve.handlePosition(1), target);
        checkNear(getParam(*e, stock::eq::m1Freq), 2000.0, 2.0, "dragging a handle sets the band's frequency" + size);
        checkNear(getParam(*e, stock::eq::m1Gain), 9.0, 0.02, "...and its gain" + size);
        checkNear(curve.handlePosition(1).getDistanceFrom(target), 0.0, 0.1, "the handle stays under the pointer" + size);
        check(panel->signal().band == 1, "6EQUJ5 moves to the band that boosts most" + size);
        setParam(*e, stock::eq::highGain, 12); panel->refreshFromParameters();
        check(panel->signal().band == 3, "...and on to a bigger boost, also when a knob or automation made it" + size);

        const double before = getParam(*e, stock::eq::m1Q);
        curve.mouseWheelMove(mouseAt(curve, target, target), {0.0f, 0.5f, false, false, false});
        check(getParam(*e, stock::eq::m1Q) > before + 0.05, "the wheel over a handle changes the band's Q" + size);
        const auto high = curve.handlePosition(3);
        curve.mouseDoubleClick(mouseAt(curve, high, high, 2));
        checkNear(getParam(*e, stock::eq::highGain), 0.0, 0.01, "double-clicking a handle flattens the band" + size);
        panel->refreshFromParameters();
        check(panel->signal().band == 1, "and 6EQUJ5 goes back" + size);
        const auto empty = juce::Point<float>(area.getX() + 4.0f, area.getBottom() - 4.0f);
        drag(empty, area.getCentre());
        checkNear(getParam(*e, stock::eq::m1Freq), 2000.0, 2.0, "dragging an empty part of the screen moves nothing" + size);
    }
    panel->setSize(1200, 720);

    // The curve is what the EQ does to a sound.
    setParam(*e, stock::eq::m1Q, 1); setParam(*e, stock::eq::lowGain, -6); setParam(*e, stock::eq::highGain, 5);
    for (const double hz : {60.0, 2000.0, 12000.0}) {
        auto l = sine(hz, 0.05, 48000), r = l;
        process(*e, l, r);
        checkNear(20.0 * std::log10(peak(l, 24000, 48000) / 0.05), curve.responseDb(hz), 0.15, "the curve shows the change in level the EQ makes at " + std::to_string(static_cast<int>(hz)) + " Hz");
    }

    // The colours follow the theme, also while the window is open.
    const auto ring = [&](std::size_t k) { return panel->knob(k).slider.findColour(juce::Slider::rotarySliderFillColourId); };
    const auto frame = [&] { return panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f).getPixelAt(panel->getWidth() / 4, panel->getHeight() - 12); };
    const auto graphite = frame();
    ui::applyPalette(ui::outrunSynthwavePalette());
    panel->refreshFromParameters();
    check(frame() != graphite, "the metal takes the new theme's tint");
    check(ring(0) == skin::bandColour(0) && ring(1) == skin::bandColour(0) && ring(2) == skin::bandColour(1) && ring(4) == skin::bandColour(1) && ring(5) == skin::bandColour(2)
              && ring(7) == skin::bandColour(2) && ring(8) == skin::bandColour(3) && ring(9) == skin::bandColour(3), "each band's knobs take its colour in the new theme");
    ui::applyPalette(ui::graphitePalette());
    panel->refreshFromParameters();

    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {   // pictures of every theme, for a person to look at
        juce::File(directory).createDirectory();
        const auto save = [&](const juce::String& name) {
            panel->refreshFromParameters();
            juce::FileOutputStream out(juce::File(directory).getChildFile("6equj5-" + name + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f), out);
        };
        const auto set = [&](std::initializer_list<std::pair<const char*, float>> values) { for (auto [id, value] : values) setParam(*e, id, value); };
        set({{stock::eq::lowFreq, 95.0f}, {stock::eq::lowGain, 3.5f}, {stock::eq::m1Freq, 340.0f}, {stock::eq::m1Gain, -5.0f}, {stock::eq::m1Q, 0.9f}, {stock::eq::m2Freq, 2400.0f},
             {stock::eq::m2Gain, 8.5f}, {stock::eq::m2Q, 1.8f}, {stock::eq::highFreq, 9000.0f}, {stock::eq::highGain, 4.0f}, {stock::eq::output, -2.0f}});
        for (const auto& [name, palette] : stationThemes()) {
            ui::applyPalette(palette);
            look.applyCurrentColours();
            panel->sendLookAndFeelChange();
            save(name);
        }
        ui::applyPalette(ui::graphitePalette());
        look.applyCurrentColours();
        panel->sendLookAndFeelChange();
        panel->refreshFromParameters();
        const auto held = curve.handlePosition(1);
        curve.mouseDown(mouseAt(curve, held, held)); save("dragging"); curve.mouseUp(mouseAt(curve, held, held));
        set({{stock::eq::highFreq, 20000.0f}, {stock::eq::highGain, 18.0f}}); save("edge");
        panel->setSize(720, 432); set({{stock::eq::highGain, 0.0f}, {stock::eq::m2Gain, 1.0f}, {stock::eq::lowGain, 0.0f}}); save("small");
        panel->setSize(1200, 720); set({{stock::eq::m1Gain, 0.0f}, {stock::eq::m2Gain, 0.0f}}); save("flat");
    }
    editor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

// Hollow Moon's picture is the Reverb's own behaviour: how the sound dies away, when it starts, and how big the room is.
static void hollowMoonTests() {
    namespace skin = stock::hollowmoon;
    // A click through the Reverb itself, measured against what the window draws.
    struct Case { double size, damping, preDelay; };
    for (const auto& c : {Case{0.0, 1.0, 0.0}, Case{0.5, 0.5, 10.0}, Case{0.72, 0.35, 100.0}, Case{0.8, 0.0, 24.0}, Case{1.0, 1.0, 10.0}, Case{1.0, 0.0, 0.0}}) {
        const std::string name = " (size " + std::to_string(c.size) + ", damping " + std::to_string(c.damping) + ", pre-delay " + std::to_string(c.preDelay) + ")";
        const skin::Decay decay(c.size, c.damping, c.preDelay);
        auto e = make("reverb");
        setParam(*e, stock::reverb::mix, 1); setParam(*e, stock::reverb::size, c.size); setParam(*e, stock::reverb::damping, c.damping); setParam(*e, stock::reverb::preDelay, c.preDelay);
        std::vector<float> l(48000 * 16, 0.0f), r = l;
        l[0] = r[0] = 1.0f;
        process(*e, l, r);
        const auto first = std::find_if(l.begin(), l.end(), [](float v) { return std::abs(v) > 1.0e-6f; }) - l.begin();
        checkNear(decay.begins(), static_cast<double>(first) / rate, 0.001, "the trace starts when the reverb does" + name);
        // Level over 50 ms, every 10 ms.
        std::vector<double> level;
        for (std::size_t from = 0; from + 2400 <= l.size(); from += 480) {
            double sum = 0;
            for (std::size_t i = from; i < from + 2400; ++i) sum += static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i];
            level.push_back(sum);
        }
        const double loudest = *std::max_element(level.begin(), level.end());
        const auto heardDb = [&](double seconds) { return 10.0 * std::log10(level[static_cast<std::size_t>(std::max(0.0, seconds - 0.025) * 100.0 + 0.5)] / loudest + 1.0e-30); };
        double gone = 0;
        for (std::size_t i = 0; i < level.size(); ++i) if (level[i] > loudest * 1.0e-6) gone = static_cast<double>(i) * 0.01 + 0.025;
        checkNear(decay.ringsFor() / gone, 1.0, 0.06, "the time shown is when the sound is 60 dB down" + name);
        for (const double part : {0.25, 0.5, 0.75}) {
            const double at = decay.begins() + part * (decay.ringsFor() - decay.begins());
            checkNear(decay.levelDb(at), heardDb(at), 3.5, "the trace is as high as the reverb is loud, " + std::to_string(part) + " of the way" + name);
        }
        checkNear(decay.levelDb(decay.ringsFor()), -60.0, 0.1, "the trace ends 60 dB down" + name);
        check(decay.levelDb(decay.begins() * 0.9) < -100.0, "nothing is drawn before the reverb starts" + name);
    }
    check(skin::Decay(0.9, 0.5, 0).ringsFor() > skin::Decay(0.4, 0.5, 0).ringsFor() && skin::Decay(0.5, 0.0, 0).ringsFor() > skin::Decay(0.5, 1.0, 0).ringsFor(),
          "a bigger room rings for longer, a damped one for less");
    check(skin::seconds(0.734) == "0.73 s" && skin::seconds(1.16) == "1.2 s" && skin::seconds(0.997) == "1.0 s" && skin::seconds(11.53) == "11.5 s", "times are short to read");
    for (const double time : {0.4, 0.95, 1.2, 4.0, 11.8}) {
        const auto axis = skin::axisFor(time);
        check(axis.span >= time && axis.span <= 2.6 * time + 0.01, "the trace fills a good part of its screen");
        check(axis.span / axis.step >= 3.0 && axis.span / axis.step <= 8.01, "with a readable number of times under it");
    }

    // The hollow is Size: the wall moves out as it grows, and a point on the wall gives the size back.
    check(skin::reachFor(0.0) > 0.2f && skin::reachFor(1.0) < 1.0f && skin::reachFor(0.4) < skin::reachFor(0.6), "the hollow grows with Size and stays inside the moon");
    for (const double size : {0.0, 0.25, 0.72, 1.0}) {
        checkNear(skin::sizeFor(skin::gauge(skin::handleFor(size))), size, 1e-5, "the handle is on the wall");
        checkNear(skin::sizeFor(skin::gauge(skin::moon.translated(-skin::cut * skin::radius * skin::reachFor(size), 0.0f))), size, 1e-5, "and so is the far side");
        const auto hollow = skin::hollowPath(skin::reachFor(size)).getBounds();
        check(skin::display.reduced(8.0f).contains(hollow) && std::abs(hollow.getHeight() - 2.0f * skin::radius * skin::reachFor(size)) < 0.5f, "the hollow is drawn to its size");
        check(hollow.contains(skin::lightFor(size)), "the light hangs inside the hollow");
    }
    check(skin::sizeFor(0.0f) == 0.0 && skin::sizeFor(5.0f) == 1.0, "pulling too far stops at the ends");

    // The city's windows are Mix, the width of the rings is Width.
    check(skin::litWindows(0.0) == 0 && skin::litWindows(1.0) == skin::windowCount && skin::litWindows(0.5) == skin::windowCount / 2 && skin::litWindows(0.01) == 1, "the windows lit are the Mix");
    check(skin::ringWidth(1.0) == 1.0f && skin::ringWidth(0.0) < 0.5f && skin::ringWidth(0.0) > 0.1f, "the rings are as wide as Width");

    for (const float scale : {0.6f, 1.0f}) {
        const auto width = [&](const char* text, float size, bool bold = false) { return juce::GlyphArrangement::getStringWidth(stock::station::lettering(size * scale, bold), text); };
        for (std::size_t i = 0; i < skin::readoutWords.size(); ++i)
            check(width(skin::readoutWords[i], skin::readoutWordSize) <= skin::readoutWordAreas[i].getWidth() * scale, std::string("the read-out's words are shown whole: ") + skin::readoutWords[i]);
        check(width(skin::hint[0], skin::hintSize, true) <= skin::hintArea.getWidth() * scale && width(skin::hint[1], skin::hintSize) <= skin::hintArea.getWidth() * scale, "the hint is shown whole");
    }
    for (const auto& [name, palette] : stationThemes()) {
        ui::applyPalette(palette);
        check(ui::contrastRatio(skin::light(), stock::station::screen()) >= 4.5, std::string("the moonlight is readable on the screen: ") + name);
        check(ui::contrastRatio(skin::moonlight(), stock::station::plate()) >= 4.5, std::string("...and clear against the metal: ") + name);
        for (const auto other : {ui::colours::accent, ui::colours::warning}) check(skin::moonlight() != other, std::string("the moonlight is its own colour: ") + name);
    }
    ui::applyPalette(ui::graphitePalette());
}

static void hollowMoonWindowTests() {
    namespace skin = stock::hollowmoon;
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto e = make("reverb");
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::ReverbEditor*>(standard.get()) != nullptr, "the Reverb's standard window opens unless Field Station is on");
    }
    ui::stationFaces = true;
    std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::HollowMoonEditor*>(editor.get());
    check(panel != nullptr, "Hollow Moon opens when Field Station is on");
    if (!panel) { editor.reset(); ui::stationFaces = false; juce::LookAndFeel::setDefaultLookAndFeel(nullptr); return; }
    check(panel->knobCount() == static_cast<std::size_t>(e->getParameters().size()) && panel->knobCount() == 5, "every Reverb setting has a knob");
    auto& hollow = panel->hollow();
    const auto size = [&] { return getParam(*e, stock::reverb::size); };
    for (const float scale : {1.0f, 0.6f}) {
        const std::string which = scale < 1.0f ? " (smallest window)" : "";
        const auto wanted = stock::station::Board::sizeFor(scale);
        panel->setSize(wanted.x, wanted.y);
        checkStationKnobs(*panel);
        check(!hollow.getBounds().isEmpty() && panel->getLocalBounds().contains(hollow.getBounds()), "the moon is inside the window" + which);
        for (std::size_t k = 0; k < panel->knobCount(); ++k) check(!panel->knob(k).getBounds().intersects(hollow.getBounds()), "no knob covers the moon" + which);
        const auto at = [&](juce::Point<float> onBoard) { return onBoard * scale - hollow.getPosition().toFloat(); };
        const auto drag = [&](juce::Point<float> from, juce::Point<float> to) {
            hollow.mouseDown(mouseAt(hollow, at(from), at(from)));
            hollow.mouseDrag(mouseAt(hollow, at(to), at(from)));
            hollow.mouseUp(mouseAt(hollow, at(to), at(from)));
            panel->refreshFromParameters();
        };
        setParam(*e, stock::reverb::size, 0.3f); panel->refreshFromParameters();
        drag(skin::handleFor(0.3), skin::handleFor(0.8));
        checkNear(size(), 0.8, 0.01, "dragging the wall changes Size" + which);
        checkNear(panel->knob(0).slider.getValue(), size(), 1e-4, "and the Size knob follows" + which);
        const auto left = [&](double s) { return skin::moon.translated(-skin::cut * skin::radius * skin::reachFor(s), 0.0f); };
        drag(left(0.8), left(0.5));
        checkNear(size(), 0.5, 0.01, "the wall can be taken anywhere" + which);
        drag(skin::handleFor(0.5), skin::handleFor(0.5).translated(900.0f, -400.0f));
        checkNear(size(), 1.0, 1e-4, "pulling it past the moon stops at the biggest room" + which);
        setParam(*e, stock::reverb::size, 0.5f); panel->refreshFromParameters();
        drag(skin::lightFor(0.5), skin::handleFor(0.9));
        checkNear(size(), 0.5, 1e-4, "dragging anything but the wall moves nothing" + which);
        const auto slow = skin::handleFor(0.5).translated(4.0f, -3.0f);
        drag(slow, slow);
        checkNear(size(), 0.5, 1e-4, "a click near the wall does not make it jump" + which);
        setParam(*e, stock::reverb::size, 0.9f); panel->refreshFromParameters();
        hollow.mouseDoubleClick(mouseAt(hollow, at(skin::handleFor(0.9)), at(skin::handleFor(0.9)), 2));
        checkNear(size(), 0.5, 1e-4, "double-clicking the wall puts Size back" + which);
    }
    panel->setSize(1200, 720);

    // The picture follows every control, also when automation moves it.
    const auto shot = [&] { panel->refreshFromParameters(); return panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f); };
    const auto differs = [](const juce::Image& a, const juce::Image& b, juce::Rectangle<float> part) {
        const auto r = part.toNearestInt();
        for (int y = r.getY(); y < r.getBottom(); ++y) for (int x = r.getX(); x < r.getRight(); ++x) if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return true;
        return false;
    };
    for (auto [id, value, part, name] : std::initializer_list<std::tuple<const char*, float, juce::Rectangle<float>, const char*>>{
             {stock::reverb::size, 0.8f, skin::display, "Size"}, {stock::reverb::damping, 0.0f, skin::trace, "Damping"}, {stock::reverb::width, 0.2f, skin::display, "Width"},
             {stock::reverb::preDelay, 90.0f, skin::trace, "Pre-delay"}, {stock::reverb::mix, 0.9f, skin::display, "Mix"}}) {
        const auto before = shot();
        setParam(*e, id, value);
        check(differs(before, shot(), part), std::string("the picture follows ") + name);
    }
    checkNear(panel->ringsFor(), skin::Decay(0.8, 0.0, 90.0).ringsFor(), 1e-6, "the time shown is for the current settings");

    const auto frame = [&] { return panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f).getPixelAt(panel->getWidth() / 4, panel->getHeight() - 12); };
    const auto graphite = frame();
    ui::applyPalette(ui::outrunSynthwavePalette());
    panel->refreshFromParameters();
    check(frame() != graphite, "the metal takes the new theme's tint");
    check(panel->knob(0).slider.findColour(juce::Slider::rotarySliderFillColourId) == skin::moonlight(), "the knobs take the new theme's colour");
    ui::applyPalette(ui::graphitePalette());
    panel->refreshFromParameters();

    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {   // pictures of every theme, for a person to look at
        juce::File(directory).createDirectory();
        const auto save = [&](const juce::String& name) {
            panel->refreshFromParameters();
            juce::FileOutputStream out(juce::File(directory).getChildFile("hollowmoon-" + name + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f), out);
        };
        const auto set = [&](float room, float damping, float width, float preDelay, float mix) {
            setParam(*e, stock::reverb::size, room); setParam(*e, stock::reverb::damping, damping); setParam(*e, stock::reverb::width, width);
            setParam(*e, stock::reverb::preDelay, preDelay); setParam(*e, stock::reverb::mix, mix);
        };
        set(0.72f, 0.35f, 0.9f, 24.0f, 0.28f);
        for (const auto& [name, palette] : stationThemes()) {
            ui::applyPalette(palette);
            look.applyCurrentColours();
            panel->sendLookAndFeelChange();
            save(name);
        }
        ui::applyPalette(ui::graphitePalette());
        look.applyCurrentColours();
        panel->sendLookAndFeelChange();
        set(1.0f, 0.0f, 1.0f, 100.0f, 1.0f); save("biggest");
        set(0.0f, 1.0f, 0.0f, 0.0f, 0.0f); save("smallest");
        panel->setSize(720, 432); set(0.5f, 0.5f, 1.0f, 10.0f, 0.25f); save("small");
    }
    editor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

// Blurry Evidence is crushed the way the Bit Crusher crushes sound: the same steps, the same holds and the same Mix.
static void blurryEvidenceTests() {
    namespace skin = stock::blurryevidence;
    const auto crusher = [](const skin::Settings& s, double sampleRate = rate) {
        auto e = make("bitcrusher", sampleRate);
        setParam(*e, stock::crusher::bits, s.bits); setParam(*e, stock::crusher::reduction, s.reduction); setParam(*e, stock::crusher::mix, s.mix);
        return e;
    };
    const std::vector<skin::Settings> cases{{12, 1, 0}, {4, 1, 1}, {4, 12, 0.9}, {6, 7, 0.35}, {5, 32, 1}, {24, 1, 1}, {24, 3, 0.5}, {4.4, 11.6, 1}};
    const auto named = [](const skin::Settings& s) { return " (" + std::to_string(s.bits) + " bits, reduction " + std::to_string(s.reduction) + ", mix " + std::to_string(s.mix) + ")"; };

    // The wave on the small screen is the effect's own sound.
    for (const auto& s : cases) {
        const skin::Wave wave(s);
        std::vector<float> l(wave.in.begin(), wave.in.end()), r = l;
        process(*crusher(s), l, r);
        double worst = 0;
        for (std::size_t i = 0; i < l.size(); ++i) worst = std::max(worst, static_cast<double>(std::abs(l[i] - wave.out[i])));
        checkNear(worst, 0.0, 1e-6, "the wave drawn is what the Bit Crusher makes of the test tone" + named(s));
        checkNear(peak({wave.in.begin(), wave.in.end()}, 0, skin::Wave::samples), 0.9, 0.01, "the test tone is a loud one");
    }
    { const skin::Wave wave({12, 1, 0}); check(wave.in == wave.out, "a new Bit Crusher leaves the test tone as it is"); }

    // The photo: a row of its dots played through the effect comes out as the row that is shown.
    const auto clear = skin::takePhoto(704, 518);
    check(clear.width == 704 && clear.height == 518 && clear.dots.size() == 704u * 518u, "the photo has the size asked for");
    check(std::all_of(clear.dots.begin(), clear.dots.end(), [](float v) { return v >= 0.0f && v <= 1.0f; }), "every dot is between black and white");
    for (const auto& s : cases) {
        const auto shown = skin::crush(clear, s);
        const int hold = juce::roundToInt(s.reduction);
        double worst = 0;
        for (const int from : {0, 160, 352}) {
            const int y = from - from % hold;   // the first row of a block; the rows under it repeat it
            std::vector<float> l(704);
            for (int x = 0; x < 704; ++x) l[static_cast<std::size_t>(x)] = 2.0f * clear.at(x, y) - 1.0f;
            auto r = l;
            process(*crusher(s), l, r);
            for (int x = 0; x < 704; ++x) worst = std::max(worst, std::abs(0.5 * (l[static_cast<std::size_t>(x)] + 1.0) - shown.at(x, y)));
        }
        checkNear(worst, 0.0, 1e-5, "the photo is crushed as the sound is" + named(s));
    }
    check(skin::crush(clear, {4, 32, 0}).dots == clear.dots, "at Mix 0 the photo is the clear one, whatever the other two say");
    const auto shades = [&](double bits) { const auto shown = skin::crush(clear, {bits, 1, 1}); return std::set<float>(shown.dots.begin(), shown.dots.end()).size(); };
    check(shades(4) <= 16 && shades(4) >= 12 && shades(5) <= 32 && shades(5) > shades(4) && shades(6) > shades(5), "fewer bits, fewer shades");
    {
        const auto shown = skin::crush(clear, {4, 1, 1});
        int flat = 0;
        for (int y = 0; y < 518; ++y) for (int x = 1; x < 704; ++x) flat += shown.at(x, y) == shown.at(x - 1, y);
        check(flat > 518 * 703 * 3 / 4, "the film's grain does not hide the missing shades (" + std::to_string(flat * 100 / (518 * 703)) + " % flat)");
    }
    {
        const auto shown = skin::crush(clear, {8, 32, 1});
        bool whole = true;
        for (int y = 0; y < 518; ++y) for (int x = 0; x < 704; ++x) whole = whole && shown.at(x, y) == shown.at(x - x % 32, y - y % 32);
        check(whole, "a block is one shade, as many dots wide and high as Reduction");
    }
    // Other window sizes and sharper displays show the same picture: the blocks stay the same part of it.
    for (const auto& [w, h] : std::initializer_list<std::pair<int, int>>{{422, 311}, {1056, 777}, {1408, 1036}}) {
        const auto photo = skin::takePhoto(w, h);
        check(skin::crush(photo, {24, 1, 1}).width == w && skin::crush(photo, {4, 9, 0}).dots == photo.dots, "a photo of any size can be clear");
        const auto shown = skin::crush(photo, {24, 32, 1});
        std::set<float> across;
        int changes = 0;
        for (int x = 1; x < w; ++x) changes += shown.at(x, h / 2) != shown.at(x - 1, h / 2);
        check(changes <= 21 && changes >= 15, "22 blocks across at the longest hold, at any size");
        double sum = 0, reference = 0;
        for (const float v : photo.dots) sum += v;
        for (const float v : clear.dots) reference += v;
        checkNear(sum / static_cast<double>(photo.dots.size()), reference / static_cast<double>(clear.dots.size()), 0.01, "the picture is the same at any size");
    }

    // The figures: how many levels there are, and how many samples a second are kept.
    for (const int bits : {4, 8, 12}) {
        std::vector<float> l(1u << 18), r;
        for (std::size_t i = 0; i < l.size(); ++i) l[i] = static_cast<float>(2.0 * static_cast<double>(i) / static_cast<double>(l.size() - 1) - 1.0);
        r = l;
        process(*crusher({static_cast<double>(bits), 1, 1}), l, r);
        check(static_cast<int>(std::set<float>(l.begin(), l.end()).size()) == skin::levels(bits), "the levels shown are the levels the sound can have");
    }
    check(skin::levelText(4) == "16" && skin::levelText(12) == "4,096" && skin::levelText(16) == "65,536" && skin::levelText(17) == "131,072" && skin::levelText(20) == "1.05 M" && skin::levelText(24) == "16.8 M",
          "a big number is short to read");
    for (const double sampleRate : {44100.0, 48000.0, 96000.0})
        for (const int hold : {1, 7, 32}) {
            auto l = noise(static_cast<int>(sampleRate), 0.9), r = l;
            process(*crusher({24, static_cast<double>(hold), 1}, sampleRate), l, r);
            int kept = 1;
            for (std::size_t i = 1; i < l.size(); ++i) kept += l[i] != l[i - 1];
            checkNear(skin::keptPerSecond(sampleRate, hold), kept, 2.0, "the samples kept a second are counted right");
        }
    check(skin::keptText(48000, 12) == "4,000 samples/s" && skin::keptText(44100, 32) == "1,378 samples/s" && skin::keptText(0, 12) == "1 in 12 samples", "before the sound is running there is no rate to work it out from");

    for (const float scale : {0.6f, 1.0f}) {
        const auto width = [&](const juce::String& text, float size, bool bold = false, float spacing = 0.08f) { return juce::GlyphArrangement::getStringWidth(stock::station::lettering(size * scale, bold, spacing), text); };
        for (int bits = 4; bits <= 24; ++bits)
            check(width(skin::levelText(bits), skin::levelSize, true, 0.0f) <= skin::levelArea.getWidth() * scale, "the number of levels is shown whole");
        check(width("LEVELS", skin::wordSize) <= skin::levelWordArea.getWidth() * scale, "...and its name");
        for (const auto* line : skin::hint) check(width(line, skin::hintSize, false, 0.02f) <= skin::hintArea.getWidth() * scale, std::string("the hint is shown whole: ") + line);
        check(width(skin::exhibit, skin::wordSize) <= (skin::exhibitTag.getWidth() - 16.0f) * scale, "the exhibit's number is shown whole");
        check(width(skin::witness[0], skin::captionSize, false, 0.02f) + skin::nameWidth * scale + width(skin::witness[1], skin::captionSize, false, 0.02f) <= (skin::captionTag.getWidth() - 28.0f) * scale, "the witness is quoted in full");
        check(width(skin::note.toUpperCase(), 18.0f, false, 0.1f) + 12.0f * scale + width("192,000 samples/s", 19.0f, true, 0.02f) <= 410.0f * scale, "the line at the foot is shown whole");
    }
    for (const auto& [name, palette] : stationThemes()) {
        ui::applyPalette(palette);
        check(ui::contrastRatio(skin::light(), stock::station::screen()) >= 4.5, std::string("the wave is clear on its screen: ") + name);
        check(ui::contrastRatio(skin::ink(), stock::station::screen()) >= 10.0, std::string("the tags are easy to read: ") + name);
        check(ui::contrastRatio(skin::lamp(), stock::station::plate()) >= 4.5, std::string("...and the lamp's colour on the metal: ") + name);
        bool brighter = true;
        for (int i = 1; i <= 16; ++i) brighter = brighter && ui::relativeLuminance(skin::tint(static_cast<float>(i) / 16.0f)) > ui::relativeLuminance(skin::tint(static_cast<float>(i - 1) / 16.0f)) + 0.001;
        check(brighter, std::string("sixteen shades can be told apart: ") + name);
    }
    ui::applyPalette(ui::graphitePalette());
}

static void blurryEvidenceWindowTests() {
    namespace skin = stock::blurryevidence;
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto e = make("bitcrusher");
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::BitCrusherEditor*>(standard.get()) != nullptr, "the Bit Crusher's standard window opens unless Field Station is on");
    }
    ui::stationFaces = true;
    std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::BlurryEvidenceEditor*>(editor.get());
    check(panel != nullptr, "Blurry Evidence opens when Field Station is on");
    if (!panel) { editor.reset(); ui::stationFaces = false; juce::LookAndFeel::setDefaultLookAndFeel(nullptr); return; }
    check(panel->knobCount() == static_cast<std::size_t>(e->getParameters().size()) && panel->knobCount() == 3, "every Bit Crusher setting has a knob");
    const auto set = [&](double bits, double reduction, double mix) {
        setParam(*e, stock::crusher::bits, bits); setParam(*e, stock::crusher::reduction, reduction); setParam(*e, stock::crusher::mix, mix);
    };
    set(4, 12, 0.9);
    panel->refreshFromParameters();
    const auto shownText = [&](std::size_t k) { return panel->knob(k).slider.getTextFromValue(panel->knob(k).slider.getValue()); };
    check(shownText(0) == "4 bits" && shownText(1) == "12 samples" && shownText(2) == "90 %", "the values read as in the standard window: " + (shownText(0) + ", " + shownText(1) + ", " + shownText(2)).toStdString());
    for (const float scale : {1.0f, 0.6f}) {
        const auto wanted = stock::station::Board::sizeFor(scale);
        panel->setSize(wanted.x, wanted.y);
        checkStationKnobs(*panel);
        for (std::size_t k = 0; k < panel->knobCount(); ++k)
            for (const auto& screen : {skin::display, skin::waveDisplay, skin::hintArea})
                check(!panel->knob(k).getBounds().toFloat().intersects(screen * scale), "no knob covers a screen or the hint");
    }
    panel->setSize(1200, 720);

    // The picture follows every control, also when automation moves it, and shows the clear photo at Mix 0.
    const auto shot = [&] { panel->refreshFromParameters(); return panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f); };
    const auto differs = [](const juce::Image& a, const juce::Image& b, juce::Rectangle<float> part) {
        const auto r = part.toNearestInt();
        for (int y = r.getY(); y < r.getBottom(); ++y) for (int x = r.getX(); x < r.getRight(); ++x) if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return true;
        return false;
    };
    for (auto [id, value, name] : std::initializer_list<std::tuple<const char*, float, const char*>>{{stock::crusher::bits, 6.0f, "Bits"}, {stock::crusher::reduction, 20.0f, "Reduction"}, {stock::crusher::mix, 0.4f, "Mix"}}) {
        const auto before = shot();
        setParam(*e, id, value);
        const auto after = shot();
        check(differs(before, after, skin::photo.reduced(40.0f)), std::string("the photo follows ") + name);
        check(differs(before, after, skin::waveDisplay), std::string("and so does the wave: ") + name);
    }
    set(12, 1, 0);
    const auto clear = shot();
    set(4, 32, 0);
    check(!differs(clear, shot(), skin::photo) && !differs(clear, shot(), skin::waveDisplay), "with Mix at 0 the photo and the wave stay clear");

    // A photo is costly to draw, so it is only drawn again when it would look different.
    set(5, 9, 0.8); shot();
    const int drawn = panel->photosDrawn();
    shot(); shot();
    check(panel->photosDrawn() == drawn, "nothing changed, so the photo is not drawn again");
    set(5.2, 8.9, 0.8); shot();
    check(panel->photosDrawn() == drawn, "nor for a change too small for the effect");
    set(6, 9, 0.8); shot();
    check(panel->photosDrawn() == drawn + 1, "a new setting draws it once");

    const auto frame = [&] { return shot().getPixelAt(panel->getWidth() / 4, panel->getHeight() - 12); };
    const auto graphite = frame();
    ui::applyPalette(ui::outrunSynthwavePalette());
    check(frame() != graphite, "the metal takes the new theme's tint");
    check(panel->photosDrawn() == drawn + 2, "and so does the photo");
    check(panel->knob(0).slider.findColour(juce::Slider::rotarySliderFillColourId) == skin::lamp(), "the knobs take the new theme's colour");
    ui::applyPalette(ui::graphitePalette());
    panel->refreshFromParameters();

    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {   // pictures of every theme, for a person to look at
        juce::File(directory).createDirectory();
        const auto save = [&](const juce::String& name) {
            juce::FileOutputStream out(juce::File(directory).getChildFile("blurryevidence-" + name + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(shot(), out);
        };
        set(4, 12, 0.9);
        for (const auto& [name, palette] : stationThemes()) {
            ui::applyPalette(palette);
            look.applyCurrentColours();
            panel->sendLookAndFeelChange();
            save(name);
        }
        ui::applyPalette(ui::graphitePalette());
        look.applyCurrentColours();
        panel->sendLookAndFeelChange();
        set(12, 1, 0); save("new");
        set(4, 1, 1); save("fewest-bits");
        set(24, 32, 1); save("biggest-blocks");
        set(4, 32, 1); save("most-crushed");
        set(4, 12, 0.4); save("half-mixed");
        panel->setSize(720, 432); set(6, 6, 0.8); save("small");
    }
    editor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

// Erratic Flight flies where the Auto Pan puts the sound: towards the louder side, on a trail as wide as the sound is loud.
static void erraticFlightTests() {
    namespace skin = stock::erraticflight;
    using Shape = dsp::AutoPan::Shape;
    const auto panner = [](const skin::Settings& s) {
        auto e = make("autopan");
        setParam(*e, stock::autopan::rate, s.rateHz); setParam(*e, stock::autopan::depth, s.depth); setParam(*e, stock::autopan::phase, s.phaseDegrees);
        setParam(*e, stock::autopan::mix, s.mix); setParam(*e, stock::autopan::shape, s.shape == Shape::triangle ? 1 : 0);
        return e;
    };
    const std::vector<skin::Settings> cases{{1, 0.7, 180, 1, Shape::sine}, {1, 1, 180, 1, Shape::sine}, {2.5, 1, 180, 1, Shape::triangle}, {4, 0.6, 90, 0.8, Shape::triangle},
                                            {0.5, 1, 0, 1, Shape::sine}, {10, 0.35, 45, 0.5, Shape::sine}, {3, 0, 180, 1, Shape::sine}, {3, 1, 180, 0, Shape::triangle}};
    const auto named = [](const skin::Settings& s) {
        return " (" + std::to_string(s.rateHz) + " Hz, depth " + std::to_string(s.depth) + ", phase " + std::to_string(s.phaseDegrees) + ", mix " + std::to_string(s.mix) + (s.shape == Shape::triangle ? ", triangle)" : ", sine)");
    };
    const auto apart = [](double a, double b) { const double d = std::abs(a - b); return std::min(d, 1.0 - d); };   // two places in a sweep, which goes round

    // A steady sound through the effect comes out at the levels that are drawn, and the saucer is on the side that is louder.
    for (const auto& s : cases) {
        auto e = panner(s);
        auto& effect = static_cast<stock::AutoPanEffect&>(*e);
        const auto set = effect.settings();
        std::vector<float> l(48000, 1.0f), r = l;
        process(*e, l, r);
        double worst = 0, misplaced = 0, farthest = 0;
        for (std::size_t i = 0; i < l.size(); ++i) {
            const double phase = static_cast<double>(i) * set.rateHz / rate;
            const auto drawn = skin::gains(set, phase);
            worst = std::max({worst, std::abs(drawn.left - l[i]), std::abs(drawn.right - r[i])});
            if (l[i] + r[i] < 0.05f) continue;   // nearly silent: there is no side to be on
            const double side = (static_cast<double>(r[i]) - l[i]) / (static_cast<double>(r[i]) + l[i]);
            misplaced = std::max(misplaced, std::abs(skin::trackCentre + skin::trackSpan * side - skin::saucerPlace(set, phase).x));
            farthest = std::max(farthest, std::abs(side));
        }
        checkNear(worst, 0.0, 1e-4, "the levels drawn are the levels the Auto Pan gives each side" + named(s));
        checkNear(misplaced, 0.0, 0.05, "the saucer is as far to one side as the sound is" + named(s));
        if (set.rateHz >= 1.0) checkNear(skin::reach(set), farthest, 5e-3, "the farthest it goes is worked out right" + named(s));
        checkNear(apart(effect.sweepPosition(), std::fmod(48000.0 * set.rateHz / rate, 1.0)), 0.0, 1e-3, "the effect says how far through its sweep it is" + named(s));
    }
    {
        auto e = panner({4, 0.6, 90, 0.8, Shape::triangle});
        std::vector<float> l(48000, 1.0f), r = l;
        process(*e, l, r);
        const int sweep = juce::roundToInt(skin::sweepSeconds(4) * rate);
        double worst = 0, moved = 0;
        for (int i = 0; i + sweep < 48000; ++i) {
            worst = std::max(worst, static_cast<double>(std::abs(l[static_cast<std::size_t>(i)] - l[static_cast<std::size_t>(i + sweep)])));
            moved = std::max(moved, static_cast<double>(std::abs(l[static_cast<std::size_t>(i)] - l[static_cast<std::size_t>(i + sweep / 2)])));
        }
        check(worst < 1e-4 && moved > 0.2, "one sweep takes as long as the read-out says");
    }

    // What the picture means.
    const skin::Settings full{1, 1, 180, 1, Shape::sine};
    checkNear(skin::balance(skin::gains(full, 0.25)), -1.0, 1e-9, "when only the left side sounds, the saucer is at the left edge");
    checkNear(skin::balance(skin::gains(full, 0.75)), 1.0, 1e-9, "and at the right edge when only the right does");
    checkNear(skin::balance(skin::gains(full, 0.0)), 0.0, 1e-9, "with both sides alike it is in the middle");
    check(skin::balance({0.0, 0.0}) == 0.0, "silence has no side");
    bool still = true, untouched = true;
    for (double phase = 0; phase < 1.0; phase += 0.01) {
        still = still && std::abs(skin::balance(skin::gains({2, 1, 0, 1, Shape::sine}, phase))) < 1e-9 && std::abs(skin::balance(skin::gains({2, 1, 0, 1, Shape::triangle}, phase))) < 1e-9;
        for (const auto& off : {skin::Settings{2, 0, 180, 1, Shape::sine}, skin::Settings{2, 1, 180, 0, Shape::triangle}}) {
            const auto g = skin::gains(off, phase);
            untouched = untouched && g.left == 1.0 && g.right == 1.0;
        }
    }
    check(still, "at Phase 0 both sides move together, so the saucer stays in the middle");
    check(untouched, "with Depth or Mix at 0 nothing changes: full level on both sides");
    checkNear(skin::reach({1, 1, 180, 1, Shape::sine}), 1.0, 1e-6, "at full Depth it goes all the way to each side");
    checkNear(skin::reach({1, 1, 0, 1, Shape::sine}), 0.0, 1e-9, "and nowhere at Phase 0");
    check(skin::reach({1, 0.7, 180, 1, Shape::sine}) > skin::reach({1, 0.4, 180, 1, Shape::sine}) && skin::reach({1, 0.7, 180, 1, Shape::sine}) > skin::reach({1, 0.7, 180, 0.5, Shape::sine})
              && skin::reach({1, 0.7, 180, 1, Shape::sine}) > skin::reach({1, 0.7, 60, 1, Shape::sine}), "less Depth, less Mix or less Phase: not as far");
    check(skin::trailWidth(1.0) > skin::trailWidth(0.5) && skin::trailWidth(0.5) > skin::trailWidth(0.0) && skin::trailWidth(0.0) > 0.0, "a louder sound leaves a wider trail, and a silent one can still be seen");
    for (const double side : {-1.0, 1.0}) {
        const float x = skin::trackCentre + skin::trackSpan * static_cast<float>(side);
        check(x - skin::saucerRadius >= skin::sky.getX() && x + skin::saucerRadius <= skin::sky.getRight(), "the saucer stays on the screen at the edge of its track");
    }
    check(skin::saucerPlace(full, 0.3).y == skin::saucerY && skin::saucerY - skin::saucerRadius > skin::sky.getY() && skin::saucerY + skin::saucerRadius < skin::sky.getBottom(), "it stays at one height, and the trail passes under it");

    check(skin::sweepText(1) == "1.00 s" && skin::sweepText(4) == "0.25 s" && skin::sweepText(10) == "0.10 s" && skin::sweepText(0.5) == "2.00 s" && skin::sweepText(0.05) == "20.0 s", "the time one sweep takes is short to read");
    check(skin::reachText(0.538) == "54 % each way" && skin::reachText(1.0) == "100 % each way" && skin::reachText(0.0) == "0 % each way", "and so is how far it goes");

    for (const float scale : {0.6f, 1.0f}) {
        const auto width = [&](const juce::String& text, float size, bool bold = false, float spacing = 0.08f) { return juce::GlyphArrangement::getStringWidth(stock::station::lettering(size * scale, bold, spacing), text); };
        for (const double hz : {0.05, 0.07, 0.11, 1.0, 3.33, 10.0})
            check(width(skin::sweepText(hz), skin::sweepSize, true, 0.0f) <= skin::sweepArea.getWidth() * scale, "the time of a sweep is shown whole");
        for (const auto& word : skin::words) check(width(word.text, skin::wordSize) <= word.area.getWidth() * scale, std::string("a word on the face is shown whole: ") + word.text);
        for (const auto* line : skin::hint) check(width(line, skin::hintSize, false, 0.02f) <= skin::hintArea.getWidth() * scale, std::string("the hint is shown whole: ") + line);
        for (int key = 0; key < 2; ++key)
            check(width(stock::autopan::shapeNames()[key].toUpperCase(), skin::keySize) <= skin::keyWordArea(key).getWidth() * scale, "a Shape key's name is shown whole");
        check(width(skin::note.toUpperCase(), 18.0f, false, 0.1f) + 12.0f * scale + width("100 % each way", 19.0f, true, 0.02f) <= 410.0f * scale, "the line at the foot is shown whole");
    }
    for (const auto& [name, palette] : stationThemes()) {
        ui::applyPalette(palette);
        check(ui::contrastRatio(skin::light(), stock::station::screen()) >= 4.5, std::string("the trail and the left level are clear on the screen: ") + name);
        check(ui::contrastRatio(skin::cool(), stock::station::screen()) >= 4.5, std::string("and so is the right level: ") + name);
        check(ui::contrastRatio(skin::lamp(), stock::station::plate()) >= 4.5, std::string("...and the lamp's colour on the metal: ") + name);
        check(ui::contrastRatio(skin::keyText(true), skin::keyFill(true)) >= 4.5 && ui::contrastRatio(skin::keyText(false), skin::keyFill(false)) >= 4.5, std::string("a Shape key is easy to read, lit or not: ") + name);
    }
    ui::applyPalette(ui::graphitePalette());
}

static void erraticFlightWindowTests() {
    namespace skin = stock::erraticflight;
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto e = make("autopan");
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::AutoPanEditor*>(standard.get()) != nullptr, "the Auto Pan's standard window opens unless Field Station is on");
    }
    ui::stationFaces = true;
    std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::ErraticFlightEditor*>(editor.get());
    check(panel != nullptr, "Erratic Flight opens when Field Station is on");
    if (!panel) { editor.reset(); ui::stationFaces = false; juce::LookAndFeel::setDefaultLookAndFeel(nullptr); return; }
    check(panel->knobCount() == 4 && e->getParameters().size() == 5, "every Auto Pan setting has a knob, and Shape has its two keys");
    const auto set = [&](double hz, double depth, double phase, double mix, int shape) {
        setParam(*e, stock::autopan::rate, hz); setParam(*e, stock::autopan::depth, depth); setParam(*e, stock::autopan::phase, phase);
        setParam(*e, stock::autopan::mix, mix); setParam(*e, stock::autopan::shape, shape);
    };
    set(2, 0.5, 90, 0.8, 0);
    panel->refreshFromParameters();
    const auto shownText = [&](std::size_t k) { return panel->knob(k).slider.getTextFromValue(panel->knob(k).slider.getValue()); };
    check(shownText(0) == "2.00 Hz" && shownText(1) == "50 %" && shownText(2) == "90 deg" && shownText(3) == "80 %",
          "the values read as in the standard window: " + (shownText(0) + ", " + shownText(1) + ", " + shownText(2) + ", " + shownText(3)).toStdString());

    // Shape: one key for each, the lit one is the shape in use.
    auto &sineKey = panel->shapeKey(0), &triangleKey = panel->shapeKey(1);
    check(sineKey.getToggleState() && !triangleKey.getToggleState(), "the Sine key is lit for a sine");
    triangleKey.onClick();
    check(getParam(*e, stock::autopan::shape) == 1.0 && triangleKey.getToggleState() && !sineKey.getToggleState(), "pressing Triangle chooses the triangle and lights its key");
    sineKey.onClick();
    check(getParam(*e, stock::autopan::shape) == 0.0 && sineKey.getToggleState(), "and Sine goes back");
    setParam(*e, stock::autopan::shape, 1);
    panel->refreshFromParameters();
    check(triangleKey.getToggleState() && !sineKey.getToggleState(), "the keys follow automation too");
    for (auto* key : {&sineKey, &triangleKey})
        check(key->getWantsKeyboardFocus() && key->getTitle().startsWith("Shape") && key->getTooltip().isNotEmpty(), "a key can be reached from the keyboard and says what it is");

    for (const float scale : {1.0f, 0.6f}) {
        const auto wanted = stock::station::Board::sizeFor(scale);
        panel->setSize(wanted.x, wanted.y);
        checkStationKnobs(*panel);
        for (int key = 0; key < 2; ++key) {
            const auto r = panel->shapeKey(key).getBounds();
            check(panel->getLocalBounds().contains(r) && r.getHeight() >= 24 && r.getWidth() >= 80, "a Shape key is inside the window and large enough to press");
            for (std::size_t k = 0; k < panel->knobCount(); ++k) check(!panel->knob(k).getBounds().intersects(r), "no knob covers a Shape key");
        }
        check(!sineKey.getBounds().intersects(triangleKey.getBounds()), "the two keys are apart");
        for (std::size_t k = 0; k < panel->knobCount(); ++k)
            for (const auto& part : {skin::display, skin::waveDisplay, skin::hintArea})
                check(!panel->knob(k).getBounds().toFloat().intersects(part * scale), "no knob covers a screen or the hint");
    }
    panel->setSize(1200, 720);

    // The picture follows every control, also when automation moves it.
    const auto shot = [&] { panel->refreshFromParameters(); return panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f); };
    const auto differs = [](const juce::Image& a, const juce::Image& b, juce::Rectangle<float> part) {
        const auto r = part.toNearestInt();
        for (int y = r.getY(); y < r.getBottom(); ++y) for (int x = r.getX(); x < r.getRight(); ++x) if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return true;
        return false;
    };
    set(1, 0.7, 180, 1, 0);
    for (auto [id, value, name] : std::initializer_list<std::tuple<const char*, float, const char*>>{{stock::autopan::depth, 0.95f, "Depth"}, {stock::autopan::phase, 40.0f, "Phase"}, {stock::autopan::mix, 0.3f, "Mix"}, {stock::autopan::shape, 1.0f, "Shape"}}) {
        const auto before = shot();
        setParam(*e, id, value);
        const auto after = shot();
        check(differs(before, after, skin::sky.reduced(30.0f)), std::string("the trail follows ") + name);
        check(differs(before, after, skin::plot), std::string("and so do the two levels: ") + name);
    }
    {
        const auto before = shot();
        setParam(*e, stock::autopan::rate, 5);
        const auto after = shot();
        check(differs(before, after, skin::sweepArea), "the time of a sweep follows Rate");
        check(!differs(before, after, skin::sky.reduced(30.0f)), "which does not change the trail's shape");
    }

    // The saucer is where the effect is in its sweep.
    set(1, 1, 180, 1, 0);
    const auto parked = shot();
    checkNear(panel->saucerPhase(), 0.0, 1e-6, "before any sound the saucer waits at the start of a sweep");
    { std::vector<float> l(12000, 0.5f), r = l; process(*e, l, r); }   // a quarter of a sweep
    const auto left = shot();
    checkNear(panel->saucerPhase(), 0.25, 1e-3, "a quarter of a sweep on, the saucer is a quarter of the way too");
    checkNear(panel->saucerPlace().x, skin::trackCentre - skin::trackSpan, 0.5, "which is at the left edge, where only the left side sounds");
    check(differs(parked, left, skin::sky.reduced(30.0f)), "and the picture shows it there");
    { std::vector<float> l(24000, 0.5f), r = l; process(*e, l, r); }
    panel->refreshFromParameters();
    checkNear(panel->saucerPlace().x, skin::trackCentre + skin::trackSpan, 0.5, "half a sweep later it is at the right edge");
    const auto right = shot();
    const auto later = shot();
    check(!differs(right, later, skin::display) && !differs(right, later, skin::waveDisplay), "when the sound stops, it stays where it was");

    const auto frame = [&] { return shot().getPixelAt(panel->getWidth() / 4, panel->getHeight() - 12); };
    const auto graphite = frame();
    ui::applyPalette(ui::outrunSynthwavePalette());
    check(frame() != graphite, "the metal takes the new theme's tint");
    check(panel->knob(0).slider.findColour(juce::Slider::rotarySliderFillColourId) == skin::lamp(), "the knobs take the new theme's colour");
    ui::applyPalette(ui::graphitePalette());
    panel->refreshFromParameters();

    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {   // pictures of every theme, for a person to look at
        juce::File(directory).createDirectory();
        const auto save = [&](const juce::String& name) {
            juce::FileOutputStream out(juce::File(directory).getChildFile("erraticflight-" + name + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(shot(), out);
        };
        const auto fly = [&](int samples) { std::vector<float> l(static_cast<std::size_t>(samples), 0.5f), r = l; process(*e, l, r); };
        set(1, 0.7, 180, 1, 0); fly(5000);
        for (const auto& [name, palette] : stationThemes()) {
            ui::applyPalette(palette);
            look.applyCurrentColours();
            panel->sendLookAndFeelChange();
            save(name);
        }
        ui::applyPalette(ui::graphitePalette());
        look.applyCurrentColours();
        panel->sendLookAndFeelChange();
        set(1, 1, 180, 1, 1); fly(9000); save("triangle");
        set(1, 1, 0, 1, 0); fly(9000); save("phase-0");
        set(1, 1, 90, 0.8, 0); fly(9000); save("phase-90");
        set(1, 0, 180, 1, 0); fly(9000); save("depth-0");
        panel->setSize(720, 432); set(1, 0.7, 180, 1, 1); fly(7000); save("small");
    }
    editor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

static void goldenRecordTests() {
    namespace skin = stock::goldenrecord;
    const auto vinyl = [](const skin::Settings& s, double sampleRate = rate) {
        auto e = make("vinyl", sampleRate);
        setParam(*e, stock::vinyl::wow, s.wow); setParam(*e, stock::vinyl::flutter, s.flutter); setParam(*e, stock::vinyl::noise, s.noise); setParam(*e, stock::vinyl::mix, s.mix);
        return e;
    };
    const auto named = [](const skin::Settings& s) { return " (wow " + std::to_string(s.wow) + ", flutter " + std::to_string(s.flutter) + ", noise " + std::to_string(s.noise) + ", mix " + std::to_string(s.mix) + ")"; };

    // A steadily rising input shows how late the effect plays each moment, and so how far it bends the pitch.
    for (const double sampleRate : {44100.0, 96000.0})
        for (const auto& s : std::vector<skin::Settings>{{0.35, 0.2, 0, 1}, {1, 0, 0, 1}, {0, 1, 0, 1}, {1, 1, 0, 1}, {0, 0, 0, 1}}) {
            const int count = static_cast<int>(sampleRate * skin::turnSeconds) + 200;
            const double step = 2.0 / count;
            std::vector<float> l(static_cast<std::size_t>(count)), r;
            for (int i = 0; i < count; ++i) l[static_cast<std::size_t>(i)] = static_cast<float>(step * i - 1.0);
            r = l;
            process(*vinyl(s, sampleRate), l, r);
            const int apart = static_cast<int>(sampleRate * 0.0015);
            double worstDelay = 0, worstPitch = 0, greatest = 0, least = 1.0e9, most = 0;
            for (int i = static_cast<int>(sampleRate * 0.02); i < count - apart; i += 7) {
                const auto playedAt = [&](int n) { return (l[static_cast<std::size_t>(n)] + 1.0) / step; };   // the moment of the input that is heard at n
                const double time = i / sampleRate, late = (i - playedAt(i)) / sampleRate * 1000.0;
                const double cents = 1200.0 * std::log2((playedAt(i + apart) - playedAt(i - apart)) / (2.0 * apart));
                worstDelay = std::max(worstDelay, std::abs(late - skin::lateMsAt(time, s)));
                worstPitch = std::max(worstPitch, std::abs(cents - skin::centsAt(time, s)));
                greatest = std::max(greatest, std::abs(cents)); least = std::min(least, late); most = std::max(most, late);
            }
            const double sample = 1000.0 / sampleRate + 0.001;   // the effect hears a sample as it stores it, so it is one sample earlier than its delay says
            checkNear(worstDelay, 0.0, sample, "the record is as late as the sound is, to a sample" + named(s));
            checkNear(worstPitch, 0.0, 0.5, "the pitch drawn is the pitch heard" + named(s));
            check(greatest <= skin::swing(s) + 0.2 && greatest >= skin::swing(s) * 0.95 - 0.2, "the greatest bend shown is the greatest heard" + named(s));
            check(least >= skin::earliestMs(s) - sample && most <= skin::latestMs(s) + 0.002 && most - least >= 0.9 * (skin::latestMs(s) - skin::earliestMs(s)) - 0.002, "it is late by between the two times shown" + named(s));
        }
    checkNear(skin::swing({1, 0, 0, 1}), 21.3, 0.1, "full Wow bends the pitch about a fifth of a semitone");
    checkNear(skin::swing({0, 1, 0, 1}), 59.8, 0.1, "full Flutter bends it more, though it moves the sound less");
    check(skin::centsText(skin::swing({0.35, 0, 0, 1})) == ui::utf8("\xc2\xb1") + "7.4 cents" && skin::centsText(skin::swing({0, 1, 0, 1})) == ui::utf8("\xc2\xb1") + "60 cents" && skin::centsText(0) == "steady", "a bend is short to read: " + skin::centsText(skin::swing({0.35, 0, 0, 1})).toStdString());

    // The hiss: its level, the right side's, and the trace of it.
    for (const double sampleRate : {44100.0, 48000.0, 96000.0})
        for (const double amount : {0.15, 1.0}) {
            const skin::Settings s{0.35, 0.2, amount, 1};
            std::vector<float> l(static_cast<std::size_t>(sampleRate * 6.0)), r(l.size());
            process(*vinyl(s, sampleRate), l, r);
            const auto level = [](const std::vector<float>& x) { double sum = 0; for (const float v : x) sum += static_cast<double>(v) * v; return 10.0 * std::log10(sum / static_cast<double>(x.size())); };
            checkNear(level(l), skin::hissDb(sampleRate, amount), 0.25, "the hiss level shown is the level heard" + named(s));
            checkNear(level(l) - level(r), 1.41, 0.02, "the right side's hiss is 1.4 dB quieter, as the manual says");
        }
    check(skin::hissText(48000, 0) == "silent" && skin::hissText(48000, 1) == ui::utf8("\xe2\x80\x93") + "36 dB", "no noise is silent: " + skin::hissText(48000, 1).toStdString());
    for (const double amount : {0.15, 0.6, 1.0}) {
        std::vector<float> l(static_cast<std::size_t>(48000.0 * skin::turnSeconds)), r(l.size());
        process(*vinyl({0, 0, amount, 1}, 48000.0), l, r);
        const auto& hiss = skin::hiss();
        const std::size_t each = l.size() / hiss.high.size();
        double worst = 0, top = 0;
        for (std::size_t c = 0; c < hiss.high.size(); ++c) {
            const auto [low, high] = std::minmax_element(l.begin() + static_cast<std::ptrdiff_t>(c * each), l.begin() + static_cast<std::ptrdiff_t>((c + 1) * each));
            worst = std::max({worst, std::abs(*low - hiss.low[c] * amount), std::abs(*high - hiss.high[c] * amount)});
            top = std::max({top, static_cast<double>(hiss.high[c]), -static_cast<double>(hiss.low[c])});
        }
        checkNear(worst, 0.0, 1e-6, "the hiss drawn is the hiss Vinyl makes");
        check(top <= skin::hissTop && top > 0.7 * skin::hissTop, "and at full Noise it fills its screen: " + std::to_string(top));
    }

    // Mix: what comes out is the clean sound and the worn one, each as strong as it is drawn.
    for (const double mix : {0.0, 0.3, 0.5, 1.0}) {
        const auto in = sine(330.0, 0.5, 24000);
        auto worn = in, wornRight = in, out = in, outRight = in;
        process(*vinyl({0.6, 0.4, 0.5, 1}), worn, wornRight);
        process(*vinyl({0.6, 0.4, 0.5, mix}), out, outRight);
        double worst = 0;
        for (std::size_t i = 0; i < in.size(); ++i) worst = std::max(worst, std::abs(skin::cleanStrength(mix) * in[i] + skin::wornStrength(mix) * worn[i] - static_cast<double>(out[i])));
        checkNear(worst, 0.0, 1e-6, "the clean and the worn sound are heard together, at Mix " + std::to_string(mix));
    }
    check(skin::drawn(0) == 0.0f && skin::drawn(1) == 1.0f && skin::drawn(0.3) < skin::drawn(0.5), "a sound that is not heard is not drawn");
    check(skin::dustCount({0.5, 0.5, 1, 0}) == 0 && skin::dustCount({0.5, 0.5, 0, 1}) == 0 && skin::dustCount({0, 0, 1, 1}) == skin::mostDust && skin::dustCount({0, 0, 1, 0.5}) == skin::mostDust / 2, "there is as much dust as hiss in the output");

    // The groove: once round the record, further out for a higher pitch, and always on the vinyl.
    for (const auto& s : std::vector<skin::Settings>{{0.35, 0.2, 0, 1}, {1, 1, 0, 1}, {0, 0, 0, 1}}) {
        double worst = 0, inner = 1.0e9, outer = 0;
        for (int i = 0; i <= 900; ++i) {
            const double time = skin::turnSeconds * i / 900.0;
            const float out = skin::grooveAt(time, s).getDistanceFrom(skin::middle);
            worst = std::max(worst, std::abs(out - (skin::grooveRadius + skin::perCent * skin::centsAt(time, s))));
            inner = std::min<double>(inner, out); outer = std::max<double>(outer, out);
        }
        checkNear(worst, 0.0, 0.001, "the groove wobbles as the pitch does" + named(s));
        check(inner > skin::labelRadius + 8.0f && outer < skin::recordRadius - 8.0f, "and stays on the record" + named(s));
    }
    check(skin::grooveAt(0, {0, 0, 0, 1}).getDistanceFrom(skin::grooveAt(skin::turnSeconds, {0, 0, 0, 1})) < 0.01f, "a steady sound's groove is a closed ring");
    check(skin::swing({0, 1, 0, 1}) < skin::centsTop && skin::swing({1, 0, 0, 1}) < skin::centsTop, "both small screens hold the greatest bend, on one scale");
    {   // the map is our own: its marks spell the maker's name
        juce::String spelled;
        for (std::size_t ray = 0; ray < skin::mapRays; ++ray) {
            int letter = 0;
            for (int mark = 0; mark < 5; ++mark) letter = 2 * letter + (skin::longMark(ray, mark) ? 1 : 0);
            spelled << juce::String::charToString(static_cast<juce::juce_wchar>('A' + letter - 1));
        }
        check(spelled == "ALIENSTUDIO", "the map spells the maker's name");
    }

    for (const float scale : {0.6f, 1.0f}) {
        const auto width = [&](const juce::String& text, float size, bool bold = false, float spacing = 0.08f) { return juce::GlyphArrangement::getStringWidth(stock::station::lettering(size * scale, bold, spacing), text); };
        for (double wow = 0; wow <= 1.0; wow += 0.05) for (double flutter = 0; flutter <= 1.0; flutter += 0.05) {
            const skin::Settings s{wow, flutter, 0.5, 0.5};
            check(width(skin::bendText(s), skin::bendSize, true, 0.0f) <= skin::bendArea.getWidth() * scale, "the bend is shown whole: " + skin::bendText(s).toStdString());
            check(width(skin::note.toUpperCase(), 18.0f, false, 0.1f) + 12.0f * scale + width(skin::lateText(s), 19.0f, true, 0.02f) <= 410.0f * scale, "the line at the foot is shown whole: " + skin::lateText(s).toStdString());
        }
        check(width("BEND", skin::wordSize) <= skin::bendWordArea.getWidth() * scale, "...and its name");
        for (const auto* word : {"CLEAN", "WORN", "100 %"}) check(width(word, skin::wordSize) <= skin::circleWord * scale, std::string("the circles' words are shown whole: ") + word);
        for (const auto* line : skin::keyLines) check(width(line, skin::keySize, false, 0.02f) <= skin::keyWidth * scale, std::string("the key is shown whole: ") + line);
        const float figures = std::max({width(ui::utf8("\xc2\xb1") + "9.9 cents", skin::figureSize, true, 0.02f), width(ui::utf8("\xe2\x80\x93") + "100 dB", skin::figureSize, true, 0.02f), width("not heard", skin::figureSize, true, 0.02f)});
        for (const auto* word : {"PITCH", "HISS"}) check(figures + width(word, skin::wordSize) + 8.0f * scale <= skin::plot(0).getWidth() * scale, "a small screen's figure and its word fit side by side");
    }
    for (const auto& [name, palette] : stationThemes()) {
        ui::applyPalette(palette);
        check(ui::contrastRatio(skin::gold(), stock::station::screen()) >= 4.5, std::string("the gold is clear on a screen: ") + name);
        check(ui::contrastRatio(skin::gold(), skin::vinyl(1.0f)) >= 4.5, std::string("...and on the record: ") + name);
        check(ui::contrastRatio(skin::clean(), stock::station::screen()) >= 10.0, std::string("the clean line is easy to see: ") + name);
        check(ui::contrastRatio(skin::lamp(), stock::station::plate()) >= 4.5, std::string("...and the lamp's colour on the metal: ") + name);
    }
    ui::applyPalette(ui::graphitePalette());
}

static void goldenRecordWindowTests() {
    namespace skin = stock::goldenrecord;
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto e = make("vinyl");
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::VinylEditor*>(standard.get()) != nullptr, "Vinyl's standard window opens unless Field Station is on");
    }
    ui::stationFaces = true;
    std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::GoldenRecordEditor*>(editor.get());
    check(panel != nullptr, "Golden Record opens when Field Station is on");
    if (!panel) { editor.reset(); ui::stationFaces = false; juce::LookAndFeel::setDefaultLookAndFeel(nullptr); return; }
    check(panel->knobCount() == static_cast<std::size_t>(e->getParameters().size()) && panel->knobCount() == 4, "every Vinyl setting has a knob");
    const auto set = [&](double wow, double flutter, double noise, double mix) {
        setParam(*e, stock::vinyl::wow, wow); setParam(*e, stock::vinyl::flutter, flutter); setParam(*e, stock::vinyl::noise, noise); setParam(*e, stock::vinyl::mix, mix);
    };
    panel->refreshFromParameters();
    const auto shownText = [&](std::size_t k) { return panel->knob(k).slider.getTextFromValue(panel->knob(k).slider.getValue()); };
    check(shownText(0) == "35 %" && shownText(1) == "20 %" && shownText(2) == "15 %" && shownText(3) == "50 %", "the values read as in the standard window");
    for (const float scale : {1.0f, 0.6f}) {
        const auto wanted = stock::station::Board::sizeFor(scale);
        panel->setSize(wanted.x, wanted.y);
        checkStationKnobs(*panel);
        for (std::size_t k = 0; k < panel->knobCount(); ++k) {
            check(!panel->knob(k).getBounds().toFloat().intersects(skin::display * scale), "no knob covers the record");
            for (std::size_t row = 0; row < 4; ++row) check(!panel->knob(k).getBounds().toFloat().intersects(skin::glass(row) * scale), "no knob covers a small screen");
        }
    }
    panel->setSize(1200, 720);

    const auto shot = [&] { panel->refreshFromParameters(); return panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f); };
    const auto differs = [](const juce::Image& a, const juce::Image& b, juce::Rectangle<float> part) {
        const auto r = part.toNearestInt();
        for (int y = r.getY(); y < r.getBottom(); ++y) for (int x = r.getX(); x < r.getRight(); ++x) if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return true;
        return false;
    };
    // Each control changes the record and its own screen, also when automation moves it, and leaves the other screens alone.
    const std::array<const char*, 4> ids{stock::vinyl::wow, stock::vinyl::flutter, stock::vinyl::noise, stock::vinyl::mix};
    for (std::size_t k = 0; k < 3; ++k) {
        const auto before = shot();
        setParam(*e, ids[k], 0.9);
        const auto after = shot();
        check(differs(before, after, skin::display), std::string("the record follows ") + ids[k]);
        for (std::size_t row = 0; row < 4; ++row) check(differs(before, after, skin::glass(row)) == (row == k), std::string("only its own small screen follows ") + ids[k]);
    }
    {
        const auto before = shot();
        set(0.9, 0.9, 0.9, 0.2);
        const auto after = shot();
        check(differs(before, after, skin::display), "the record follows mix");
        for (std::size_t row = 0; row < 4; ++row) check(differs(before, after, skin::glass(row)), "Mix fades the worn sound on every screen");
    }
    set(0, 0, 0, 0);
    const auto still = shot();
    set(1, 1, 1, 0);
    const auto unheard = shot();
    for (const auto& part : {skin::display, skin::glass(0), skin::glass(1), skin::glass(2), skin::glass(3), skin::readout}) check(!differs(still, unheard, part), "with Mix at 0 nothing happens, whatever the other three say");

    // The traces are only worked out again when a setting changes, and the frame only when the theme or size does.
    set(0.4, 0.3, 0.2, 0.6); shot();
    const int traced = panel->timesTraced(), framed = panel->framesDrawn();
    shot(); shot();
    check(panel->timesTraced() == traced, "nothing changed, so the traces are not worked out again");
    setParam(*e, stock::vinyl::wow, 0.5); shot();
    check(panel->timesTraced() == traced + 1 && panel->framesDrawn() == framed, "a new setting works them out once and leaves the frame alone");

    const auto frame = [&] { return shot().getPixelAt(panel->getWidth() / 4, panel->getHeight() - 12); };
    const auto graphite = frame();
    ui::applyPalette(ui::outrunSynthwavePalette());
    check(frame() != graphite, "the metal takes the new theme's tint");
    check(panel->framesDrawn() == framed + 1, "the frame is drawn once for a new theme");
    check(panel->knob(0).slider.findColour(juce::Slider::rotarySliderFillColourId) == skin::lamp(), "the knobs take the new theme's colour");
    ui::applyPalette(ui::graphitePalette());
    panel->refreshFromParameters();

    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {   // pictures of every theme, for a person to look at
        juce::File(directory).createDirectory();
        const auto save = [&](const juce::String& name) {
            juce::FileOutputStream out(juce::File(directory).getChildFile("goldenrecord-" + name + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(shot(), out);
        };
        set(0.6, 0.35, 0.45, 0.7);
        for (const auto& [name, palette] : stationThemes()) {
            ui::applyPalette(palette);
            look.applyCurrentColours();
            panel->sendLookAndFeelChange();
            save(name);
        }
        ui::applyPalette(ui::graphitePalette());
        look.applyCurrentColours();
        panel->sendLookAndFeelChange();
        set(0.35, 0.2, 0.15, 0.5); save("new");
        set(1, 1, 1, 0); save("unmixed");
        set(1, 1, 1, 1); save("everything");
        set(1, 0, 0, 1); save("wow");
        set(0, 1, 0, 1); save("flutter");
        set(0, 0, 0, 0.5); save("nothing");
        panel->setSize(720, 432); set(0.35, 0.2, 0.15, 0.5); save("small");
        set(1, 1, 1, 1); save("small-everything");
    }
    editor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

// First Contact shows the Vocoder's own bands: where it listens, where it answers, how much of the sound is vocoded
// and how one band's level follows a note.
static std::unique_ptr<stock::Effect> vocoderWith(const stock::firstcontact::Settings& s, double bands = -1.0) {
    auto e = stock::create("vocoder");
    e->getBus(true, 1)->enable(true);
    e->setRateAndBufferSizeDetails(rate, 512);
    e->prepareToPlay(rate, 512);
    namespace id = stock::vocoder;
    setParam(*e, id::bands, bands > 0.0 ? bands : s.bands); setParam(*e, id::depth, s.depth); setParam(*e, id::formant, s.formant);
    setParam(*e, id::attack, s.attackMs); setParam(*e, id::release, s.releaseMs); setParam(*e, id::rangeLo, s.rangeLo);
    setParam(*e, id::rangeHi, s.rangeHi); setParam(*e, id::mix, s.mix); setParam(*e, id::output, s.outputDb);
    return e;
}
// Runs a sound through the Vocoder with `voice` on its sidechain input.
static void processKeyed(juce::AudioProcessor& e, std::vector<float>& l, std::vector<float>& r, std::vector<float> voice, int block = 512) {
    juce::MidiBuffer midi;
    auto voiceRight = voice;
    for (std::size_t pos = 0; pos < l.size(); pos += static_cast<std::size_t>(block)) {
        const int n = static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(block), l.size() - pos));
        float* ptrs[]{l.data() + pos, r.data() + pos, voice.data() + pos, voiceRight.data() + pos};
        juce::AudioBuffer<float> view(ptrs, 4, n);
        e.processBlock(view, midi);
    }
}

static void firstContactTests() {
    namespace skin = stock::firstcontact;
    const auto named = [](const skin::Settings& s) { return " (" + std::to_string(s.bands) + " bands, formant " + std::to_string(s.formant) + ", " + std::to_string(s.rangeLo) + " to " + std::to_string(s.rangeHi) + " Hz)"; };
    // How loud a steady tone comes out when the voice on the sidechain is another steady tone.
    const auto answer = [](const skin::Settings& s, double toneHz, double voiceHz) {
        auto e = vocoderWith(s);
        auto l = sine(toneHz, 0.5, 24000), r = l;
        processKeyed(*e, l, r, sine(voiceHz, 0.5, 24000));
        return peak(l, 12000, 24000);
    };

    // The lights are joined as the effect joins its bands: a voice at a top light opens the band at the bottom light under its line.
    for (const double formant : {0.0, 6.0, -6.0, 3.0}) {
        const skin::Settings s{32, 1, formant, 5, 30, 80, 12000, 1, 0};
        const auto bank = skin::bankFor(s, rate);
        check(bank.count == 32, "one pair of lights for each band");
        for (const int band : {9, 16, 22}) {
            const auto b = static_cast<std::size_t>(band);
            const double joined = answer(s, bank.answers[b], bank.listens[b]);
            const double sixAway = answer(s, bank.answers[b], bank.listens[b + 6]), sixBelow = answer(s, bank.answers[b], bank.listens[b - 6]);
            check(joined > 0.1 && joined > 5.0 * sixAway && joined > 5.0 * sixBelow,
                  "a voice at a top light opens the band joined to it, and not one six bands away" + named(s) + ": " + std::to_string(joined) + " against " + std::to_string(sixAway) + " and " + std::to_string(sixBelow));
            if (formant != 0.0) {
                const double unshifted = answer(s, bank.answers[b], bank.answers[b]);
                check(joined > 3.0 * unshifted, "with Formant turned, a voice at the band's own pitch no longer opens it" + named(s) + ": " + std::to_string(joined) + " against " + std::to_string(unshifted));
            }
            else checkNear(bank.listens[b], bank.answers[b], 1e-9, "with Formant at 0 the lines are upright");
        }
        checkNear(std::log(bank.listens[10] / bank.answers[10]) / bank.step, skin::shiftBands(s), 1e-9, "the lines lean by half a band for each step of Formant");
    }
    // The bottom lights are between Range Lo and Range Hi, evenly spaced by pitch, and the sound outside them is not let through.
    for (const auto& s : {skin::Settings{8, 1, 0, 5, 30, 500, 2000, 1, 0}, skin::Settings{4, 1, 0, 5, 30, 80, 12000, 1, 0}, skin::Settings{32, 1, 0, 5, 30, 20, 20000, 1, 0}, skin::Settings{17, 1, 0, 5, 30, 2000, 500, 1, 0}}) {
        const auto bank = skin::bankFor(s, rate);
        const auto used = skin::taken(s);
        bool inside = true, even = true;
        for (int b = 0; b < bank.count; ++b) {
            const auto i = static_cast<std::size_t>(b);
            inside = inside && bank.answers[i] > used.rangeLo && bank.answers[i] < used.rangeHi;
            if (b > 0) even = even && std::abs(std::log(bank.answers[i] / bank.answers[i - 1]) - bank.step) < 1e-9;
        }
        check(bank.count == s.bands && inside && even, "the bottom lights are spread evenly between the two ends of the range" + named(s));
        checkNear(bank.step * bank.count, std::log(used.rangeHi / used.rangeLo), 1e-9, "and together they cover it");
    }
    check(skin::taken({16, 1, 0, 5, 30, 2000, 500, 1, 0}).rangeHi == 4000.0, "a range that ends below its start is taken as one octave, as the effect takes it");
    {
        const skin::Settings s{8, 1, 0, 5, 30, 500, 2000, 1, 0};
        const auto bank = skin::bankFor(s, rate);
        const auto alone = [&](double hz) { auto e = vocoderWith(s); auto l = sine(hz, 0.5, 24000), r = l; process(*e, l, r); return peak(l, 12000, 24000); };
        const double inRange = alone(bank.answers[3]), farAbove = alone(12000.0), farBelow = alone(40.0);
        check(inRange > 5.0 * farAbove && inRange > 5.0 * farBelow, "a tone at a bottom light comes through and tones far outside the range do not: " + std::to_string(inRange) + ", " + std::to_string(farAbove) + ", " + std::to_string(farBelow));
    }
    {   // The top lights stop where the effect's filters stop.
        const auto high = skin::bankFor({16, 1, 24, 5, 30, 2000, 20000, 1, 0}, 44100.0), low = skin::bankFor({16, 1, -24, 5, 30, 20, 500, 1, 0}, 44100.0);
        check(*std::max_element(high.listens.begin(), high.listens.begin() + 16) <= 0.45 * 44100.0 + 1e-9 && *std::min_element(low.listens.begin(), low.listens.begin() + 16) >= 10.0, "no top light is past what the effect can listen to");
        check(skin::xFor(5.0) == skin::xFor(skin::axisLow) && skin::xFor(90000.0) == skin::xFor(skin::axisHigh) && skin::xFor(100.0) < skin::xFor(1000.0), "a light never leaves the scale");
        checkNear(skin::xFor(1000.0) - skin::xFor(100.0), skin::xFor(10000.0) - skin::xFor(1000.0), 1e-3, "the scale is even by pitch");
    }
    {   // Bands between two whole numbers: the effect drops the part after the point, and so does the picture's owner.
        const skin::Settings s{11, 1, 0, 5, 30, 80, 12000, 1, 0};
        auto between = vocoderWith(s, 11.6), whole = vocoderWith(s, 11.3), more = vocoderWith(s, 12.4);
        auto a = noise(8000, 0.5), a2 = a, b = a, b2 = a, c = a, c2 = a;
        process(*between, a, a2); process(*whole, b, b2); process(*more, c, c2);
        check(a == b && a != c, "11.6 bands sound as 11");
    }

    // How much of the sound is the vocoded one: Mix times Depth.
    {
        const auto through = [](double mix, double depth) {
            auto e = vocoderWith({16, depth, 0, 5, 30, 80, 12000, mix, 0});
            auto l = noise(12000, 0.5), r = l;
            process(*e, l, r);
            return l;
        };
        const auto half = through(1.0, 0.5), halfToo = through(0.5, 1.0), none = through(0.0, 1.0), noneToo = through(1.0, 0.0), all = through(1.0, 1.0);
        const auto dry = noise(12000, 0.5);
        double worst = 0, unlike = 0, untouched = 0;
        for (std::size_t i = 0; i < half.size(); ++i) {
            worst = std::max(worst, static_cast<double>(std::abs(half[i] - halfToo[i])));
            unlike = std::max(unlike, static_cast<double>(std::abs(half[i] - all[i])));
            untouched = std::max({untouched, static_cast<double>(std::abs(none[i] - dry[i])), static_cast<double>(std::abs(noneToo[i] - dry[i]))});
        }
        checkNear(worst, 0.0, 1e-6, "Mix 100 % with Depth 50 % sounds as Mix 50 % with Depth 100 %");
        check(unlike > 0.01, "...and not as all of it");
        checkNear(untouched, 0.0, 1e-6, "with either at 0 the sound is left as it was");
        checkNear(skin::share({16, 0.5, 0, 5, 30, 80, 12000, 1, 0}), 0.5, 1e-12, "the share shown is Mix times Depth");
        checkNear(skin::share({16, 1, 0, 5, 30, 80, 12000, 0.5, 0}), 0.5, 1e-12, "whichever of the two is turned down");
        check(skin::shareText({16, 0.5, 0, 5, 30, 80, 12000, 0.5, 0}) == "25 %" && skin::shareText({16, 1, 0, 5, 30, 80, 12000, 1, 0}) == "100 %" && skin::shareText({16, 0, 0, 5, 30, 80, 12000, 1, 0}) == "0 %", "the share reads as a percentage");
    }

    // The trace: how the level of a band follows a note a tenth of a second long, as the effect's own level does.
    for (const auto& [attack, release] : std::initializer_list<std::pair<double, double>>{{5.0, 30.0}, {50.0, 200.0}, {1.0, 10.0}, {20.0, 100.0}}) {
        const skin::Trace trace(attack, release);
        const int perMs = static_cast<int>(rate / 1000.0), lead = 100, total = lead + skin::Trace::points;
        auto e = vocoderWith({4, 1, 0, attack, release, 80, 12000, 1, 0});
        auto l = sine(1000.0, 0.5, total * perMs), r = l;
        auto voice = sine(1000.0, 1.0, total * perMs);
        for (int i = 0; i < total * perMs; ++i) if (i < lead * perMs || i >= (lead + skin::Trace::noteMs) * perMs) voice[static_cast<std::size_t>(i)] = 0.0f;
        processKeyed(*e, l, r, voice);
        std::array<double, skin::Trace::points> heard{};
        for (int ms = 0; ms < skin::Trace::points; ++ms)
            for (int i = 0; i < perMs; ++i) heard[static_cast<std::size_t>(ms)] += std::abs(l[static_cast<std::size_t>((lead + ms) * perMs + i)]);
        const double loudest = *std::max_element(heard.begin(), heard.end()), highest = *std::max_element(trace.level.begin(), trace.level.end());
        double worst = 0;
        for (std::size_t ms = 0; ms < heard.size(); ++ms) worst = std::max(worst, std::abs(heard[ms] / loudest - trace.level[ms] / highest));
        const auto with = " (attack " + std::to_string(attack) + " ms, release " + std::to_string(release) + " ms)";
        // What is heard is the level times a tone, so with a short Release its ripple moves the measurement a little.
        check(loudest > 0.0 && worst < 0.1, "the trace is the level the Vocoder gives a band" + with + ": off by " + std::to_string(worst));
        check(highest > 0.3f && highest <= 1.0f, "the trace stays on its screen" + with);
        const auto at = [&](int ms) { return static_cast<double>(trace.level[static_cast<std::size_t>(ms)]); };
        check(at(skin::Trace::noteMs - 1) > at(2) && at(skin::Trace::points - 1) < at(skin::Trace::noteMs - 1), "it rises while the note lasts and falls after it" + with);
        if (release <= 100.0) checkNear(at(skin::Trace::noteMs + juce::roundToInt(release)) / at(skin::Trace::noteMs), std::exp(-1.0), 0.03, "after Release it is down to about a third" + with);
    }
    check(skin::Trace(0.1, 1.0).level[skin::Trace::noteMs + 30] < 0.001f && skin::Trace(50.0, 200.0).level[skin::Trace::noteMs + 30] > 0.2f, "a short Release lets go sooner");
    check(skin::Trace(1.0, 30.0).level[10] > skin::Trace(50.0, 30.0).level[10] + 0.2f, "a short Attack catches the note sooner");

    check(skin::shiftText(0.0) == "as it is" && skin::shiftText(2.0) == "1 band higher" && skin::shiftText(-2.0) == "1 band lower" && skin::shiftText(7.0) == "3.5 bands higher"
              && skin::shiftText(-24.0) == "12 bands lower" && skin::shiftText(0.04) == "as it is", "the line at the foot says how far the lines lean");

    for (const float scale : {0.6f, 1.0f}) {
        const auto width = [&](const juce::String& text, float size, bool bold = false, float spacing = 0.08f) { return juce::GlyphArrangement::getStringWidth(stock::station::lettering(size * scale, bold, spacing), text); };
        for (int percent = 0; percent <= 100; ++percent)
            check(width(juce::String(percent) + " %", skin::shareSize, true, 0.0f) <= skin::shareArea.getWidth() * scale, "the share is shown whole");
        check(width(skin::shareWord, skin::wordSize) <= skin::shareWordArea.getWidth() * scale, "...and its name");
        for (const auto* line : skin::hint) check(width(line, skin::hintSize, false, 0.02f) <= skin::hintArea.getWidth() * scale, std::string("the hint is shown whole: ") + line);
        for (const auto& [word, area] : skin::words) check(width(word, skin::wordSize) <= area.getWidth() * scale, std::string("a word on a screen is shown whole: ") + word);
        for (const auto& mark : skin::marks) check(width(mark.second, skin::markSize, false, 0.02f) <= skin::markWidth * scale, std::string("a mark on the scale is shown whole: ") + mark.second);
        for (const double formant : {-24.0, -23.9, -1.0, 0.0, 7.0, 23.9, 24.0})
            check(width(skin::note.toUpperCase(), 18.0f, false, 0.1f) + 12.0f * scale + width(skin::shiftText(formant), 19.0f, true, 0.02f) <= 410.0f * scale, "the line at the foot is shown whole");
    }
    for (const auto& [name, palette] : stationThemes()) {
        ui::applyPalette(palette);
        check(ui::contrastRatio(skin::light(), stock::station::screen()) >= 4.5, std::string("the bottom lights are clear on the screen: ") + name);
        check(ui::contrastRatio(skin::cool(), stock::station::screen()) >= 4.5, std::string("...and the top ones: ") + name);
        check(ui::contrastRatio(skin::figures(), skin::earth()) >= 4.5 && ui::contrastRatio(skin::figures(), stock::station::screen()) >= 4.5, std::string("the words and the scale can be read on the sky and on the ground: ") + name);
        check(ui::contrastRatio(skin::lamp(), stock::station::plate()) >= 4.5, std::string("...and the lamp's colour on the metal: ") + name);
        check(ui::contrastRatio(skin::panel(0.0f), stock::station::screen()) >= 1.3 && ui::relativeLuminance(skin::panel(1.0f)) > ui::relativeLuminance(skin::panel(0.5f)) + 0.01
                  && ui::relativeLuminance(skin::panel(0.5f)) > ui::relativeLuminance(skin::panel(0.0f)) + 0.01, std::string("a bottom light can be seen when it is out, and is brighter the bigger the share: ") + name);
    }
    ui::applyPalette(ui::graphitePalette());
}

static void firstContactWindowTests() {
    namespace skin = stock::firstcontact;
    namespace id = stock::vocoder;
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto e = make("vocoder");
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::VocoderEditor*>(standard.get()) != nullptr, "the Vocoder's standard window opens unless Field Station is on");
    }
    ui::stationFaces = true;
    std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::FirstContactEditor*>(editor.get());
    check(panel != nullptr, "First Contact opens when Field Station is on");
    if (!panel) { editor.reset(); ui::stationFaces = false; juce::LookAndFeel::setDefaultLookAndFeel(nullptr); return; }
    check(panel->knobCount() == static_cast<std::size_t>(e->getParameters().size()) && panel->knobCount() == 9, "every Vocoder setting has a knob");
    for (const auto& [param, value] : std::initializer_list<std::pair<const char*, double>>{{id::bands, 11.6}, {id::depth, 0.8}, {id::formant, -7.0}, {id::attack, 12.0}, {id::release, 80.0}, {id::rangeLo, 200.0}, {id::rangeHi, 5000.0}, {id::mix, 0.5}, {id::output, -6.0}})
        setParam(*e, param, value);
    panel->refreshFromParameters();
    {
        juce::StringArray shown, wanted;
        for (std::size_t k = 0; k < panel->knobCount(); ++k) shown.add(panel->knob(k).slider.getTextFromValue(panel->knob(k).slider.getValue()));
        for (auto* p : e->getParameters()) wanted.add(p->getCurrentValueAsText());
        shown.sort(false); wanted.sort(false);
        check(shown == wanted && shown.contains("11 bands"), "the values read as in the standard window: " + shown.joinIntoString(", ").toStdString());
    }
    check(panel->settings().bands == 11 && std::abs(panel->settings().formant + 7.0) < 1e-3 && std::abs(panel->settings().rangeLo - 200.0) < 1e-2, "the picture is drawn from the effect's own settings");
    for (const float scale : {1.0f, 0.6f}) {
        const auto wanted = stock::station::Board::sizeFor(scale);
        panel->setSize(wanted.x, wanted.y);
        checkStationKnobs(*panel);
        for (std::size_t k = 0; k < panel->knobCount(); ++k)
            for (const auto& screen : {skin::display, skin::traceDisplay, skin::hintArea, skin::readout})
                check(!panel->knob(k).getBounds().toFloat().intersects(screen * scale), "no knob covers a screen, the share or the hint");
    }
    panel->setSize(1200, 720);

    // The picture follows the controls, also when automation moves them.
    const auto shot = [&] { panel->refreshFromParameters(); return panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f); };
    const auto differs = [](const juce::Image& a, const juce::Image& b, juce::Rectangle<float> part) {
        const auto r = part.toNearestInt();
        for (int y = r.getY(); y < r.getBottom(); ++y) for (int x = r.getX(); x < r.getRight(); ++x) if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return true;
        return false;
    };
    for (auto [param, value, name, lights, trace, share] : std::initializer_list<std::tuple<const char*, float, const char*, bool, bool, bool>>{
             {id::bands, 24.0f, "Bands", true, false, false}, {id::formant, 5.0f, "Formant", true, false, false}, {id::rangeLo, 60.0f, "Range Lo", true, false, false},
             {id::rangeHi, 9000.0f, "Range Hi", true, false, false}, {id::attack, 40.0f, "Attack", false, true, false}, {id::release, 150.0f, "Release", false, true, false},
             {id::depth, 0.3f, "Depth", true, false, true}, {id::mix, 0.9f, "Mix", true, false, true}, {id::output, 3.0f, "Output", false, false, false}}) {
        const auto before = shot();
        setParam(*e, param, value);
        const auto after = shot();
        check(differs(before, after, skin::scene) == lights, std::string(lights ? "the lights follow " : "the lights are left alone by ") + name);
        check(differs(before, after, skin::traceDisplay) == trace, std::string(trace ? "the trace follows " : "the trace is left alone by ") + name);
        check(differs(before, after, skin::readout) == share, std::string(share ? "the share follows " : "the share is left alone by ") + name);
    }
    {
        const auto before = shot();
        setParam(*e, id::formant, -3.0);
        check(differs(before, shot(), {40.0f, 660.0f, 520.0f, 36.0f}), "the line at the foot follows Formant");
    }

    const auto frame = [&] { return shot().getPixelAt(panel->getWidth() / 4, panel->getHeight() - 12); };
    const auto graphite = frame();
    ui::applyPalette(ui::outrunSynthwavePalette());
    check(frame() != graphite, "the metal takes the new theme's tint");
    check(panel->knob(0).slider.findColour(juce::Slider::rotarySliderFillColourId) == skin::lamp(), "the knobs take the new theme's colour");
    ui::applyPalette(ui::graphitePalette());
    panel->refreshFromParameters();

    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {   // pictures of every theme, for a person to look at
        juce::File(directory).createDirectory();
        const auto save = [&](const juce::String& name) {
            juce::FileOutputStream out(juce::File(directory).getChildFile("firstcontact-" + name + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(shot(), out);
        };
        const auto set = [&](double bands, double formant, double lo, double hi, double share) {
            setParam(*e, id::bands, bands); setParam(*e, id::formant, formant); setParam(*e, id::rangeLo, lo); setParam(*e, id::rangeHi, hi); setParam(*e, id::mix, share); setParam(*e, id::depth, 1.0);
        };
        set(16, 4, 80, 12000, 0.8);
        for (const auto& [name, palette] : stationThemes()) {
            ui::applyPalette(palette);
            look.applyCurrentColours();
            panel->sendLookAndFeelChange();
            save(name);
        }
        ui::applyPalette(ui::graphitePalette());
        look.applyCurrentColours();
        panel->sendLookAndFeelChange();
        set(16, 0, 80, 12000, 1); save("new");
        set(4, 0, 20, 20000, 1); save("fewest-bands");
        set(32, 24, 2000, 20000, 1); save("highest");
        set(32, -24, 20, 500, 0.5); save("lowest");
        set(32, 0, 2000, 500, 0); save("narrowest-and-out");
        panel->setSize(720, 432); set(12, -6, 100, 8000, 0.7); save("small");
    }
    editor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

static std::unique_ptr<stock::Effect> filterWith(int mode, bool steep, double cutoff, double resonance) {
    auto e = make("filter");
    setParam(*e, stock::filter::mode, mode); setParam(*e, stock::filter::slope, steep ? 1 : 0);
    setParam(*e, stock::filter::cutoff, cutoff); setParam(*e, stock::filter::resonance, resonance);
    return e;
}

static void saucerBayTests() {
    namespace skin = stock::saucerbay;
    using Mode = dsp::FilterMode;
    const auto with = [](Mode mode, bool steep, double hz, double q) { skin::Settings s; s.mode = mode; s.steep = steep; s.frequency = hz; s.resonance = q; return s; };
    const auto named = [](const skin::Settings& s) {
        return " (mode " + std::to_string(static_cast<int>(s.mode)) + (s.steep ? ", 24 dB/oct, " : ", 12 dB/oct, ") + std::to_string(s.frequency) + " Hz, Q " + std::to_string(s.resonance) + ")";
    };
    const auto& plot = skin::plot;

    // The scope is read like the standard window's curve: the same frequencies across it and the same levels up it.
    for (const double hz : {20.0, 50.0, 632.4555, 1200.0, 20000.0}) {
        checkNear(skin::frequencyToX(hz), plot.getX() + stock::eqmap::frequencyToX(hz, plot.getWidth()), 1e-3, "a frequency is as far across the scope as across the standard curve");
        checkNear(skin::xToFrequency(skin::frequencyToX(hz)), hz, hz * 1e-4, "and a place on the scope reads back as its frequency");
    }
    for (const double db : {18.0, 0.0, -12.0, -42.0, 30.0, -90.0})
        checkNear(skin::levelToY(db), plot.getY() + stock::filtermap::gainToY(db, plot.getHeight()), 1e-3, "a level is as high on the scope as on the standard curve");
    checkNear(skin::frequencyToX(20.0), plot.getX(), 1e-3, "20 Hz is at the left end of the scale");
    checkNear(skin::frequencyToX(20000.0), plot.getRight(), 1e-3, "and 20 kHz at the right end");
    checkNear(skin::frequencyToX(632.4555), skin::centreX, 0.01, "the middle of the scope is half way between them");

    // The contact: across for the cutoff, and as high as the response is there.
    const auto low = with(Mode::lowPass, false, 1200.0, 0.7071);
    checkNear(skin::contactPlace(low, rate).x, skin::frequencyToX(1200.0), 1e-3, "the saucer is over the cutoff");
    checkNear(skin::contactPlace(low, rate).y, skin::levelToY(skin::responseDb(low, 1200.0, rate)), 1e-3, "at the height of the response there");
    check(skin::contactPlace(with(Mode::lowPass, false, 4000.0, 0.7071), rate).x > skin::contactPlace(low, rate).x + 50.0f, "a higher cutoff moves it to the right");
    check(skin::contactPlace(with(Mode::lowPass, false, 1200.0, 4.0), rate).y < skin::contactPlace(low, rate).y - 30.0f, "more resonance lifts it, as the peak rises");
    checkNear(skin::contactPlace(with(Mode::bandPass, false, 1200.0, 4.0), rate).y, skin::levelToY(0.0), 0.05, "a band-pass has its top at 0 dB, so the saucer sits on that line");
    checkNear(skin::contactPlace(with(Mode::notch, false, 1200.0, 4.0), rate).y, plot.getBottom(), 0.05, "a notch is deepest at the cutoff, so the saucer is at the bottom");
    checkNear(std::hypot(plot.getX() - skin::centreX, plot.getY() - skin::centreY), std::hypot(plot.getRight() - skin::centreX, plot.getBottom() - skin::centreY), 1e-3, "the scale is centred on the scope");
    double farthest = 0;
    for (const Mode mode : {Mode::lowPass, Mode::highPass, Mode::bandPass, Mode::notch})
        for (const bool steep : {false, true})
            for (const double hz : {20.0, 60.0, 632.0, 5000.0, 20000.0})
                for (const double q : {0.5, 0.7071, 2.0, 10.0}) {
                    const auto place = skin::contactPlace(with(mode, steep, hz, q), rate);
                    check(plot.expanded(0.01f).contains(place), "the saucer stays on the scale" + named(with(mode, steep, hz, q)));
                    farthest = std::max(farthest, static_cast<double>(place.getDistanceFrom({skin::centreX, skin::centreY})));
                }
    check(farthest < skin::radius - 4.0, "wherever the controls put it, the saucer is inside the scope's rim");
    check(skin::glass.contains(juce::Rectangle<float>(2.0f * skin::radius + 24.0f, 2.0f * skin::radius + 24.0f).withCentre({skin::centreX, skin::centreY})), "the scope and its ring of marks are on the glass");

    // The curve is what the Filter does to a sound, in every mode and at both slopes.
    for (const auto& s : {with(Mode::lowPass, false, 1200.0, 0.7071), with(Mode::lowPass, true, 800.0, 3.0), with(Mode::highPass, false, 600.0, 1.5), with(Mode::highPass, true, 2000.0, 0.7071),
                          with(Mode::bandPass, false, 1000.0, 2.0), with(Mode::notch, true, 1000.0, 1.0)}) {
        auto e = filterWith(static_cast<int>(s.mode), s.steep, s.frequency, s.resonance);
        const auto set = static_cast<stock::FilterEffect&>(*e).settings();
        for (const double hz : {150.0, 700.0, 1150.0, 3000.0}) {
            const double drawn = skin::responseDb(set, hz, rate);
            if (drawn < -40.0) continue;   // below the bottom of the scope
            auto l = sine(hz, 0.05, 48000), r = l;
            process(*e, l, r);
            checkNear(20.0 * std::log10(peak(l, 24000, 48000) / 0.05), drawn, 0.2, "the curve shows the change in level the Filter makes at " + std::to_string(static_cast<int>(hz)) + " Hz" + named(s));
        }
    }
    const auto lowAt1k = with(Mode::lowPass, false, 1000.0, 0.7071);
    check(skin::responseDb(lowAt1k, 100.0, rate) > -1.0 && skin::responseDb(with(Mode::highPass, false, 1000.0, 0.7071), 100.0, rate) < -30.0, "the mode changes the curve: a high-pass cuts what a low-pass keeps");
    check(skin::responseDb(with(Mode::lowPass, true, 1000.0, 0.7071), 4000.0, rate) < skin::responseDb(lowAt1k, 4000.0, rate) - 15.0, "and so does the slope: 24 dB/oct falls twice as fast");

    // The two figures on the Reading screen.
    checkNear(skin::peakDb(lowAt1k, rate), 0.0, 0.05, "a filter without resonance has no peak above 0 dB");
    checkNear(skin::peakDb(with(Mode::lowPass, false, 1000.0, 4.0), rate), 20.0 * std::log10(4.0 / std::sqrt(1.0 - 1.0 / 64.0)), 0.1, "the peak of a resonant low-pass is worked out right");
    checkNear(skin::peakDb(with(Mode::bandPass, true, 300.0, 6.0), rate), 0.0, 0.05, "a band-pass tops out at 0 dB");
    for (const auto& s : {with(Mode::lowPass, false, 500.0, 8.0), with(Mode::highPass, true, 3000.0, 5.0)}) {
        double highest = -100.0;
        for (double hz = 20.0; hz < 20000.0; hz *= 1.002) highest = std::max(highest, skin::responseDb(s, hz, rate));
        checkNear(skin::peakDb(s, rate), highest, 0.1, "the peak is the highest point of the curve" + named(s));
    }
    {
        // A click through a ringing filter: it rings on for as long as the screen says.
        const auto ringing = with(Mode::lowPass, false, 500.0, 8.0);
        auto e = filterWith(0, false, 500.0, 8.0);
        std::vector<float> l(48000, 0.0f), r;
        l[0] = 1.0f; r = l;
        process(*e, l, r);
        std::size_t loudest = 0, last = 0;
        for (std::size_t i = 0; i < l.size(); ++i) if (std::abs(l[i]) > std::abs(l[loudest])) loudest = i;
        for (std::size_t i = 0; i < l.size(); ++i) if (std::abs(l[i]) > std::abs(l[loudest]) * 0.001f) last = i;
        const double heard = static_cast<double>(last - loudest) / rate;
        checkNear(skin::ringSeconds(ringing), heard, heard * 0.2, "Rings on is how long a click rings before it is 60 dB down");
        check(skin::ringSeconds(with(Mode::lowPass, false, 500.0, 2.0)) < skin::ringSeconds(ringing) && skin::ringSeconds(with(Mode::lowPass, false, 2000.0, 8.0)) < skin::ringSeconds(ringing),
              "less resonance or a higher cutoff rings for a shorter time");
    }
    const auto dash = ui::utf8("\xe2\x80\x93");
    check(skin::cutoffText(1200.0) == "1.20 kHz" && skin::cutoffText(632.0) == "632 Hz" && skin::cutoffText(20000.0) == "20.0 kHz" && skin::cutoffText(20.0) == "20.0 Hz", "the cutoff reads as on the knob");
    check(skin::peakText(6.04) == "+6.0 dB" && skin::peakText(0.0) == "0.0 dB" && skin::peakText(0.04) == "0.0 dB" && skin::peakText(-3.01) == dash + "3.0 dB" && skin::peakText(-0.04) == "0.0 dB", "the peak has its sign, and no sign at 0");
    check(skin::ringText(0.0352) == "35.2 ms" && skin::ringText(0.25) == "250 ms" && skin::ringText(1.25) == "1.25 s", "the ringing time is short to read");

    // Every word is in English and in Spanish, and is shown whole at the largest and the smallest size.
    std::set<juce::String> spoken;
    for (const auto language : {locale::Language::english, locale::Language::spanish}) {
        locale::setLanguage(language);
        const std::string in = language == locale::Language::spanish ? " (Spanish)" : " (English)";
        for (const auto id : skin::wordIds) {
            check(locale::tr(id).isNotEmpty(), "a word of the face has a text" + in);
            spoken.insert(locale::tr(id));
        }
        check(skin::modeNames().size() == 4 && skin::modeNames()[3] == locale::tr(locale::Id::bayNotch), "the four modes have names" + in);
        for (const float scale : {0.6f, 1.0f}) {
            const auto width = [&](const juce::String& text, float size, bool bold = false, float spacing = 0.08f) { return juce::GlyphArrangement::getStringWidth(stock::station::lettering(size * scale, bold, spacing), text); };
            for (const auto& word : skin::words)
                check(width(locale::tr(word.id).toUpperCase(), word.size) <= word.area.getWidth() * scale, "a word on the face is shown whole: " + locale::tr(word.id).toStdString());
            for (const auto id : skin::headings)
                check(width(locale::tr(id).toUpperCase(), 17.0f, false, 0.1f) <= 200.0f * scale, "a heading is shown whole: " + locale::tr(id).toStdString());
            for (const double hz : {20.0, 632.0, 1234.0, 20000.0}) {
                check(width(skin::cutoffText(hz), skin::cutoffSize, true, 0.0f) <= skin::cutoffArea.getWidth() * scale, "the cutoff on the read-out is shown whole");
                check(width(skin::cutoffText(hz).toUpperCase(), skin::labelSize, true, 0.04f) <= skin::contactLabelWidth * scale, "and so is the one over the saucer");
                check(width(locale::tr(locale::Id::bayHeldAt).toUpperCase(), 18.0f, false, 0.1f) + 12.0f * scale + width(skin::cutoffText(hz), 19.0f, true, 0.02f) <= 410.0f * scale, "the line at the foot is shown whole" + in);
            }
            for (const auto& value : {skin::peakText(18.0), skin::peakText(-42.0), skin::ringText(0.0551), skin::ringText(0.112), skin::ringText(2.5)})
                check(width(value, skin::valueSize, true, 0.0f) <= skin::valueArea(0).getWidth() * scale, "a figure on the Reading screen is shown whole: " + value.toStdString());
            for (const auto& name : skin::modeNames())
                check(width(name.toUpperCase(), skin::chooserSize) <= skin::chooserTextArea(skin::modeBox).getWidth() * scale, "a mode's name fits its chooser: " + name.toStdString());
            for (const auto& name : stock::filter::slopeNames())
                check(width(name.toUpperCase(), skin::chooserSize) <= skin::chooserTextArea(skin::slopeBox).getWidth() * scale, "a slope's name fits its chooser");
            check(width(locale::tr(locale::Id::stationStockEffect).toUpperCase(), 15.0f, false, 0.12f) <= 220.0f * scale, "the line under the maker's name is shown whole" + in);
            check(skin::hintHeight(locale::tr(locale::Id::bayHint), skin::hintArea.getWidth() * scale, skin::hintSize * scale) <= skin::hintArea.getHeight() * scale, "the hint fits its place" + in);
        }
    }
    locale::setLanguage(locale::Language::english);
    check(spoken.size() == 2 * skin::wordIds.size(), "no word is the same in Spanish as in English, or as another word");

    // Lettering has its own place: no two boxes overlap, and none is on a control.
    std::vector<std::pair<std::string, juce::Rectangle<float>>> boxes;
    for (const auto& word : skin::words) boxes.push_back({locale::tr(word.id).toStdString(), word.area});
    for (int row = 0; row < 2; ++row) boxes.push_back({"reading value " + std::to_string(row), skin::valueArea(row)});
    boxes.push_back({"cutoff read-out", skin::cutoffArea}); boxes.push_back({"hint", skin::hintArea}); boxes.push_back({"mode chooser", skin::modeBox}); boxes.push_back({"slope chooser", skin::slopeBox});
    boxes.push_back({"scope", skin::display}); boxes.push_back({"foot line", skin::footArea});
    for (std::size_t k = 0; k < 4; ++k) boxes.push_back({"knob " + std::to_string(k), skin::knobArea(k)});
    for (std::size_t a = 0; a < boxes.size(); ++a)
        for (std::size_t b = 0; b < a; ++b)
            check(!boxes[a].second.intersects(boxes[b].second), "two things on the face do not overlap: " + boxes[a].first + " and " + boxes[b].first);
    for (const auto& [name, area] : boxes) check(juce::Rectangle<float>(16.0f, 14.0f, 1168.0f, 692.0f).contains(area), "everything is on the metal: " + name);

    for (const auto& [name, palette] : stationThemes()) {
        ui::applyPalette(palette);
        for (const auto& colour : {skin::light(), skin::cool(), skin::contact()})
            check(ui::contrastRatio(colour, stock::station::screen()) >= 4.5, std::string("the curve, the echoes and the saucer's ring are clear on the screen: ") + name);
        check(ui::contrastRatio(skin::lamp(), stock::station::plate()) >= 4.5, std::string("the lamp's colour is clear on the metal: ") + name);
        check(ui::contrastRatio(skin::chooserText(), skin::chooserFill()) >= 4.5, std::string("a chooser is easy to read: ") + name);
        check(skin::contact() != skin::light(), std::string("the saucer's ring is not the colour of the curve: ") + name);
    }
    ui::applyPalette(ui::graphitePalette());
}

// Roswell Bench, the Limiter's face: the bars show what leaves the Limiter, and the door hangs at the ceiling.
static void roswellLimiterTests() {
    namespace skin = stock::roswellbench;
    namespace id = stock::limiter;
    check(skin::levelToY(0.0) < skin::levelToY(-12.0) && skin::levelToY(skin::floorDb) == skin::floorY, "a louder bar is taller");
    check(skin::levelToY(-90.0) == skin::floorY && skin::levelToY(6.0) == skin::zeroY, "bars stay on the screen");
    skin::History history;
    history.push(0.5f, 3.0f);
    check(history.level.back() == 0.5f && history.newestHeld() == 3.0f, "the newest column is on the right");
    for (int i = 0; i < skin::columns; ++i) history.push(0.0f, 0.0f);
    check(history == skin::History{}, "old columns leave on the left");

    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto e = make("limiter");
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::LimiterEditor*>(standard.get()) != nullptr, "the Limiter's standard window opens unless Field Station is on");
    }
    ui::stationFaces = true;
    std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::RoswellLimiterEditor*>(editor.get());
    check(panel != nullptr, "Roswell Bench opens when Field Station is on");
    if (!panel) { editor.reset(); ui::stationFaces = false; juce::LookAndFeel::setDefaultLookAndFeel(nullptr); return; }
    check(panel->knobCount() == 3 && e->getParameters().size() == 4, "a knob each for Ceiling, Gain and Release, and a switch for True peak");
    for (const float scale : {1.0f, 0.6f}) {
        const auto wanted = stock::station::Board::sizeFor(scale);
        panel->setSize(wanted.x, wanted.y);
        checkStationKnobs(*panel);
        const auto toggle = panel->truePeakButton().getBounds();
        check(panel->getLocalBounds().contains(toggle) && toggle.getHeight() >= 18, "the True peak switch is inside the window");
        for (std::size_t k = 0; k < panel->knobCount(); ++k) check(!panel->knob(k).getBounds().intersects(toggle), "no knob covers the switch");
    }
    panel->truePeakButton().setToggleState(true, juce::sendNotificationSync);
    check(getParam(*e, id::truePeak) == 1.0, "the switch turns True peak on");
    setParam(*e, id::truePeak, 0); panel->refreshFromParameters();
    check(!panel->truePeakButton().getToggleState(), "and follows automation");

    setParam(*e, id::gain, 12); setParam(*e, id::ceiling, -6);
    for (int tick = 0; tick < 30; ++tick) { auto l = sine(1000, 0.5, 1600), r = l; process(*e, l, r); panel->refreshFromParameters(); }
    checkNear(skin::peakDb(panel->bars().level.back()), -6.0, 0.3, "the newest bar is the level going out, at the ceiling");
    check(panel->bars().newestHeld() > 4.0f, "and shows how much was held back");
    for (int tick = 0; tick < skin::columns * skin::ticksPerColumn + 6; ++tick) panel->refreshFromParameters();
    check(panel->bars() == skin::History{}, "the bars empty when no sound arrives");

    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {
        for (const auto& [name, palette] : stationThemes()) {
            ui::applyPalette(palette);
            look.applyCurrentColours();
            panel->setSize(1200, 720);
            panel->sendLookAndFeelChange();
            for (int tick = 0; tick < 130; ++tick) {
                auto l = sine(1000, 0.05 + 0.45 * std::abs(std::sin(tick * 0.11)), 1600), r = l; process(*e, l, r); panel->refreshFromParameters();
            }
            juce::File(directory).createDirectory();
            juce::FileOutputStream out(juce::File(directory).getChildFile("limiter-bench-" + juce::String(name) + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f), out);
        }
        ui::applyPalette(ui::graphitePalette());
        look.applyCurrentColours();
    }
    editor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

static void nightWatchGateTests() {
    namespace skin = stock::nightwatch;
    namespace id = stock::gate;
    check(skin::litSegments(-200.0) == 0 && skin::litSegments(0.0) == skin::segments && skin::litSegments(-40.0) < skin::litSegments(-10.0),
          "a louder level lights more of its meter");
    check(skin::levelToY(0.0) == skin::topY && skin::levelToY(-200.0) == skin::floorY, "the screen runs from silence to full scale");

    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto e = make("gate");
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::GateEditor*>(standard.get()) != nullptr, "the Gate's standard window opens unless Field Station is on");
    }
    ui::stationFaces = true;
    std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::NightWatchGateEditor*>(editor.get());
    check(panel != nullptr, "Night Watch opens for the Gate when Field Station is on");
    if (!panel) { editor.reset(); ui::stationFaces = false; juce::LookAndFeel::setDefaultLookAndFeel(nullptr); return; }
    check(panel->knobCount() == 5 && e->getParameters().size() == 5, "a knob for each of the Gate's settings");
    for (const float scale : {1.0f, 0.6f}) {
        const auto wanted = stock::station::Board::sizeFor(scale);
        panel->setSize(wanted.x, wanted.y);
        checkStationKnobs(*panel);
    }
    const auto run = [&](double amplitude) {
        for (int tick = 0; tick < 10; ++tick) { auto l = sine(1000, amplitude, 1600), r = l; process(*e, l, r); panel->refreshFromParameters(); }
    };
    setParam(*e, id::threshold, -30);
    run(0.5);
    check(panel->gateOpen() && panel->screenHistory().open.back() && panel->meters()[0] > 0.4f && panel->meters()[1] > 0.4f,
          "a loud sound opens the gate and comes out");
    {
        panel->setSize(1200, 720);
        const auto picture = panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f);
        const auto lamp = picture.getPixelAt(1000, 584);   // the bottom lock light of the meter for the level coming in
        check(lamp.getGreen() > 150, "and the meter for it is drawn");
    }
    run(0.002);
    check(!panel->gateOpen() && !panel->screenHistory().open.back() && panel->screenHistory().level.back() > 0.0f,
          "a sound under the threshold shuts it and is still drawn");
    for (int tick = 0; tick < 60; ++tick) panel->refreshFromParameters();
    check(!panel->gateOpen() && panel->meters()[0] == 0.0f && panel->screenHistory().level.back() == 0.0f, "the screen empties when no sound arrives");

    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {
        for (const auto& [name, palette] : stationThemes()) {
            ui::applyPalette(palette);
            look.applyCurrentColours();
            panel->setSize(1200, 720);
            panel->sendLookAndFeelChange();
            for (int tick = 0; tick < 130; ++tick) {
                auto l = sine(1000, (tick / 12) % 2 == 0 ? 0.05 + 0.4 * (tick % 12) / 12.0 : 0.004, 1600), r = l;
                process(*e, l, r); panel->refreshFromParameters();
            }
            juce::File(directory).createDirectory();
            juce::FileOutputStream out(juce::File(directory).getChildFile("night-watch-gate-" + juce::String(name) + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f), out);
        }
        ui::applyPalette(ui::graphitePalette());
        look.applyCurrentColours();
    }
    editor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

static void nightWatchRingTests() {
    namespace id = stock::ringmod;
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto e = make("ringmod");
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::RingModEditor*>(standard.get()) != nullptr, "the Ring Modulator's standard window opens unless Field Station is on");
    }
    ui::stationFaces = true;
    std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::NightWatchRingEditor*>(editor.get());
    check(panel != nullptr, "Night Watch opens for the Ring Modulator when Field Station is on");
    if (!panel) { editor.reset(); ui::stationFaces = false; juce::LookAndFeel::setDefaultLookAndFeel(nullptr); return; }
    check(panel->knobCount() == 4 && e->getParameters().size() == 4, "a knob for each of the Ring Modulator's settings");
    for (const float scale : {1.0f, 0.6f}) {
        const auto wanted = stock::station::Board::sizeFor(scale);
        panel->setSize(wanted.x, wanted.y);
        checkStationKnobs(*panel);
    }
    setParam(*e, id::frequency, 30);
    for (int tick = 0; tick < 10; ++tick) { auto l = sine(1000, 0.5, 1600), r = l; process(*e, l, r); panel->refreshFromParameters(); }
    const auto& shown = panel->screen();
    float loudest = 0;
    for (const float v : shown.wave) loudest = std::max(loudest, std::abs(v));
    check(loudest > 0.05f && shown.beat.back() > 0.05f, "the screens draw the sound that leaves");
    for (int tick = 0; tick < 70; ++tick) panel->refreshFromParameters();
    loudest = 0;
    for (const float v : panel->screen().wave) loudest = std::max(loudest, std::abs(v));
    check(loudest == 0.0f && panel->screen().beat.front() == 0.0f, "the screens empty when no sound arrives");

    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {
        for (const auto& [name, palette] : stationThemes()) {
            ui::applyPalette(palette);
            look.applyCurrentColours();
            panel->setSize(1200, 720);
            panel->sendLookAndFeelChange();
            for (int tick = 0; tick < 70; ++tick) { auto l = sine(400, 0.7, 1600), r = l; process(*e, l, r); panel->refreshFromParameters(); }
            juce::File(directory).createDirectory();
            juce::FileOutputStream out(juce::File(directory).getChildFile("night-watch-ring-" + juce::String(name) + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f), out);
        }
        ui::applyPalette(ui::graphitePalette());
        look.applyCurrentColours();
    }
    editor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

static void timberlineTests() {
    namespace skin = stock::timberline;
    namespace id = stock::saturator;
    namespace dsp = alien::dsp;
    check(skin::timberlineDb(dsp::SaturationCurve::soft, 24.0) < skin::timberlineDb(dsp::SaturationCurve::soft, 6.0),
          "more drive brings the timberline down");
    check(skin::levelToY(0.0) == skin::topY && skin::levelToY(-200.0) == skin::groundY, "the trees run from silence to full scale");

    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto e = make("saturator");
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::SaturatorEditor*>(standard.get()) != nullptr, "the Saturator's standard window opens unless Field Station is on");
    }
    ui::stationFaces = true;
    std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::TimberlineEditor*>(editor.get());
    check(panel != nullptr, "Timberline opens for the Saturator when Field Station is on");
    if (!panel) { editor.reset(); ui::stationFaces = false; juce::LookAndFeel::setDefaultLookAndFeel(nullptr); return; }
    check(panel->knobCount() == 4 && e->getParameters().size() == 5, "four knobs and the Character switches cover the Saturator's settings");
    for (const float scale : {1.0f, 0.6f}) {
        const auto wanted = stock::station::Board::sizeFor(scale);
        panel->setSize(wanted.x, wanted.y);
        checkStationKnobs(*panel);
        for (std::size_t i = 0; i < 3; ++i) {
            const auto button = panel->characterButton(i).getBounds();
            check(panel->getLocalBounds().contains(button) && button.getHeight() >= 18, "each Character switch is inside the window");
            for (std::size_t k = 0; k < panel->knobCount(); ++k) check(!panel->knob(k).getBounds().intersects(button), "no knob covers a switch");
        }
    }
    for (int i = 0; i < 3; ++i) {
        panel->characterButton(static_cast<std::size_t>(i)).onClick();
        check(getParam(*e, id::character) == i && panel->characterButton(static_cast<std::size_t>(i)).getToggleState(), "each switch picks its curve");
    }
    setParam(*e, id::character, 1); panel->refreshFromParameters();
    check(panel->characterButton(1).getToggleState() && !panel->characterButton(2).getToggleState(), "and follows automation");
    for (int tick = 0; tick < 10; ++tick) { auto l = sine(1000, 0.5, 1600), r = l; process(*e, l, r); panel->refreshFromParameters(); }
    check(panel->stand().peak.back() > 0.4f, "a tree grows for the sound coming in");
    for (int tick = 0; tick < 60; ++tick) panel->refreshFromParameters();
    check(panel->stand().peak.front() == 0.0f && panel->stand().peak.back() == 0.0f, "the stand empties when no sound arrives");
    setParam(*e, id::character, 0);

    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {
        for (const auto& [name, palette] : stationThemes()) {
            ui::applyPalette(palette);
            look.applyCurrentColours();
            panel->setSize(1200, 720);
            panel->sendLookAndFeelChange();
            for (int tick = 0; tick < 45; ++tick) {
                auto l = sine(1000, 0.04 + 0.7 * std::abs(std::sin(tick * 0.23)), 1600), r = l;
                process(*e, l, r); panel->refreshFromParameters();
            }
            juce::File(directory).createDirectory();
            juce::FileOutputStream out(juce::File(directory).getChildFile("timberline-" + juce::String(name) + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f), out);
        }
        ui::applyPalette(ui::graphitePalette());
        look.applyCurrentColours();
    }
    editor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

static void cryptidCamTests() {
    namespace skin = stock::cryptidcam;
    namespace id = stock::beatrepeat;
    check(skin::caughtFrames(0.0) == 0 && skin::caughtFrames(0.5) == 8 && skin::caughtFrames(1.0) == 16, "the gate covers that share of the sixteen frames");
    check(skin::frameFor(0.0) == 0 && skin::frameFor(0.999) == 15, "the frames follow the interval");

    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto e = make("beatrepeat");
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::BeatRepeatEditor*>(standard.get()) != nullptr, "Beat Repeat's standard window opens unless Field Station is on");
    }
    ui::stationFaces = true;
    std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::CryptidCamEditor*>(editor.get());
    check(panel != nullptr, "Cryptid Cam opens for Beat Repeat when Field Station is on");
    if (!panel) { editor.reset(); ui::stationFaces = false; juce::LookAndFeel::setDefaultLookAndFeel(nullptr); return; }
    check(panel->knobCount() == 4 && e->getParameters().size() == 4, "a knob for each of Beat Repeat's settings");
    for (const float scale : {1.0f, 0.6f}) {
        const auto wanted = stock::station::Board::sizeFor(scale);
        panel->setSize(wanted.x, wanted.y);
        checkStationKnobs(*panel);
    }
    setParam(*e, id::gate, 0.75f); panel->refreshFromParameters();
    check(panel->caughtShown() == 12 && panel->frameNow() == -1, "the gate sets the caught frames and no frame runs without sound");
    setParam(*e, id::interval, 6);
    { auto l = sine(1000, 0.5, 1600), r = l; process(*e, l, r); panel->refreshFromParameters(); }
    const int first = panel->frameNow();
    for (int tick = 0; tick < 8; ++tick) { auto l = sine(1000, 0.5, 1600), r = l; process(*e, l, r); }
    panel->refreshFromParameters();
    check(first == 0 && panel->frameNow() == 2, "the current frame moves along the bar with the sound");
    for (int tick = 0; tick < 10; ++tick) panel->refreshFromParameters();
    check(panel->frameNow() == -1, "and goes out when no sound arrives");

    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {
        setParam(*e, id::gate, 0.5f);
        for (const auto& [name, palette] : stationThemes()) {
            ui::applyPalette(palette);
            look.applyCurrentColours();
            panel->setSize(1200, 720);
            panel->sendLookAndFeelChange();
            for (int tick = 0; tick < 12; ++tick) { auto l = sine(1000, 0.5, 1600), r = l; process(*e, l, r); panel->refreshFromParameters(); }
            juce::File(directory).createDirectory();
            juce::FileOutputStream out(juce::File(directory).getChildFile("cryptid-cam-" + juce::String(name) + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f), out);
        }
        ui::applyPalette(ui::graphitePalette());
        look.applyCurrentColours();
    }
    editor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

// The checks every face of the shared layout gets: it opens only when Field Station is on, its knobs and switches fit
// at both window sizes, and its picture is saved when asked for.
template <typename Face, typename Standard, typename Checks>
static void drawnFaceTest(const char* effectId, const char* snapshot, std::size_t knobCount, std::size_t switchCount, Checks checks) {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto e = make(effectId);
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(e->createEditorAndMakeActive());
        check(dynamic_cast<Standard*>(standard.get()) != nullptr, std::string(effectId) + ": the standard window opens unless Field Station is on");
    }
    ui::stationFaces = true;
    std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
    auto* panel = dynamic_cast<Face*>(editor.get());
    check(panel != nullptr, std::string(effectId) + ": its face opens when Field Station is on");
    if (!panel) { editor.reset(); ui::stationFaces = false; juce::LookAndFeel::setDefaultLookAndFeel(nullptr); return; }
    check(panel->knobCount() == knobCount && panel->switchCount() == switchCount, std::string(effectId) + ": its knobs and switches");
    for (const float scale : {1.0f, 0.6f}) {
        const auto wanted = stock::station::Board::sizeFor(scale);
        panel->setSize(wanted.x, wanted.y);
        checkStationKnobs(*panel);
        for (std::size_t i = 0; i < panel->switchCount(); ++i) {
            const auto button = panel->switchButton(i).getBounds();
            check(panel->getLocalBounds().contains(button) && button.getHeight() >= 18, std::string(effectId) + ": each switch is inside the window");
            for (std::size_t k = 0; k < panel->knobCount(); ++k) check(!panel->knob(k).getBounds().intersects(button), "no knob covers a switch");
            for (std::size_t j = 0; j < i; ++j) check(!panel->switchButton(j).getBounds().intersects(button), "no switch covers another");
        }
    }
    panel->setSize(1200, 720);
    checks(*e, *panel);
    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {
        for (const auto& [name, palette] : stationThemes()) {
            ui::applyPalette(palette);
            look.applyCurrentColours();
            panel->sendLookAndFeelChange();
            panel->refreshFromParameters();
            juce::File(directory).createDirectory();
            juce::FileOutputStream out(juce::File(directory).getChildFile(juce::String(snapshot) + "-" + juce::String(name) + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f), out);
        }
        ui::applyPalette(ui::graphitePalette());
        look.applyCurrentColours();
    }
    editor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

static void signalReturnTests() {
    namespace id = stock::delay;
    check(stock::signalreturn::echoes(0.0).size() == 1 && stock::signalreturn::echoes(0.5).size() > 3
              && stock::signalreturn::echoes(0.95).size() == stock::signalreturn::mostEchoes, "more feedback draws more repeats");
    drawnFaceTest<stock::SignalReturnEditor, stock::DelayEditor>("delay", "signal-return", 4, 3, [](stock::Effect& e, stock::SignalReturnEditor& panel) {
        namespace id = stock::delay;
        panel.switchButton(2).setToggleState(true, juce::sendNotificationSync);
        check(getParam(e, id::pingPong) == 1.0, "the Ping-pong switch turns it on");
        panel.switchButton(0).setToggleState(true, juce::sendNotificationSync);
        panel.refreshFromParameters();
        check(getParam(e, id::sync) == 1.0 && panel.switchButton(1).isEnabled(), "Sync hands the time to the tempo");
        const double before = getParam(e, id::division);
        panel.switchButton(1).onClick();
        panel.refreshFromParameters();
        check(getParam(e, id::division) == before + 1.0, "the note value button goes to the next value");
    });
}

static void sheetOneTests() {
    check(stock::chamber::tail({}).front() > stock::chamber::tail({}).back(), "the chamber's tail dies away");
    check(stock::chamber::tail(std::vector<float>(240, 0.25f)).back() == 1.0f, "a loaded response is drawn from its own samples");
    check(stock::mothershippa::speakers(0) == 1 && stock::mothershippa::speakers(2) == 4 && stock::mothershippa::speakers(3) == 2, "a speaker drawn for each in the cabinet");
    check(stock::meteorshower::streaks(1.0) > stock::meteorshower::streaks(0.0), "more density draws more streaks");
    check(stock::landinglock::classes(9, 1, 0) == stock::landinglock::classes(0, 0, 0), "A minor allows the notes of C major");
    drawnFaceTest<stock::ChamberEditor, stock::ConvolutionEditor>("convolution", "chamber", 3, 0, [](stock::Effect&, stock::ChamberEditor&) {});
    drawnFaceTest<stock::MothershipPaEditor, stock::CabinetAmpEditor>("cabinet", "mothership-pa", 6, 0, [](stock::Effect&, stock::MothershipPaEditor&) {});
    drawnFaceTest<stock::MeteorShowerEditor, stock::GrainDelayEditor>("graindelay", "meteor-shower", 4, 0, [](stock::Effect&, stock::MeteorShowerEditor&) {});
    drawnFaceTest<stock::LandingLockEditor, stock::PitchCorrectEditor>("pitchcorrect", "landing-lock", 4, 1, [](stock::Effect& e, stock::LandingLockEditor& panel) {
        panel.switchButton(0).onClick();
        check(getParam(e, stock::pitchcorrect::source) == 1.0, "the source button switches to the project scale");
        panel.switchButton(0).onClick();
        for (int tick = 0; tick < 40; ++tick) { auto l = sine(452, 0.5, 1600), r = l; process(e, l, r); panel.refreshFromParameters(); }
        check(panel.notes().heard.back() > 0.0f && std::abs(panel.notes().landing.back() - 69.0f) < 0.01f, "a slightly sharp A is shown landing on A");
    });
}

static void lastOfSheetOneTests() {
    check(stock::craterforge::rings(12.0) > stock::craterforge::rings(-12.0), "more boom spreads more rings");
    dsp::LiveDenoiser::Profile quiet;
    quiet.magnitudes[0].fill(0.0f);
    check(stock::radiosweep::floor(quiet)[10] == 0.0f, "no noise learned draws no noise");
    quiet.magnitudes[0].fill(0.5f);
    check(stock::radiosweep::floor(quiet)[10] == 1.0f, "learned noise is drawn from its own bins");
    drawnFaceTest<stock::CraterForgeEditor, stock::DrumBusEditor>("drumbus", "crater-forge", 11, 0, [](stock::Effect& e, stock::CraterForgeEditor& panel) {
        setParam(e, stock::drumbus::threshold, -30.0f);
        auto l = sine(200, 0.9, 4800), r = l;
        process(e, l, r);
        panel.refreshFromParameters();
        check(panel.heldShown() > 1.0f, "a loud hit shows gain held back");
    });
    drawnFaceTest<stock::RadioSweepEditor, stock::DenoiseEditor>("denoise", "radio-sweep", 3, 3, [](stock::Effect& e, stock::RadioSweepEditor& panel) {
        panel.switchButton(1).setToggleState(true, juce::sendNotificationSync);
        check(getParam(e, stock::denoise::noiseOnly) == 1.0, "the Noise only switch turns it on");
        panel.switchButton(1).setToggleState(false, juce::sendNotificationSync);
        check(!panel.switchButton(2).isEnabled(), "there is nothing to forget before anything is learned");
    });
    drawnFaceTest<stock::OrbitDeckEditor, stock::LooperEditor>("looper", "orbit-deck", 6, 18, [](stock::Effect& e, stock::OrbitDeckEditor& panel) {
        panel.switchButton(0).setState(juce::Button::buttonDown);
        check(e.parameters.getParameter(stock::looper::record[0])->getValue() > 0.5f, "Record is pressed while the button is held");
        panel.switchButton(0).setState(juce::Button::buttonNormal);
        check(e.parameters.getParameter(stock::looper::record[0])->getValue() < 0.5f, "and released with it");
        const auto before = e.parameters.getParameter(stock::looper::snap)->getValue();
        panel.switchButton(17).onClick();
        check(e.parameters.getParameter(stock::looper::snap)->getValue() != before, "the snap button changes the snap");
    });
}

static void sheetTwoTests() {
    drawnFaceTest<stock::PhaseRingsEditor, stock::PhaserEditor>("phaser", "phase-rings", 4, 0, [](stock::Effect&, stock::PhaseRingsEditor&) {});
    drawnFaceTest<stock::JetWakeEditor, stock::FlangerEditor>("flanger", "jet-wake", 4, 0, [](stock::Effect&, stock::JetWakeEditor&) {});
    drawnFaceTest<stock::TractorSweepEditor, stock::AutoFilterEditor>("autofilter", "tractor-sweep", 6, 3, [](stock::Effect&, stock::TractorSweepEditor&) {});
    drawnFaceTest<stock::TreeLineEditor, stock::SoftClipEditor>("softclip", "tree-line", 4, 0, [](stock::Effect&, stock::TreeLineEditor&) {});
    drawnFaceTest<stock::ThreeMoonsEditor, stock::MultibandEditor>("multiband", "three-moons", 8, 0, [](stock::Effect& e, stock::ThreeMoonsEditor& panel) {
        setParam(e, stock::multiband::low, -40.0f);
        setParam(e, stock::multiband::mid, -40.0f);
        setParam(e, stock::multiband::high, -40.0f);
        auto l = sine(200, 0.9, 4800), r = l;
        process(e, l, r);
        panel.refreshFromParameters();
        check(panel.heldShown() > 1.0f, "a loud signal shows gain held back");
    });
    drawnFaceTest<stock::WhisperTrapEditor, stock::DeEsserEditor>("deesser", "whisper-trap", 4, 0, [](stock::Effect& e, stock::WhisperTrapEditor& panel) {
        setParam(e, stock::deesser::threshold, -40.0f);
        auto l = sine(8000, 0.9, 4800), r = l;
        process(e, l, r);
        panel.refreshFromParameters();
        check(panel.heldShown() > 1.0f, "a loud signal shows gain held back");
    });
    drawnFaceTest<stock::ImpactEditor, stock::TransientEditor>("transient", "impact", 4, 0, [](stock::Effect&, stock::ImpactEditor&) {});
    drawnFaceTest<stock::DopplerEditor, stock::FrequencyShifterEditor>("freqshift", "doppler", 4, 0, [](stock::Effect&, stock::DopplerEditor&) {});
    drawnFaceTest<stock::ReactorCoreEditor, stock::OverdriveEditor>("overdrive", "reactor-core", 5, 0, [](stock::Effect&, stock::ReactorCoreEditor&) {});
    drawnFaceTest<stock::WideArrayEditor, stock::StereoImagerEditor>("imager", "wide-array", 3, 0, [](stock::Effect&, stock::WideArrayEditor&) {});
}

static void roswellUtilityTests() {
    namespace skin = stock::roswellbench::utility_bench;
    namespace id = stock::utility;
    check(skin::litSegments(0.0f) == 0 && skin::litSegments(1.0f) == skin::segments && skin::litSegments(0.25f) < skin::litSegments(0.5f),
          "a louder side lights more of its meter");

    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto e = make("utility");
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::UtilityEditor*>(standard.get()) != nullptr, "the Utility's standard window opens unless Field Station is on");
    }
    ui::stationFaces = true;
    std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::RoswellUtilityEditor*>(editor.get());
    check(panel != nullptr, "Roswell Bench opens for the Utility when Field Station is on");
    if (!panel) { editor.reset(); ui::stationFaces = false; juce::LookAndFeel::setDefaultLookAndFeel(nullptr); return; }
    check(panel->knobCount() == 3 && e->getParameters().size() == 6, "knobs for Gain, Balance and Width, switches for the other three");
    for (const float scale : {1.0f, 0.6f}) {
        const auto wanted = stock::station::Board::sizeFor(scale);
        panel->setSize(wanted.x, wanted.y);
        checkStationKnobs(*panel);
        for (std::size_t i = 0; i < 3; ++i) {
            const auto button = panel->switchButton(i).getBounds();
            check(panel->getLocalBounds().contains(button) && button.getHeight() >= 18, "each switch is inside the window");
            for (std::size_t k = 0; k < panel->knobCount(); ++k) check(!panel->knob(k).getBounds().intersects(button), "no knob covers a switch");
            for (std::size_t j = 0; j < i; ++j) check(!panel->switchButton(j).getBounds().intersects(button), "no switch covers another");
        }
    }
    const std::array<const char*, 3> ids{id::invertLeft, id::invertRight, id::mono};
    for (std::size_t i = 0; i < ids.size(); ++i) {
        panel->switchButton(i).setToggleState(true, juce::sendNotificationSync);
        check(getParam(*e, ids[i]) == 1.0, "each switch turns its setting on");
        setParam(*e, ids[i], 0); panel->refreshFromParameters();
        check(!panel->switchButton(i).getToggleState(), "and follows automation");
    }
    setParam(*e, id::balance, 1);
    for (int tick = 0; tick < 10; ++tick) { auto l = sine(1000, 0.5, 1600), r = l; process(*e, l, r); panel->refreshFromParameters(); }
    check(panel->meters()[1] > 0.3f && panel->meters()[0] < 0.05f, "with the balance hard right only the right meter moves");
    for (int tick = 0; tick < 60; ++tick) panel->refreshFromParameters();
    check(panel->meters()[0] == 0.0f && panel->meters()[1] == 0.0f, "the meters fall when no sound arrives");
    setParam(*e, id::balance, 0);

    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {
        for (const auto& [name, palette] : stationThemes()) {
            ui::applyPalette(palette);
            look.applyCurrentColours();
            panel->setSize(1200, 720);
            panel->sendLookAndFeelChange();
            for (int tick = 0; tick < 6; ++tick) { auto l = sine(1000, 0.5, 1600), r = sine(1000, 0.2, 1600); process(*e, l, r); panel->refreshFromParameters(); }
            juce::File(directory).createDirectory();
            juce::FileOutputStream out(juce::File(directory).getChildFile("utility-bench-" + juce::String(name) + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f), out);
        }
        ui::applyPalette(ui::graphitePalette());
        look.applyCurrentColours();
    }
    editor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

static void saucerBayWindowTests() {
    namespace skin = stock::saucerbay;
    namespace id = stock::filter;
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto e = make("filter");
    auto& effect = static_cast<stock::FilterEffect&>(*e);
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::FilterEditor*>(standard.get()) != nullptr, "the Filter's standard window opens unless Field Station is on");
    }
    {
        prefs::Appearance chosen;
        chosen.stationFaces = true;
        chosen.theme = prefs::ThemeId::highContrast;
        ui::stationFaces = prefs::showsStationFaces(chosen);
        std::unique_ptr<juce::AudioProcessorEditor> plain(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::FilterEditor*>(plain.get()) != nullptr, "High contrast keeps the Filter's standard window, also with Field Station on");
        chosen.theme = prefs::ThemeId::graphite;
        ui::stationFaces = prefs::showsStationFaces(chosen);
        check(ui::stationFaces, "any other theme shows the face once Field Station is on");
    }
    std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::SaucerBayEditor*>(editor.get());
    check(panel != nullptr, "Saucer Bay opens when Field Station is on");
    if (!panel) { editor.reset(); ui::stationFaces = false; juce::LookAndFeel::setDefaultLookAndFeel(nullptr); return; }

    // The same controls as the standard window, on the same settings.
    check(panel->knobCount() == 4 && e->getParameters().size() == 6, "the Filter's four knobs, and its two choosers for Mode and Slope");
    const std::array<const char*, 4> knobIds{id::cutoff, id::resonance, id::mix, id::output};
    const std::array<const char*, 4> knobNames{"Cutoff", "Resonance", "Mix", "Level"};
    for (std::size_t k = 0; k < panel->knobCount() && k < 4; ++k) {
        check(&panel->knob(k).parameter() == e->parameters.getParameter(knobIds[k]), std::string("a knob is on its own setting: ") + knobNames[k]);
        check(panel->knob(k).slider.getName() == knobNames[k], std::string("and carries its name: ") + knobNames[k]);
    }
    for (const auto& [k, value] : std::initializer_list<std::pair<std::size_t, double>>{{0, 2500.0}, {1, 3.0}, {2, 0.4}, {3, -6.0}}) {
        panel->knob(k).slider.setValue(value, juce::sendNotificationSync);
        checkNear(getParam(*e, knobIds[k]), value, std::abs(value) * 1e-3, std::string("turning a knob changes its setting: ") + knobNames[k]);
    }
    const auto shownText = [&](std::size_t k) { return panel->knob(k).slider.getTextFromValue(panel->knob(k).slider.getValue()); };
    check(shownText(0) == "2.50 kHz" && shownText(1) == "3.00" && shownText(2) == "40 %" && shownText(3) == "-6.0 dB",
          "the values read as in the standard window: " + (shownText(0) + ", " + shownText(1) + ", " + shownText(2) + ", " + shownText(3)).toStdString());
    auto &mode = panel->modeBox(), &slope = panel->slopeBox();
    check(mode.getNumItems() == 4 && slope.getNumItems() == 2, "Mode has its four choices and Slope its two");
    check(mode.getTitle() == "Filter mode" && slope.getTitle() == "Filter slope", "the choosers have the titles of the standard window's");
    for (int i = 0; i < 4; ++i) check(mode.getItemText(i) == id::modeNames()[i], "a mode has the name the standard window gives it");
    for (int i = 0; i < 2; ++i) check(slope.getItemText(i) == id::slopeNames()[i], "and so has a slope");
    check(mode.getSelectedItemIndex() == 0 && slope.getSelectedItemIndex() == 0, "they show a new Filter's low-pass at 12 dB/oct");
    mode.setSelectedItemIndex(2, juce::sendNotificationSync);
    slope.setSelectedItemIndex(1, juce::sendNotificationSync);
    check(getParam(*e, id::mode) == 2.0 && getParam(*e, id::slope) == 1.0 && effect.settings().mode == dsp::FilterMode::bandPass && effect.settings().steep, "choosing a mode and a slope sets the Filter");
    setParam(*e, id::mode, 1); setParam(*e, id::slope, 0);
    panel->refreshFromParameters();
    check(mode.getSelectedItemIndex() == 1 && slope.getSelectedItemIndex() == 0, "the choosers follow automation too");
    check(mode.getWantsKeyboardFocus() && slope.getWantsKeyboardFocus(), "and can be reached from the keyboard");

    auto& scope = panel->response();
    const auto set = [&](int m, bool steep, double hz, double q) {
        setParam(*e, id::mode, m); setParam(*e, id::slope, steep ? 1 : 0); setParam(*e, id::cutoff, hz); setParam(*e, id::resonance, q);
        panel->refreshFromParameters();
    };
    auto* cutoff = e->parameters.getParameter(id::cutoff);
    auto* resonance = e->parameters.getParameter(id::resonance);
    check(scope.getTitle().isNotEmpty() && scope.getTooltip() == locale::tr(locale::Id::bayHint), "the scope says what it is and how to use it");

    // The standard window's curve, to compare the drag with.
    auto other = make("filter");
    ui::stationFaces = false;
    std::unique_ptr<juce::AudioProcessorEditor> standardEditor(other->createEditorAndMakeActive());
    ui::stationFaces = true;
    auto* standard = dynamic_cast<stock::FilterEditor*>(standardEditor.get());
    check(standard != nullptr, "a second Filter opens the standard window for comparison");

    for (const float scale : {1.0f, 0.6f}) {
        const std::string size = scale < 1.0f ? " (smallest window)" : "";
        const auto wanted = stock::station::Board::sizeFor(scale);
        panel->setSize(wanted.x, wanted.y);
        checkStationKnobs(*panel);
        const auto window = panel->getLocalBounds();
        check(window.contains(scope.getBounds()) && window.contains(mode.getBounds()) && window.contains(slope.getBounds()), "the scope and the choosers are inside the window" + size);
        check(mode.getHeight() >= 20 && slope.getHeight() >= 20 && mode.getWidth() >= 120 && slope.getWidth() >= 120, "a chooser is large enough to press" + size);
        check(!mode.getBounds().intersects(slope.getBounds()) && !mode.getBounds().intersects(scope.getBounds()) && !slope.getBounds().intersects(scope.getBounds()), "the choosers and the scope are apart" + size);
        for (std::size_t k = 0; k < panel->knobCount(); ++k) {
            const auto r = panel->knob(k).getBounds();
            check(!r.intersects(scope.getBounds()) && !r.intersects(mode.getBounds()) && !r.intersects(slope.getBounds()), "no knob covers the scope or a chooser" + size);
            for (const auto& part : {skin::display, skin::readout, skin::reading, skin::hintArea, skin::footArea})
                check(!r.toFloat().intersects(part * scale), "no knob covers a screen, the hint or the line at the foot" + size);
            for (const auto& word : skin::words) check(!r.toFloat().intersects(word.area * scale), "no knob covers a word" + size);
        }

        // The saucer is where the settings say, on the board and on the scope itself.
        for (const auto& [m, steep, hz, q] : {std::tuple{0, false, 1200.0, 0.7071}, std::tuple{0, true, 300.0, 6.0}, std::tuple{1, false, 9000.0, 2.0}, std::tuple{2, false, 60.0, 9.0}, std::tuple{3, true, 2000.0, 1.0}}) {
            set(m, steep, hz, q);
            const auto wantedPlace = skin::contactPlace(effect.settings(), effect.currentSampleRate());
            checkNear(panel->contactPlace().getDistanceFrom(wantedPlace), 0.0, 1e-3, "the saucer is where the cutoff and the resonance put it" + size);
            const auto onScope = (wantedPlace - skin::glass.getPosition()) * scale;
            checkNear(scope.handlePosition().getDistanceFrom(onScope), 0.0, 0.01, "and that is where it can be taken hold of" + size);
            check(scope.hitTest(juce::roundToInt(onScope.x), juce::roundToInt(onScope.y)), "the saucer can be clicked" + size);
        }
        check(!scope.hitTest(3, 3) && !scope.hitTest(scope.getWidth() - 3, scope.getHeight() - 3), "the corners of the glass, outside the scope, do nothing" + size);

        // Dragging: sideways for the cutoff, up and down for the resonance, exactly as on the standard curve.
        const auto drag = [](stock::FilterCurve& curve, juce::Point<float> from, juce::Point<float> to) {
            curve.mouseDown(mouseAt(curve, from, from));
            curve.mouseDrag(mouseAt(curve, to, from));
            curve.mouseUp(mouseAt(curve, to, from));
        };
        set(0, false, 1000.0, 0.7071);
        const float before = resonance->getValue();
        const auto area = scope.plot();
        const auto from = scope.handlePosition();
        const float rise = std::round(0.25f * area.getHeight());   // a drag is counted in whole pixels
        const juce::Point<float> to(area.getX() + stock::eqmap::frequencyToX(2000.0, area.getWidth()), from.y - rise);
        drag(scope, from, to);
        panel->refreshFromParameters();
        checkNear(getParam(*e, id::cutoff), 2000.0, 2.0, "dragging the saucer sideways sets the cutoff" + size);
        checkNear(resonance->getValue(), before + rise / area.getHeight(), 2e-3, "dragging it up raises the resonance, by the share of the scale's height it moved" + size);
        checkNear(scope.handlePosition().x, to.x, 0.05, "the saucer stays under the pointer's place across the scope" + size);
        check(scope.handlePosition().y < from.y - 1.0f, "and rises with the peak" + size);
        if (standard != nullptr) {
            auto& curve = standard->response();
            setParam(*other, id::cutoff, 1000.0); setParam(*other, id::resonance, 0.7071);
            const auto start = curve.handlePosition();
            const auto whole = curve.getLocalBounds().toFloat();
            drag(curve, start, {stock::eqmap::frequencyToX(2000.0, whole.getWidth()), start.y - std::round(rise / area.getHeight() * whole.getHeight())});
            checkNear(getParam(*e, id::cutoff), getParam(*other, id::cutoff), 2.0, "the same drag on the standard curve gives the same cutoff" + size);
            checkNear(resonance->getValue(), other->parameters.getParameter(id::resonance)->getValue(), 0.5f / whole.getHeight() + 1e-4f, "and the same resonance, to the nearest pixel of its scale" + size);
        }
        drag(scope, scope.handlePosition(), {area.getX() - 40.0f * scale, scope.handlePosition().y});
        checkNear(getParam(*e, id::cutoff), 20.0, 0.01, "dragged past the end of the scale, the cutoff stops at 20 Hz" + size);
        const float beforeWheel = resonance->getValue();
        scope.mouseWheelMove(mouseAt(scope, area.getCentre(), area.getCentre()), {0.0f, 0.5f, false, false, false});
        check(resonance->getValue() > beforeWheel + 0.05f, "the wheel over the scope changes the resonance" + size);
        scope.mouseDoubleClick(mouseAt(scope, area.getCentre(), area.getCentre(), 2));
        checkNear(cutoff->getValue(), cutoff->getDefaultValue(), 1e-6, "a double-click puts the cutoff back" + size);
        checkNear(resonance->getValue(), resonance->getDefaultValue(), 1e-6, "and the resonance" + size);
    }
    panel->setSize(1200, 720);

    // The picture follows every control, also when automation moves it.
    const auto shot = [&] { panel->refreshFromParameters(); return panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f); };
    const auto differs = [](const juce::Image& a, const juce::Image& b, juce::Rectangle<float> part) {
        const auto r = part.toNearestInt();
        for (int y = r.getY(); y < r.getBottom(); ++y) for (int x = r.getX(); x < r.getRight(); ++x) if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return true;
        return false;
    };
    const auto scale = skin::plot.reduced(4.0f);
    set(0, false, 1000.0, 0.7071);
    const auto first = shot();
    setParam(*e, id::cutoff, 3000.0);
    const auto moved = shot();
    check(differs(first, moved, scale), "the scope follows Cutoff");
    check(differs(first, moved, skin::cutoffArea), "and so does the read-out");
    check(differs(first, moved, skin::footArea), "and the line at the foot");
    check(!differs(first, moved, skin::valueArea(0)), "the peak does not change with the cutoff");
    setParam(*e, id::resonance, 5.0);
    const auto rung = shot();
    check(differs(moved, rung, scale) && differs(moved, rung, skin::valueArea(0)) && differs(moved, rung, skin::valueArea(1)), "the scope and both figures follow Resonance");
    check(!differs(moved, rung, skin::cutoffArea) && !differs(moved, rung, skin::footArea), "which leaves the cutoff's figures alone");
    setParam(*e, id::mode, 1);
    const auto high = shot();
    check(differs(rung, high, scale), "the curve follows Mode");
    setParam(*e, id::slope, 1);
    const auto steepShot = shot();
    check(differs(high, steepShot, scale), "and Slope");
    setParam(*e, id::mix, 0.3); setParam(*e, id::output, 4.0);
    check(!differs(steepShot, shot(), skin::glass), "Mix and Level are not part of the curve, as in the standard window");
    const auto later = shot();
    check(!differs(later, shot(), {0.0f, 0.0f, 1200.0f, 720.0f}), "with nothing changed, the picture stays as it is");

    // Spanish: the names change while the window is open, and still fit at the smallest size.
    const auto english = shot();
    locale::setLanguage(locale::Language::spanish);
    panel->refreshFromParameters();
    check(panel->knob(0).slider.getName() == "Corte" && panel->knob(1).slider.getName() == "Resonancia" && panel->knob(2).slider.getName() == "Mezcla" && panel->knob(3).slider.getName() == "Nivel", "the knobs have their Spanish names");
    check(mode.getItemText(0) == "Paso bajo" && mode.getItemText(3) == "Elimina banda" && mode.getSelectedItemIndex() == 1, "the modes have theirs, and the choice is kept");
    check(mode.getTitle() == "Filter mode" && slope.getTitle() == "Filter slope", "the choosers keep their titles");
    check(scope.getTooltip() == locale::tr(locale::Id::bayHint) && scope.getTooltip().startsWith("Arrastra"), "the scope's hint is in Spanish");
    const auto spanish = shot();
    check(differs(english, spanish, skin::hintArea) && differs(english, spanish, skin::footArea) && differs(english, spanish, {40.0f, 110.0f, 262.0f, 26.0f}), "the hint, the line at the foot and the headings are redrawn in Spanish");
    for (const float size : {1.0f, 0.6f}) {
        const auto wanted = stock::station::Board::sizeFor(size);
        panel->setSize(wanted.x, wanted.y);
        for (std::size_t k = 0; k < panel->knobCount(); ++k) {   // the look draws a name in its cell and 8 px to each side
            const auto r = panel->knob(k).getBounds();
            const auto& slider = panel->knob(k).slider;
            const auto lettering = stock::station::lettering(stock::station::KnobLook::nameSize(static_cast<float>(r.getWidth()), static_cast<float>(r.getHeight() - slider.getTextBoxHeight())));
            check(juce::GlyphArrangement::getStringWidth(lettering, slider.getName().toUpperCase()) <= static_cast<float>(r.getWidth()), "a knob's whole Spanish name is shown: " + slider.getName().toStdString());
        }
    }
    panel->setSize(1200, 720);
    locale::setLanguage(locale::Language::english);
    panel->refreshFromParameters();
    check(panel->knob(0).slider.getName() == "Cutoff" && mode.getItemText(0) == "Low-pass", "and back in English");

    const auto frame = [&] { return shot().getPixelAt(panel->getWidth() / 4, panel->getHeight() - 12); };
    const auto graphite = frame();
    ui::applyPalette(ui::outrunSynthwavePalette());
    check(frame() != graphite, "the metal takes the new theme's tint");
    check(panel->knob(0).slider.findColour(juce::Slider::rotarySliderFillColourId) == skin::lamp(), "the knobs take the new theme's colour");
    ui::applyPalette(ui::graphitePalette());
    panel->refreshFromParameters();

    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {   // pictures of every theme, for a person to look at
        juce::File(directory).createDirectory();
        const auto save = [&](const juce::String& name) {
            juce::FileOutputStream out(juce::File(directory).getChildFile("saucerbay-" + name + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(shot(), out);
        };
        setParam(*e, id::mix, 1.0); setParam(*e, id::output, 0.0);
        set(0, false, 1200.0, 2.5);
        for (const auto& [name, palette] : stationThemes()) {
            ui::applyPalette(palette);
            look.applyCurrentColours();
            panel->sendLookAndFeelChange();
            save(name);
        }
        ui::applyPalette(ui::graphitePalette());
        look.applyCurrentColours();
        panel->sendLookAndFeelChange();
        set(0, false, 1000.0, 0.7071); save("new");
        set(1, true, 300.0, 6.0); save("high-pass-steep");
        set(2, false, 4000.0, 3.0); save("band-pass");
        set(3, false, 800.0, 1.0); save("notch");
        set(0, true, 20.0, 10.0); save("lowest-and-loudest");
        set(1, false, 20000.0, 0.5); save("highest");
        locale::setLanguage(locale::Language::spanish);
        set(0, false, 1200.0, 2.5); save("spanish");
        panel->setSize(720, 432); save("spanish-small");
        locale::setLanguage(locale::Language::english);
        set(0, true, 2500.0, 4.0); save("small");
    }
    editor.reset();
    standardEditor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

// ---- Saucer Bay for the Chorus: two craft in orbit ----------------------------------------------------------------
static void bayOrbitTests() {
    namespace skin = stock::bayorbit;
    namespace id = stock::chorus;
    using Engine = dsp::StereoChorus;
    const auto with = [](double hz, double depth, double mix) { skin::Settings s; s.rateHz = hz; s.depth = depth; s.mix = mix; return s; };
    const auto named = [](const skin::Settings& s) { return " (rate " + std::to_string(s.rateHz) + " Hz, depth " + std::to_string(s.depth) + ", mix " + std::to_string(s.mix) + ")"; };
    const auto chorusWith = [](const skin::Settings& s) {
        auto e = make("chorus");
        setParam(*e, id::rate, s.rateHz); setParam(*e, id::depth, s.depth); setParam(*e, id::mix, s.mix);
        return e;
    };
    const juce::Point<float> planet{skin::centreX, skin::centreY};

    // The figures come from the Chorus itself.
    checkNear(skin::centreMs, Engine::centreSeconds * 1000.0, 1e-9, "the middle orbit is the Chorus's own middle delay");
    checkNear(skin::reachMs, Engine::swingSeconds * 1000.0, 1e-9, "and the widest swing is its own");
    check(Engine::tailSeconds >= Engine::centreSeconds + Engine::swingSeconds, "the longest delay is inside the tail the Chorus reports");
    const auto usual = with(0.8, 0.5, 0.35);
    checkNear(skin::swingMs(usual), 4.0, 1e-9, "Swing is how far Depth moves a voice each way");
    checkNear(skin::closestMs(usual), 16.0, 1e-9, "the closest pass is the middle less the swing");
    checkNear(skin::farthestMs(usual), 24.0, 1e-9, "and the farthest is the middle and the swing");
    checkNear(skin::tripSeconds(usual), 1.25, 1e-9, "one trip round takes one turn of Rate");
    checkNear(skin::swingMs(with(0.8, 0.0, 0.35)), 0.0, 1e-9, "without Depth nothing swings");
    const auto tidied = skin::tidy(with(90.0, -3.0, 7.0));
    check(tidied.rateHz == 5.0 && tidied.depth == 0.0 && tidied.mix == 1.0, "settings outside the Chorus's range are drawn as the Chorus hears them");
    check(skin::same(usual, with(0.8, 0.5, 0.35)) && !skin::same(usual, with(0.8, 0.5, 0.36)), "the window knows when a setting changed");

    // Where a craft is: as far out as its voice is late, and a quarter of a trip apart.
    for (const auto& s : {usual, with(2.0, 1.0, 1.0), with(0.05, 0.2, 0.5)})
        for (const double turn : {0.0, 0.1, 0.25, 0.6, 0.875}) {
            checkNear(skin::delayMs(s, turn, 0), 20.0 + 8.0 * s.depth * std::sin(2.0 * dsp::pi * turn), 1e-9, "the left voice is late by the middle delay and its swing" + named(s));
            checkNear(skin::delayMs(s, turn, 1), 20.0 + 8.0 * s.depth * std::cos(2.0 * dsp::pi * turn), 1e-9, "the right voice by its own" + named(s));
            checkNear(skin::delayMs(s, turn, 1), skin::delayMs(s, turn + 0.25, 0), 1e-9, "the right voice is a quarter of a trip ahead of the left" + named(s));
            for (const int voice : {0, 1}) {
                const auto place = skin::craftPlace(s, turn, voice);
                const double across = (place.x - planet.x) / skin::pixelsPerMs, up = (planet.y - place.y) / (skin::pixelsPerMs * skin::tilt);
                checkNear(std::hypot(across, up), skin::delayMs(s, turn, voice), 1e-3, "a craft is as far from the planet as its voice is late" + named(s));
                checkNear(skin::craftPlace(s, turn, voice).getDistanceFrom(skin::orbitPlace(skin::delayMs(s, turn, voice), skin::craftTurn(turn, voice))), 0.0, 1e-4, "and that is a place on its orbit");
                check(skin::glass.reduced(skin::craftRadius).contains(place), "a craft and its light stay on the glass" + named(s));
                check(place.getDistanceFrom(planet) > skin::planetRadius + 6.0f, "and clear of the planet" + named(s));
            }
            checkNear(skin::craftTurn(turn, 1) - skin::craftTurn(turn, 0), 0.25, 1e-12, "the two craft are a quarter of the way round from each other");
        }
    checkNear(skin::craftPlace(usual, 0.25, 0).x, planet.x + skin::pixelsPerMs * 24.0, 1e-3, "a quarter of a trip in, the left craft is at its farthest, out to the right");
    checkNear(skin::craftPlace(usual, 0.75, 0).x, planet.x - skin::pixelsPerMs * 16.0, 1e-3, "and three quarters in at its closest, on the other side");
    checkNear(skin::craftPlace(with(0.8, 0.0, 0.35), 0.3, 0).getDistanceFrom(skin::orbitPlace(20.0, 0.3)), 0.0, 1e-4, "without Depth the orbit is the 20 ms circle");
    check(skin::orbitPlace(skin::highestMs, 0.25).x + skin::craftRadius < skin::glass.getRight() && skin::orbitPlace(skin::highestMs, 0.75).x - skin::craftRadius > skin::glass.getX(), "the widest orbit is on the glass");
    checkNear(skin::lowestMs, 12.0, 1e-9, "the nearest ring is the shortest delay the Chorus can have");
    checkNear(skin::highestMs, 28.0, 1e-9, "and the outer ring the longest");

    // The small screen: across for the left voice, up for the right.
    const auto& plot = skin::pairPlot;
    checkNear(skin::pairPlace(with(1.0, 1.0, 1.0), 0.25).x, plot.getRight(), 1e-3, "the dot is at the right edge when the left voice is at its latest");
    checkNear(skin::pairPlace(with(1.0, 1.0, 1.0), 0.0).y, plot.getY(), 1e-3, "and at the top when the right voice is");
    checkNear(skin::pairPlace(with(1.0, 0.0, 1.0), 0.4).getDistanceFrom(plot.getCentre()), 0.0, 1e-3, "without Depth both voices stay at 20 ms, in the middle");
    for (const double turn : {0.0, 0.2, 0.55, 0.9}) {
        const auto dot = skin::pairPlace(usual, turn);
        checkNear(plot.getX() + plot.getWidth() * (skin::delayMs(usual, turn, 0) - skin::lowestMs) / (skin::highestMs - skin::lowestMs), dot.x, 1e-3, "the dot is as far across as the left voice is late");
        checkNear(plot.getBottom() - plot.getHeight() * (skin::delayMs(usual, turn, 1) - skin::lowestMs) / (skin::highestMs - skin::lowestMs), dot.y, 1e-3, "and as high as the right voice is late");
        checkNear(dot.getDistanceFrom(plot.getCentre()), 0.5 * plot.getWidth() * usual.depth, 1e-3, "its path is a circle as wide as Depth, as the voices are a quarter of a trip apart");
    }
    checkNear(plot.getWidth(), plot.getHeight(), 1e-6, "both voices are drawn to the same scale");

    // What is drawn is what the Chorus does to a sound. A click comes back from each voice as late as its craft is far out.
    for (const auto& s : {with(0.8, 0.5, 1.0), with(2.0, 1.0, 1.0), with(0.3, 0.25, 1.0)}) {
        auto e = chorusWith(s);
        auto& effect = static_cast<stock::ChorusEffect&>(*e);
        const int gap = 1920, clicks = 30;   // 40 ms apart: longer than the longest delay
        std::vector<float> l(static_cast<std::size_t>(gap * clicks), 0.0f), r;
        for (int i = 0; i < clicks; ++i) l[static_cast<std::size_t>(i * gap)] = 1.0f;
        r = l;
        process(*e, l, r);
        double worstLeft = 0, worstRight = 0;
        for (int i = 0; i + 1 < clicks; ++i) {
            for (const int voice : {0, 1}) {
                const auto& heard = voice == 0 ? l : r;
                int loudest = i * gap + 1;
                for (int n = i * gap + 1; n < (i + 1) * gap; ++n) if (std::abs(heard[static_cast<std::size_t>(n)]) > std::abs(heard[static_cast<std::size_t>(loudest)])) loudest = n;
                const double turn = std::fmod(s.rateHz * loudest / rate, 1.0);
                const double late = (loudest - i * gap) * 1000.0 / rate;
                auto& worst = voice == 0 ? worstLeft : worstRight;
                worst = std::max(worst, std::abs(late - skin::delayMs(s, turn, voice)));
            }
        }
        checkNear(worstLeft, 0.0, 0.05, "the left voice plays a click as late as its craft is far out, all the way round" + named(s));
        checkNear(worstRight, 0.0, 0.05, "and so does the right voice" + named(s));
        checkNear(effect.sweepPosition(), std::fmod(s.rateHz * gap * clicks / rate, 1.0), 1e-6, "the Chorus says how far round its trip it is" + named(s));
        const auto drawn = static_cast<stock::ChorusEffect&>(*e).settings();
        checkNear(drawn.rateHz, s.rateHz, 1e-6, "the window is given the Rate in use");
        checkNear(drawn.depth, s.depth, 1e-6, "and the Depth");
    }
    {
        auto e = chorusWith(usual);
        checkNear(static_cast<stock::ChorusEffect&>(*e).sweepPosition(), 0.0, 1e-12, "before any sound the trip has not begun");
        std::vector<float> l(15000, 0.1f), r = l;   // a quarter of a trip at 0.8 Hz
        process(*e, l, r);
        checkNear(static_cast<stock::ChorusEffect&>(*e).sweepPosition(), 0.25, 1e-6, "a quarter of a trip's worth of sound moves it a quarter of the way");
        e->reset();
        checkNear(static_cast<stock::ChorusEffect&>(*e).sweepPosition(), 0.0, 1e-12, "and a reset puts it back at the start");
    }
    // Pitch: a steady tone comes back from a voice bent by as much as the screen says, at most.
    for (const auto& s : {with(2.0, 1.0, 1.0), with(0.8, 0.5, 1.0), with(5.0, 0.6, 1.0)}) {
        auto e = chorusWith(s);
        auto l = sine(1000.0, 0.5, 96000), r = l;
        process(*e, l, r);
        double longest = 0, last = -1;
        for (std::size_t n = 4800; n + 1 < l.size(); ++n) {
            if (!(l[n] < 0.0f && l[n + 1] >= 0.0f)) continue;
            const double crossing = static_cast<double>(n) + l[n] / (l[n] - l[n + 1]);
            if (last >= 0) longest = std::max(longest, crossing - last);
            last = crossing;
        }
        const double flattest = 1200.0 * std::log2((rate / longest) / 1000.0);
        checkNear(-flattest, skin::pitchCents(s), 0.03 * skin::pitchCents(s) + 0.5, "Pitch bend is how far a voice's pitch is pulled, at most" + named(s));
    }
    checkNear(skin::pitchCents(with(0.8, 0.0, 1.0)), 0.0, 1e-9, "without Depth the pitch is not bent");
    check(skin::pitchCents(with(1.6, 0.5, 1.0)) > 1.9 * skin::pitchCents(usual) && skin::pitchCents(with(0.8, 1.0, 1.0)) > 1.9 * skin::pitchCents(usual), "a faster trip or a wider swing bends it more");
    // Mix: the dry sound gives way to the voices.
    for (const double mix : {0.0, 0.3, 1.0}) {
        auto e = chorusWith(with(0.8, 0.0, mix));
        std::vector<float> l(4800, 0.0f), r;
        l[0] = 1.0f; r = l;
        process(*e, l, r);
        double voices = 0;
        for (std::size_t n = 1; n < l.size(); ++n) voices += l[n];
        checkNear(l[0], skin::dryShare(mix), 1e-6, "the dry sound is as strong as its bar says at Mix " + std::to_string(mix));
        checkNear(voices, skin::voiceShare(mix), 0.01, "and the voice as strong as its own");
    }
    check(skin::craftLight(0.0) > 0.0f && skin::craftLight(0.0) < skin::craftLight(0.5) && skin::craftLight(0.5) < skin::craftLight(1.0) && skin::craftLight(1.0) == 1.0f, "the craft are brighter the more of them is heard, and never dark");

    const auto dash = ui::utf8("\xe2\x80\x93");
    check(skin::rateText(0.8) == "0.80 Hz" && skin::rateText(5.0) == "5.00 Hz" && skin::rateText(0.05) == "0.05 Hz", "the rate reads as on the knob");
    check(skin::swingText(4.0) == "4.0 ms" && skin::swingText(0.0) == "0.0 ms" && skin::swingText(8.0) == "8.0 ms", "the swing has one decimal");
    check(skin::delayText(16.0) == "16.0 ms" && skin::delayText(27.96) == "28.0 ms", "and so has a delay");
    check(skin::tripText(1.25) == "1.25 s" && skin::tripText(0.2) == "200 ms" && skin::tripText(20.0) == "20.00 s", "a trip's time is short to read");
    locale::setLanguage(locale::Language::english);
    check(skin::centsText(34.4) == "34 cents" && skin::centsText(3.44) == "3.4 cents" && skin::centsText(0.0) == "0.0 cents" && skin::centsText(501.2) == "501 cents", "the pitch bend is in cents");
    check(skin::centsText(skin::pitchCents(with(0.8, 0.0, 1.0))) == "0.0 cents" && skin::figuresFor(with(0.05, 0.0, 0.0)).pitch == "0.0 cents", "and has no sign when there is none");
    check(skin::shareText(0.35) == "35 %" && skin::shareText(1.0) == "100 %" && skin::shareText(0.0) == "0 %", "a share reads as Mix does");
    check(stock::station::capitals(dash + juce::String::fromUTF8("\xc3\xb3rbita, vaiv\xc3\xa9n, m\xc3\xa1s, var\xc3\xad" "a, ping\xc3\xbcino, a\xc3\xb1o")) == dash + juce::String::fromUTF8("\xc3\x93RBITA, VAIV\xc3\x89N, M\xc3\x81S, VAR\xc3\x8d" "A, PING\xc3\x9cINO, A\xc3\x91O"),
          "capitals raise the accented letters Spanish has, and leave the rest alone");
    check(stock::station::capitals("Left and right 12 ms") == "LEFT AND RIGHT 12 MS", "and plain letters as before");

    // Every word is in English and in Spanish, and is shown whole at the largest and the smallest size.
    std::set<juce::String> spoken;
    for (const auto language : {locale::Language::english, locale::Language::spanish}) {
        locale::setLanguage(language);
        const std::string in = language == locale::Language::spanish ? " (Spanish)" : " (English)";
        for (const auto id : skin::wordIds) {
            check(locale::tr(id).isNotEmpty(), "a word of the face has a text" + in);
            spoken.insert(locale::tr(id));
        }
        check(locale::tr(locale::Id::orbitCents).isNotEmpty(), "the unit of the pitch bend has a text" + in);
        for (const float scale : {0.6f, 1.0f}) {
            const auto width = [&](const juce::String& text, float size, bool bold = false, float spacing = 0.08f) { return juce::GlyphArrangement::getStringWidth(stock::station::lettering(size * scale, bold, spacing), text); };
            for (const auto& word : skin::words)
                check(width(stock::station::capitals(locale::tr(word.id)), word.size) <= word.area.getWidth() * scale, "a word on the face is shown whole: " + locale::tr(word.id).toStdString() + in);
            for (const auto id : skin::headings)
                check(width(stock::station::capitals(locale::tr(id)), 17.0f, false, 0.1f) <= 200.0f * scale, "a heading is shown whole: " + locale::tr(id).toStdString());
            for (const double depth : {0.0, 0.5, 1.0}) {
                const auto s = with(0.8, depth, 0.5);
                check(width(skin::swingText(skin::swingMs(s)), skin::swingSize, true, 0.0f) <= skin::swingArea.getWidth() * scale, "the swing on the read-out is shown whole");
                check(width(skin::skySwing(s), skin::skySize, false, 0.04f) <= skin::skySwingArea.getWidth() * scale, "and so is the one on the glass" + in);
                for (const auto& value : {skin::delayText(skin::closestMs(s)), skin::delayText(skin::farthestMs(s))})
                    check(width(value, skin::valueSize, true, 0.0f) <= skin::valueArea(0).getWidth() * scale, "a delay on the Reading screen is shown whole");
            }
            for (const double hz : {0.05, 0.8, 5.0}) {
                check(width(skin::skyOrbit(with(hz, 0.5, 0.5)), skin::skySize, false, 0.04f) <= skin::skyOrbitArea.getWidth() * scale, "the rate on the glass is shown whole" + in);
                check(width(stock::station::capitals(locale::tr(locale::Id::orbitTrip)), 18.0f, false, 0.1f) + 12.0f * scale + width(skin::tripText(1.0 / hz), 19.0f, true, 0.02f) <= 410.0f * scale, "the line at the foot is shown whole" + in);
            }
            for (const double cents : {0.0, 34.0, 501.0})
                check(width(skin::centsText(cents), skin::valueSize, true, 0.0f) <= skin::valueArea(2).getWidth() * scale, "the pitch bend is shown whole" + in);
            check(width(stock::station::capitals(locale::tr(locale::Id::orbitTwoCraft)), skin::skySize, false, 0.04f) <= skin::skyCountArea.getWidth() * scale, "the line at the top of the glass is shown whole" + in);
            for (const int voice : {0, 1}) {
                check(width(stock::station::capitals(skin::voiceName(voice)), skin::skySize, false, 0.04f) <= skin::skyVoiceArea(voice).getWidth() * scale, "a craft's name on the glass is shown whole" + in);
                check(width(stock::station::capitals(skin::voiceName(voice)), skin::skySize, false, 0.04f) <= skin::pairVoiceArea(voice).getWidth() * scale, "and on the small screen" + in);
            }
            for (const double share : {0.0, 0.35, 1.0}) check(width(skin::shareText(share), skin::shareSize, true, 0.0f) <= skin::shareValueArea(0).getWidth() * scale, "a share of the mix is shown whole");
            check(width(stock::station::capitals(locale::tr(locale::Id::stationStockEffect)), 15.0f, false, 0.12f) <= 220.0f * scale, "the line under the maker's name is shown whole" + in);
            check(stock::saucerbay::hintHeight(locale::tr(locale::Id::orbitHint), skin::hintArea.getWidth() * scale, skin::hintSize * scale) <= skin::hintArea.getHeight() * scale, "the hint fits its place" + in);
        }
    }
    locale::setLanguage(locale::Language::english);
    check(spoken.size() == 2 * skin::wordIds.size(), "no word is the same in Spanish as in English, or as another word");

    // Lettering has its own place: no two boxes overlap, and none is on a control.
    std::vector<std::pair<std::string, juce::Rectangle<float>>> boxes;
    for (const auto& word : skin::words) boxes.push_back({locale::tr(word.id).toStdString(), word.area});
    for (int row = 0; row < 3; ++row) boxes.push_back({"reading value " + std::to_string(row), skin::valueArea(row)});
    for (int row = 0; row < 2; ++row) { boxes.push_back({"share bar " + std::to_string(row), skin::shareBarArea(row)}); boxes.push_back({"share value " + std::to_string(row), skin::shareValueArea(row)}); }
    for (int voice = 0; voice < 2; ++voice) boxes.push_back({"small screen voice " + std::to_string(voice), skin::pairVoiceArea(voice)});
    boxes.push_back({"small screen plot", skin::pairPlot}); boxes.push_back({"small screen low end", skin::pairLowArea}); boxes.push_back({"small screen high end", skin::pairHighArea});
    boxes.push_back({"swing read-out", skin::swingArea}); boxes.push_back({"hint", skin::hintArea}); boxes.push_back({"sky", skin::display}); boxes.push_back({"foot line", skin::footArea});
    for (std::size_t k = 0; k < 3; ++k) boxes.push_back({"knob " + std::to_string(k), skin::knobArea(k)});
    for (std::size_t a = 0; a < boxes.size(); ++a)
        for (std::size_t b = 0; b < a; ++b)
            check(!boxes[a].second.intersects(boxes[b].second), "two things on the face do not overlap: " + boxes[a].first + " and " + boxes[b].first);
    for (const auto& [name, area] : boxes) check(juce::Rectangle<float>(16.0f, 14.0f, 1168.0f, 692.0f).contains(area), "everything is on the metal: " + name);
    // On the glass: the lettering keeps clear of the orbits, whatever the settings.
    std::vector<std::pair<std::string, juce::Rectangle<float>>> onGlass{{"craft count", skin::skyCountArea}, {"orbit rate", skin::skyOrbitArea}, {"swing", skin::skySwingArea},
                                                                       {"left craft's name", skin::skyVoiceArea(0)}, {"right craft's name", skin::skyVoiceArea(1)}};
    const auto widest = juce::Rectangle<float>(2.0f * skin::pixelsPerMs * static_cast<float>(skin::highestMs), 2.0f * skin::pixelsPerMs * skin::tilt * static_cast<float>(skin::highestMs)).withCentre(planet).expanded(skin::craftRadius);
    for (std::size_t a = 0; a < onGlass.size(); ++a) {
        check(skin::glass.reduced(10.0f).contains(onGlass[a].second), "lettering on the glass is inside it: " + onGlass[a].first);
        check(!onGlass[a].second.intersects(widest), "and clear of the widest orbit: " + onGlass[a].first);
        for (std::size_t b = 0; b < a; ++b) check(!onGlass[a].second.intersects(onGlass[b].second), "two lines on the glass do not overlap: " + onGlass[a].first + " and " + onGlass[b].first);
    }
    check(skin::pair.reduced(4.0f).contains(skin::pairPlot) && skin::pair.contains(skin::pairVoiceArea(0)) && skin::pair.contains(skin::pairVoiceArea(1)) && skin::pair.contains(skin::pairLowArea) && skin::pair.contains(skin::pairHighArea),
          "the small screen holds its plot and its lettering");
    check(skin::reading.contains(skin::valueArea(0)) && skin::reading.contains(skin::valueArea(2)), "the Reading screen holds its figures");

    for (const auto& [name, palette] : stationThemes()) {
        ui::applyPalette(palette);
        for (const auto& colour : {skin::light(), skin::craftColour(0), skin::craftColour(1)})
            check(ui::contrastRatio(colour, stock::station::screen()) >= 4.5, std::string("the orbit and both craft are clear on the screen: ") + name);
        check(ui::contrastRatio(skin::lamp(), stock::station::plate()) >= 4.5, std::string("the lamp's colour is clear on the metal: ") + name);
        check(skin::craftColour(0) != skin::craftColour(1), std::string("the two craft have their own colours: ") + name);
    }
    ui::applyPalette(ui::graphitePalette());
}

static void bayOrbitWindowTests() {
    namespace skin = stock::bayorbit;
    namespace id = stock::chorus;
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto e = make("chorus");
    auto& effect = static_cast<stock::ChorusEffect&>(*e);
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::ChorusEditor*>(standard.get()) != nullptr, "the Chorus's standard window opens unless Field Station is on");
    }
    {
        prefs::Appearance chosen;
        chosen.stationFaces = true;
        chosen.theme = prefs::ThemeId::highContrast;
        ui::stationFaces = prefs::showsStationFaces(chosen);
        std::unique_ptr<juce::AudioProcessorEditor> plain(e->createEditorAndMakeActive());
        check(dynamic_cast<stock::ChorusEditor*>(plain.get()) != nullptr, "High contrast keeps the Chorus's standard window, also with Field Station on");
        chosen.theme = prefs::ThemeId::graphite;
        ui::stationFaces = prefs::showsStationFaces(chosen);
        check(ui::stationFaces, "any other theme shows the face once Field Station is on");
    }
    std::unique_ptr<juce::AudioProcessorEditor> editor(e->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::SaucerBayChorusEditor*>(editor.get());
    check(panel != nullptr, "Saucer Bay opens for the Chorus when Field Station is on");
    if (!panel) { editor.reset(); ui::stationFaces = false; juce::LookAndFeel::setDefaultLookAndFeel(nullptr); return; }
    {
        using Board = stock::station::Board;
        const auto opened = Board::sizeFor(Board::scaleFor(Board::screenArea()));
        check(panel->getWidth() == opened.x && panel->getHeight() == opened.y, "it opens at the size the screen has room for");
        check(panel->getWidth() >= 720 && panel->getWidth() <= 1200 && panel->getHeight() >= 432 && panel->getHeight() <= 720, "that size is between the smallest and the full board");
    }

    // The same controls as the standard window, on the same settings.
    check(panel->knobCount() == 3 && e->getParameters().size() == 3, "every Chorus setting has a knob, and there is no other");
    const std::array<const char*, 3> knobIds{id::rate, id::depth, id::mix};
    const std::array<const char*, 3> knobNames{"Rate", "Depth", "Mix"};
    {
        auto other = make("chorus");
        ui::stationFaces = false;
        std::unique_ptr<juce::AudioProcessorEditor> standardEditor(other->createEditorAndMakeActive());
        ui::stationFaces = true;
        auto* standard = dynamic_cast<stock::ChorusEditor*>(standardEditor.get());
        check(standard != nullptr && standard->knobCount() == panel->knobCount(), "the standard window has the same number of knobs");
        for (std::size_t k = 0; standard != nullptr && k < panel->knobCount() && k < 3; ++k) {
            check(standard->knob(k).parameter().getParameterID() == panel->knob(k).parameter().getParameterID(), std::string("a knob is on the setting the standard window's is: ") + knobNames[k]);
            check(standard->knob(k).slider.getName() == panel->knob(k).slider.getName() && standard->knob(k).slider.getTitle() == panel->knob(k).slider.getTitle(), std::string("with the same name: ") + knobNames[k]);
            check(standard->knob(k).slider.getTextFromValue(0.37) == panel->knob(k).slider.getTextFromValue(0.37), std::string("and reads the same: ") + knobNames[k]);
            checkNear(standard->knob(k).slider.getDoubleClickReturnValue(), panel->knob(k).slider.getDoubleClickReturnValue(), 1e-9, std::string("a double-click puts it back to the same value: ") + knobNames[k]);
        }
    }
    for (std::size_t k = 0; k < panel->knobCount() && k < 3; ++k) {
        check(&panel->knob(k).parameter() == e->parameters.getParameter(knobIds[k]), std::string("a knob is on its own setting: ") + knobNames[k]);
        check(panel->knob(k).slider.getName() == knobNames[k], std::string("and carries its name: ") + knobNames[k]);
    }
    for (const auto& [k, value] : std::initializer_list<std::pair<std::size_t, double>>{{0, 2.5}, {1, 0.8}, {2, 0.4}}) {
        panel->knob(k).slider.setValue(value, juce::sendNotificationSync);
        checkNear(getParam(*e, knobIds[k]), value, std::abs(value) * 1e-3, std::string("turning a knob changes its setting: ") + knobNames[k]);
    }
    const auto shownText = [&](std::size_t k) { return panel->knob(k).slider.getTextFromValue(panel->knob(k).slider.getValue()); };
    check(shownText(0) == "2.50 Hz" && shownText(1) == "80 %" && shownText(2) == "40 %", "the values read as in the standard window: " + (shownText(0) + ", " + shownText(1) + ", " + shownText(2)).toStdString());
    const auto set = [&](double hz, double depth, double mix) {
        setParam(*e, id::rate, hz); setParam(*e, id::depth, depth); setParam(*e, id::mix, mix);
        panel->refreshFromParameters();
    };
    set(0.8, 0.5, 0.35);
    check(shownText(0) == "0.80 Hz" && shownText(1) == "50 %" && shownText(2) == "35 %", "the knobs follow automation too");

    for (const float scale : {1.0f, 0.6f}) {
        const std::string size = scale < 1.0f ? " (smallest window)" : "";
        const auto wanted = stock::station::Board::sizeFor(scale);
        panel->setSize(wanted.x, wanted.y);
        checkStationKnobs(*panel);
        for (std::size_t k = 0; k < panel->knobCount(); ++k) {
            const auto r = panel->knob(k).getBounds().toFloat();
            checkNear(r.getCentreX(), skin::knobArea(k).getCentreX() * scale, 1.0, "a knob is in its place on the board" + size);
            for (const auto& part : {skin::display, skin::readout, skin::reading, skin::pair, skin::hintArea, skin::footArea})
                check(!r.intersects(part * scale), "no knob covers a screen, the hint or the line at the foot" + size);
            for (const auto& word : skin::words) check(!r.intersects(word.area * scale), "no knob covers a word" + size);
            for (int row = 0; row < 2; ++row) check(!r.intersects(skin::shareBarArea(row) * scale) && !r.intersects(skin::shareValueArea(row) * scale), "no knob covers a bar of the mix" + size);
        }
    }
    check(stock::station::Board::sizeFor(0.6f) == juce::Point<int>(720, 432), "the smallest window is 720 x 432");
    panel->setSize(1200, 720);

    // The craft are where the Chorus is on its trip. They only move while sound runs.
    e->reset();
    panel->refreshFromParameters();
    checkNear(panel->sweep(), 0.0, 1e-9, "before any sound the craft wait at the start of a trip");
    {
        std::vector<float> l(15000, 0.1f), r = l;   // a quarter of a trip at 0.8 Hz
        process(*e, l, r);
    }
    panel->refreshFromParameters();
    checkNear(panel->sweep(), 0.25, 1e-6, "a quarter of a trip of sound on, the craft are a quarter of the way round");
    checkNear(panel->craftPlace(0).getDistanceFrom(skin::craftPlace(effect.settings(), 0.25, 0)), 0.0, 1e-3, "the left craft is where its voice is");
    checkNear(panel->craftPlace(1).getDistanceFrom(skin::craftPlace(effect.settings(), 0.25, 1)), 0.0, 1e-3, "and the right craft where its own is");
    checkNear(panel->craftPlace(0).x, skin::centreX + skin::pixelsPerMs * 24.0, 0.01, "which for the left voice is its farthest, 24 ms out");

    const auto shot = [&] { panel->refreshFromParameters(); return panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f); };
    const auto differs = [](const juce::Image& a, const juce::Image& b, juce::Rectangle<float> part) {
        const auto r = part.toNearestInt();
        for (int y = r.getY(); y < r.getBottom(); ++y) for (int x = r.getX(); x < r.getRight(); ++x) if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return true;
        return false;
    };
    const auto sky = skin::glass.reduced(60.0f, 120.0f);   // where the orbits are
    const auto still = shot();
    check(!differs(still, shot(), {0.0f, 0.0f, 1200.0f, 720.0f}), "with no sound and nothing changed, the picture stays as it is");
    {
        std::vector<float> l(6000, 0.1f), r = l;
        process(*e, l, r);
    }
    const auto flown = shot();
    check(differs(still, flown, sky) && differs(still, flown, skin::pairPlot), "sound moves the craft, and the dot on the small screen");
    check(!differs(still, flown, skin::readout) && !differs(still, flown, skin::reading) && !differs(still, flown, skin::footArea), "but none of the figures");

    // The picture follows every control, also when automation moves it.
    set(0.8, 0.5, 0.35);
    const auto first = shot();
    setParam(*e, id::rate, 2.0);
    const auto faster = shot();
    check(differs(first, faster, skin::footArea) && differs(first, faster, skin::skyOrbitArea) && differs(first, faster, skin::valueArea(2)), "Rate changes the trip's time at the foot, the rate on the glass and the pitch bend");
    check(!differs(first, faster, skin::swingArea) && !differs(first, faster, skin::valueArea(0)) && !differs(first, faster, skin::valueArea(1)) && !differs(first, faster, sky), "and leaves the swing, the delays and the orbit alone");
    setParam(*e, id::depth, 0.9);
    const auto deeper = shot();
    check(differs(faster, deeper, sky) && differs(faster, deeper, skin::pairPlot), "Depth changes the orbit and the path on the small screen");
    check(differs(faster, deeper, skin::swingArea) && differs(faster, deeper, skin::skySwingArea) && differs(faster, deeper, skin::valueArea(0)) && differs(faster, deeper, skin::valueArea(1)) && differs(faster, deeper, skin::valueArea(2)),
          "and the swing, both delays and the pitch bend");
    check(!differs(faster, deeper, skin::footArea) && !differs(faster, deeper, skin::skyOrbitArea), "which leaves the trip's time alone");
    setParam(*e, id::mix, 0.9);
    const auto wetter = shot();
    check(differs(deeper, wetter, skin::shareBarArea(0)) && differs(deeper, wetter, skin::shareBarArea(1)) && differs(deeper, wetter, skin::shareValueArea(0)) && differs(deeper, wetter, skin::shareValueArea(1)), "Mix changes both of its bars and their figures");
    check(differs(deeper, wetter, sky), "and how bright the craft are");
    check(!differs(deeper, wetter, skin::readout) && !differs(deeper, wetter, skin::reading) && !differs(deeper, wetter, skin::footArea) && !differs(deeper, wetter, skin::pairPlot), "but no figure of the orbit");
    check(!differs(wetter, shot(), {0.0f, 0.0f, 1200.0f, 720.0f}), "with nothing changed, the picture stays as it is");

    // Spanish: the names change while the window is open, and still fit at the smallest size.
    const auto english = shot();
    locale::setLanguage(locale::Language::spanish);
    panel->refreshFromParameters();
    check(panel->knob(0).slider.getName() == locale::tr(locale::Id::orbitRate) && panel->knob(1).slider.getName() == locale::tr(locale::Id::orbitDepth) && panel->knob(2).slider.getName() == "Mezcla", "the knobs have their Spanish names");
    check(panel->knob(0).slider.getName() != "Rate" && panel->knob(1).slider.getName() != "Depth", "which are not the English ones");
    check(panel->knob(0).slider.getTitle() == "Rate", "a knob keeps its title");
    const auto spanish = shot();
    check(differs(english, spanish, skin::hintArea) && differs(english, spanish, skin::footArea) && differs(english, spanish, skin::skyCountArea) && differs(english, spanish, {40.0f, 110.0f, 262.0f, 26.0f}) && differs(english, spanish, skin::pairVoiceArea(0)),
          "the hint, the line at the foot, the lettering on the glass and the headings are redrawn in Spanish");
    for (const float size : {1.0f, 0.6f}) {
        const auto wanted = stock::station::Board::sizeFor(size);
        panel->setSize(wanted.x, wanted.y);
        checkStationKnobs(*panel);
        // The lettering's face differs between systems (Bahnschrift on Windows is the wider), so a name needs room to spare.
        for (std::size_t k = 0; k < panel->knobCount(); ++k) {
            const auto r = panel->knob(k).getBounds();
            const auto& slider = panel->knob(k).slider;
            const auto face = stock::station::lettering(stock::station::KnobLook::nameSize(static_cast<float>(r.getWidth()), static_cast<float>(r.getHeight() - slider.getTextBoxHeight())));
            check(juce::GlyphArrangement::getStringWidth(face, stock::station::capitals(slider.getName())) * 1.2f <= static_cast<float>(r.getWidth()),
                  "a knob's Spanish name has room to spare: " + slider.getName().toStdString());
        }
    }
    panel->setSize(1200, 720);
    locale::setLanguage(locale::Language::english);
    panel->refreshFromParameters();
    check(panel->knob(0).slider.getName() == "Rate" && panel->knob(2).slider.getName() == "Mix", "and back in English");

    const auto frame = [&] { return shot().getPixelAt(panel->getWidth() / 4, panel->getHeight() - 12); };
    const auto graphite = frame();
    ui::applyPalette(ui::outrunSynthwavePalette());
    check(frame() != graphite, "the metal takes the new theme's tint");
    check(panel->knob(0).slider.findColour(juce::Slider::rotarySliderFillColourId) == skin::lamp(), "the knobs take the new theme's colour");
    ui::applyPalette(ui::graphitePalette());
    panel->refreshFromParameters();

    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {   // pictures of every theme, for a person to look at
        juce::File(directory).createDirectory();
        const auto save = [&](const juce::String& name) {
            juce::FileOutputStream out(juce::File(directory).getChildFile("saucerbay-chorus-" + name + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(shot(), out);
        };
        const auto fly = [&](double turn) {   // sound enough to take the craft this far round from the start
            e->reset();
            std::vector<float> l(static_cast<std::size_t>(turn * rate / getParam(*e, id::rate)), 0.1f), r = l;
            process(*e, l, r);
        };
        set(0.8, 0.5, 0.35); fly(0.62);
        for (const auto& [name, palette] : stationThemes()) {
            ui::applyPalette(palette);
            look.applyCurrentColours();
            panel->sendLookAndFeelChange();
            save(name);
        }
        ui::applyPalette(ui::graphitePalette());
        look.applyCurrentColours();
        panel->sendLookAndFeelChange();
        e->reset(); save("new");
        set(5.0, 1.0, 1.0); fly(0.1); save("fastest-and-widest");
        set(0.05, 0.0, 0.0); fly(0.4); save("slowest-no-depth-no-mix");
        set(1.5, 0.8, 0.6); fly(0.3);
        locale::setLanguage(locale::Language::spanish);
        save("spanish");
        panel->setSize(720, 432); save("spanish-small");
        locale::setLanguage(locale::Language::english);
        save("small");
    }
    editor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

// REQ-21: a Plug Studio device as one effect.
static void userDeviceTests() {
    stock::userdevice::Spec spec;
    spec.name = "Quiet glue";
    spec.blocks = {{"utility", {}, false, 1.0f}, {"limiter", {}, false, 1.0f}};
    spec.knobs[0] = {"Level", 1.0f, {{0, stock::utility::gain, 0.0f, 60.0f / 84.0f}}};   // -60 dB to 0 dB
    const auto id = stock::userdevice::info.id;
    auto made = make(id);
    auto& device = static_cast<stock::UserDeviceEffect&>(*made);
    check(device.hasEditor(), "a device slot has an editor");
    device.load(spec, true);
    auto limiter = make("limiter");
    check(device.getLatencySamples() == limiter->getLatencySamples(), "the slot reports its tools' latency");
    check(device.getParameters().size() == stock::userdevice::macros && device.parameters.getParameter("macro1")->getName(64) == "Level"
          && device.parameters.getParameter("macro2")->getName(64) == "Macro 2", "its knobs are the device's macros, by name");
    const auto level = [&](stock::Effect& e) {
        auto l = sine(440.0, 0.25, 24000), r = l;
        process(e, l, r);
        return peak(l, 12000, 24000);
    };
    checkNear(level(device), 0.25, 0.01, "the knob at the top passes the tone");
    setParam(device, "macro1", 0.0);
    check(level(device) < 0.01, "the knob turns the tool it is mapped to");

    juce::MemoryBlock saved;
    device.getStateInformation(saved);
    auto reopened = make(id);
    reopened->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    check(level(*reopened) < 0.01 && reopened->getLatencySamples() == device.getLatencySamples()
          && static_cast<stock::UserDeviceEffect&>(*reopened).deviceName() == "Quiet glue", "the saved slot reopens as it was");
    juce::MemoryBlock again;
    reopened->getStateInformation(again);
    check(again == saved, "reopening and saving writes the same state");

    // An Undo of a knob restores the same running tools.
    auto* tool = device.tool(0);
    setParam(device, "macro1", 1.0);
    checkNear(level(device), 0.25, 0.01, "turned back up");
    device.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    check(device.tool(0) == tool && level(device) < 0.01, "a restored setting keeps the tools running");

    // Processing does not allocate.
    auto l = sine(440.0, 0.25, 512), r = l;
    float* pointers[]{l.data(), r.data()};
    juce::AudioBuffer<float> view(pointers, 2, 512);
    juce::MidiBuffer midi;
    setParam(device, "macro1", 0.5);
    const auto before = allocations;
    device.processBlock(view, midi);
    const auto allocated = allocations - before;   // read before check() builds its message
    check(allocated == 0, "the slot processes without allocating");

    // A bypassed tool passes the signal, and the latency does not move; nested and outboard tools are not made.
    stock::userdevice::Spec off = spec;
    off.blocks[0].bypass = true;
    off.blocks.push_back({id, {}, false, 1.0f});
    off.blocks.push_back({"external", {}, false, 1.0f});
    device.load(off, true);
    checkNear(level(device), 0.25, 0.01, "a bypassed tool passes the tone");
    check(device.getLatencySamples() == limiter->getLatencySamples() && device.tool(2) == nullptr && device.tool(3) == nullptr,
          "latency stays, and a device holds no device or outboard effect");
    if (auto* editor = device.createEditorIfNeeded()) {
        check(editor->getWidth() > 0 && editor->getHeight() > 0, "the face opens");
        delete editor;
    } else check(false, "the face opens");
}

// EXT-01: a wired user device: the checks on wires, paths that meet, and the slot.
static void deviceWiringTests() {
    namespace w = stock::wiring;
    check(w::problem(w::series(3), 3).isEmpty() && w::problem({}, 2).isEmpty() && w::series(0) == std::vector<w::Wire>{{w::input, w::output, 1.0f}}, "a chain is a wiring");
    check(w::problem({{0, 1, 1.0f}, {1, 0, 1.0f}}, 2).contains("loop") && w::problem({{0, 0, 1.0f}}, 1).isNotEmpty()
          && w::problem({{2, w::output, 1.0f}}, 2).isNotEmpty() && w::problem({{w::output, 0, 1.0f}}, 1).isNotEmpty()
          && w::problem({{0, w::input, 1.0f}}, 1).isNotEmpty() && w::problem({{w::input, 0, 2.5f}}, 1).isNotEmpty()
          && w::problem({{w::input, 0, std::numeric_limits<float>::quiet_NaN()}}, 1).isNotEmpty()
          && w::problem({{w::input, 0, 1.0f}, {w::input, 0, 0.5f}}, 1).isNotEmpty() && w::problem({}, w::maxBlocks + 1).isNotEmpty(), "bad wirings are refused");
    {   // Two paths, one late by 100 samples: they arrive together, and the levels add.
        w::Runner runner({{w::input, 0, 1.0f}, {0, w::output, 1.0f}, {w::input, w::output, 0.5f}}, 1, 512);
        std::array<float, 101> delayed{};
        int at = 0;
        const auto latency = [](int) { return 100; };
        const auto run = [&](int, float* l, float*) {
            for (int i = 0; i < 512; ++i) { delayed[static_cast<std::size_t>(at)] = l[i]; at = (at + 1) % 101; l[i] = delayed[static_cast<std::size_t>(at)]; }
        };
        std::vector<float> l(512, 0.0f), r(512, 0.0f);
        l[3] = r[3] = 1.0f;
        runner.process(l.data(), r.data(), 512, latency, run);
        int heard = 0;
        for (const float x : l) heard += x != 0.0f ? 1 : 0;
        check(runner.latency(latency) == 100 && heard == 1 && std::abs(l[103] - 1.5f) < 1.0e-6f && std::abs(r[103] - 0.5f) < 1.0e-6f, "paths that meet are lined up");
    }
    const auto level = [&](stock::Effect& e) {
        auto l = sine(440.0, 0.25, 24000), r = l;
        process(e, l, r);
        return peak(l, 12000, 24000);
    };
    const auto id = stock::userdevice::info.id;
    stock::userdevice::Spec spec;
    spec.name = "Side by side";
    spec.blocks = {{"utility", {}, false, 1.0f}, {"utility", {}, false, 1.0f}};
    spec.wired = true;
    spec.wires = {{w::input, 0, 1.0f}, {w::input, 1, 1.0f}, {0, w::output, 1.0f}, {1, w::output, 1.0f}};
    auto made = make(id);
    auto& device = static_cast<stock::UserDeviceEffect&>(*made);
    device.load(spec, true);
    checkNear(level(device), 0.5, 0.01, "two tools side by side add up");
    auto* tool = device.tool(0);
    juce::MemoryBlock full;
    device.getStateInformation(full);
    auto quieter = device.spec();
    quieter.wires[3].level = 0.0f;
    device.load(quieter, false);
    checkNear(level(device), 0.25, 0.01, "a wire turned to nothing");
    auto fewer = device.spec();
    fewer.wires = {{w::input, 0, 1.0f}, {0, 1, 1.0f}, {1, w::output, 1.0f}};
    device.load(fewer, false);
    checkNear(level(device), 0.25, 0.01, "rewired to a chain of wires");
    check(device.tool(0) == tool, "rewiring keeps the tools running");
    device.setStateInformation(full.getData(), static_cast<int>(full.getSize()));
    checkNear(level(device), 0.5, 0.01, "a restored state rewires");

    juce::MemoryBlock saved, again;
    device.getStateInformation(saved);
    auto reopened = make(id);
    reopened->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    checkNear(level(*reopened), 0.5, 0.01, "the saved slot reopens wired");
    reopened->getStateInformation(again);
    check(again == saved, "and writes the same state");

    // A state whose wires loop is refused whole: the slot keeps what it has.
    const auto damaged = [&](const juce::String& from, const juce::String& to) {
        auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
        auto* wire = xml->getChildByName("WIRE");
        wire->setAttribute("from", from); wire->setAttribute("to", to);
        juce::MemoryBlock bytes;
        juce::AudioProcessor::copyXmlToBinary(*xml, bytes);
        auto fresh = make(id);
        fresh->setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
        return static_cast<stock::UserDeviceEffect&>(*fresh).tool(0) == nullptr;
    };
    check(damaged("0", "0") && damaged("9", "1") && damaged("-2", "0"), "a damaged wiring loads nothing");

    // A tool with latency on one side: the slot reports it, and processing does not allocate.
    stock::userdevice::Spec late = spec;
    late.blocks = {{"utility", {}, false, 1.0f}, {"limiter", {}, false, 1.0f}};
    late.wires[3].level = 1.0f;
    device.load(late, true);
    auto limiter = make("limiter");
    check(limiter->getLatencySamples() > 0 && device.getLatencySamples() == limiter->getLatencySamples(), "the longest path sets the latency");
    checkNear(level(device), 0.5, 0.02, "and the shorter path waits for it");
    auto l = sine(440.0, 0.25, 512), r = l;
    float* pointers[]{l.data(), r.data()};
    juce::AudioBuffer<float> view(pointers, 2, 512);
    juce::MidiBuffer midi;
    const auto before = allocations;
    device.processBlock(view, midi);
    const auto allocated = allocations - before;
    check(allocated == 0, "a wired slot processes without allocating");
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    deviceWiringTests();
    userDeviceTests();
    convolutionHostTests();
    convolutionResponseStateTests();
    multibandParameterTests();
    flangerParameterTests();
    deesserParameterTests();
    catalogueTests();
    parameterTests();
    transientHostTests();
    processingTests();
    reverbLevelAndTailTests();
    reverbPreDelayTailTest();
    robustnessTests();
    allocationTests();
    filterEffectTests();
    saturatorEffectTests();
    echoStartTests();
    echoGlideTests();
    stateTests();
    phaserHostTests();
    chorusHostTests();
    silentAutomationTests();
    hostTests();
    editorTests();
    compressorLevelTests();
    compressorSkinTests();
    missingTimeTests();
    missingTimeWindowTests();
    sixEquj5Tests();
    sixEquj5WindowTests();
    hollowMoonTests();
    hollowMoonWindowTests();
    blurryEvidenceTests();
    blurryEvidenceWindowTests();
    erraticFlightTests();
    erraticFlightWindowTests();
    goldenRecordTests();
    goldenRecordWindowTests();
    firstContactTests();
    firstContactWindowTests();
    saucerBayTests();
    saucerBayWindowTests();
    roswellLimiterTests();
    roswellUtilityTests();
    nightWatchGateTests();
    nightWatchRingTests();
    timberlineTests();
    cryptidCamTests();
    signalReturnTests();
    sheetOneTests();
    lastOfSheetOneTests();
    sheetTwoTests();
    bayOrbitTests();
    bayOrbitWindowTests();
    pitchCorrectTests();
    looperTriggerTests();
    looperButtonTests();
    looperStateTests();
    denoiseTests();
    looperReviewTests();
    if (failures) { std::fprintf(stderr, "%d check(s) failed\n", failures); return 1; }
    std::puts("PASS: stock effects (parameters, state, racks, latency compensation, real-time safety, editors)");
    return 0;
}

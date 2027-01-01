#pragma once
// Alien Studio's stock effects as juce::AudioProcessors. They sit in exactly the
// same per-track and master FX racks as hosted VST3 effects, so bypass, ordering,
// latency compensation, tails, undo, saving and WAV export all come for free.
// Their parameters are ordinary host parameters, which is also what the upcoming
// automation lanes will drive.
#include "PitchCorrect.h"
#include "StockDsp.h"
#include "ConvolutionReverb.h"
#include "LiveDenoise.h"
#include "LooperState.h"
#include "HardwareIO.h"
#include "devices/DeviceText.h"
#include "PluginRuntime.h"
#include "EffectSlotMix.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <functional>
#include <memory>

namespace alien::stock {

inline constexpr const char* formatName = "AlienStock";

struct Info { const char* id; const char* name; const char* summary; };
// Stock instruments: devices for the instrument slot. Kept apart from the effects, which many lists loop over.
inline constexpr std::array<Info, 2> instrumentCatalog{{
    {"externalinstrument", "External Instrument", "Plays a hardware synth through the track's MIDI output and brings its audio back"},
    {"whistler", "Alien Whistler", "A gliding one-voice lead with a breath of static"},
}};
inline constexpr std::array<Info, 40> catalog{{
    {"eq", "Alien EQ", "Four-band equaliser with low and high shelves and two bells"},
    {"compressor", "Alien Compressor", "Stereo-linked compressor with soft knee and parallel mix"},
    {"reverb", "Alien Reverb", "Stereo room reverb with pre-delay"},
    {"delay", "Alien Delay", "Stereo delay with tempo sync, ping-pong and tone"},
    {"limiter", "Alien Limiter", "Look-ahead peak limiter that never passes its ceiling"},
    {"filter", "Alien Filter", "Resonant low-pass, high-pass, band-pass and notch filter, 12 or 24 dB/oct"},
    {"saturator", "Alien Saturator", "Oversampled soft, warm or hard saturation with tone and mix"},
    {"gate", "Alien Gate", "Noise gate with hold and range; key it from another track for rhythmic gating"},
    {"chorus", "Alien Chorus", "Stereo chorus with modulated delay, rate, depth and mix"},
    {"phaser", "Alien Phaser", "Six-stage stereo phaser with rate, depth, feedback and mix"},
    {"transient", "Alien Transient Shaper", "Stereo-linked attack and sustain shaping with parallel mix and output trim"},
    {"bitcrusher", "Alien Bit Crusher", "Bit-depth reduction and sample-and-hold rate reduction with parallel mix"},
    {"imager", "Alien Stereo Imager", "Mid/side stereo width with parallel mix and output trim"},
    {"flanger", "Alien Flanger", "Short stereo modulated delay with rate, depth, signed feedback and mix"},
    {"deesser", "Alien De-Esser", "Stereo-linked high-band attenuation with frequency, threshold, reduction and mix"},
    {"multiband", "Alien Multiband Compressor", "Three-band stereo-linked compression, fixed 250/2500 Hz splits, shared timing and parallel mix"},
    {"convolution", "Alien Convolution Reverb", "Original built-in stereo chamber impulse response with tone, wet output and aligned dry/wet mix"},
    {"pitchcorrect", "Alien Pitch Correct", "Pulls a monophonic voice or instrument to the nearest note of a key and scale, with retune speed and mix"},
    {"external", "External Audio Effect", "Sends the chain to outboard hardware and brings it back, delay compensated"},
    // FX-03: everyday Ableton Utility / Auto Pan / Overdrive gaps (append-only; earlier ids keep their indices).
    {"utility", "Alien Utility", "Gain, balance, stereo width, mono fold and polarity invert"},
    {"autopan", "Alien Auto Pan", "Stereo amplitude LFO with rate, depth, shape, phase offset and mix"},
    {"overdrive", "Alien Overdrive", "Asymmetric soft-clip overdrive with tone, dynamics, mix and output trim"},
    // FX-04: ring mod, soft clip, vinyl (append after FX-03).
    {"ringmod", "Alien Ring Modulator", "Sine-carrier ring modulation with frequency, fine tune, stereo width and mix"},
    {"softclip", "Alien Soft Clipper", "Mastering soft clip with drive, ceiling, mix and output trim (no oversampling)"},
    {"vinyl", "Alien Vinyl", "Wow, flutter and crackle noise for vinyl-style character"},
    {"autofilter", "Alien Auto Filter", "Resonant multimode filter with free-running LFO on cutoff, depth, shape, mix and output"},
    // T2-02 residual: Cabinet/Amp after guitar overdrive chains (append-only).
    {"cabinet", "Alien Cabinet/Amp", "Amp drive into a speaker-cabinet filter bank with character, cab type, tone, mix and output"},
    // T2-02 residual: Beat Repeat after Cabinet/Amp (append-only).
    {"beatrepeat", "Alien Beat Repeat", "Tempo-synced grid capture and gated looping with variation and mix"},
    // T2-02 residual: Grain Delay after Beat Repeat (append-only).
    {"graindelay", "Alien Grain Delay", "Granular delay with grain size, pitch/scatter, density and mix"},
    // Stock effect: Alien Drum Bus (append-only).
    {"drumbus", "Alien Drum Bus", "Saturation, compression, transient control and low-end boost for drums"},
    // Stock effect: Alien Echo (append-only).
    {"echo", "Alien Echo", "Super-delay with feedback filtering, modulation and stereo spread"},
    // Stock effects batch 1: frequency shifter (append-only).
    {"freqshift", "Alien Frequency Shifter", "Bode-style frequency shifter with fine tune, stereo spread and mix"},
    // FX-GAP: live looper (append-only).
    {"looper", "Alien Looper", "Four-lane live looper with overdub, undo and footswitch control, saved in the project"},
    // FX-GAP: Vocoder (append-only).
    {"vocoder", "Alien Vocoder", "Filter-bank vocoder with sidechain modulator and formant shift"},
    // REQ-20: live denoiser (append-only).
    {"denoise", "Alien Denoise", "Learns a steady noise such as hiss or hum and takes it out while you play"},
    // FX-02: the new stock devices (docs/NEW_DEVICES_PLAN.md, append-only).
    {"leylines", "Alien Ley Lines", "Strings tuned to your song's scale ring along with whatever you play into them"},
    {"vortex", "Alien Vortex", "A sweep that seems to rise or fall forever"},
    {"premonition", "Alien Premonition", "Reversed swells of what you just played, arriving on the beat"},
    {"doppelganger", "Alien Doppelganger", "A ghost choir singing harmony with your voice or lead, in key"},
    {"afterglow", "Alien Afterglow", "Catches a moment of sound and holds it as a slowly melting pad"},
}};

// Parameter identifiers, shared by the processors and their editors.
namespace eq {
inline constexpr const char *lowFreq = "lowFreq", *lowGain = "lowGain", *m1Freq = "m1Freq", *m1Gain = "m1Gain", *m1Q = "m1Q",
    *m2Freq = "m2Freq", *m2Gain = "m2Gain", *m2Q = "m2Q", *highFreq = "highFreq", *highGain = "highGain", *output = "output";
}
namespace comp {
inline constexpr const char *threshold = "threshold", *ratio = "ratio", *attack = "attack", *release = "release",
    *knee = "knee", *makeup = "makeup", *mix = "mix";
}
namespace deesser {
inline constexpr const char *frequency = "frequency", *threshold = "threshold", *reduction = "reduction", *mix = "mix";
}
namespace convolution {
inline constexpr const char *tone = "tone", *output = "output", *mix = "mix";
}
namespace multiband {
inline constexpr const char *low = "lowThreshold", *mid = "midThreshold", *high = "highThreshold",
    *ratio = "ratio", *attack = "attack", *release = "release", *output = "output", *mix = "mix";
inline constexpr std::array<const char*, 8> ids{low, mid, high, ratio, attack, release, output, mix};
}
namespace flanger {
inline constexpr const char *rate = "rate", *depth = "depth", *feedback = "feedback", *mix = "mix";
}
namespace imager {
inline constexpr const char *width = "width", *mix = "mix", *output = "output";
}
namespace pitchcorrect {
inline constexpr const char *key = "key", *scale = "scale", *speed = "speed", *mix = "mix", *source = "source";
}
// INTEL-01: the project scale's pitch classes (bit 0 is C), set by the app when the scale changes, for effects that can
// follow it (Pitch Correct's Project source). 0 while the project has no scale.
inline std::atomic<std::uint16_t> projectScaleClasses{0};
// The project scale's root as a pitch class (0 is C), for devices that build from it; 0 while there is no scale.
inline std::atomic<std::uint8_t> projectScaleRoot{0};
namespace crusher {
inline constexpr const char *bits = "bits", *reduction = "reduction", *mix = "mix";
}
namespace phaser {
inline constexpr const char *rate = "rate", *depth = "depth", *feedback = "feedback", *mix = "mix";
}
namespace transient {
inline constexpr const char *attack = "attack", *sustain = "sustain", *mix = "mix", *output = "output";
}
namespace chorus {
inline constexpr const char *rate = "rate", *depth = "depth", *mix = "mix";
}
namespace utility {
inline constexpr const char *gain = "gain", *balance = "balance", *width = "width", *mono = "mono",
    *invertLeft = "invertLeft", *invertRight = "invertRight";
}
namespace autopan {
inline constexpr const char *rate = "rate", *depth = "depth", *phase = "phase", *shape = "shape", *mix = "mix";
inline const juce::StringArray& shapeNames() { static const juce::StringArray n{"Sine", "Triangle"}; return n; }
}
namespace overdrive {
inline constexpr const char *drive = "drive", *tone = "tone", *dynamics = "dynamics", *mix = "mix", *output = "output";
}
namespace gate {
inline constexpr const char *threshold = "threshold", *range = "range", *attack = "attack", *hold = "hold", *release = "release";
}
namespace saturator {
inline constexpr const char *drive = "drive", *character = "character", *tone = "tone", *mix = "mix", *output = "output";
inline const juce::StringArray& characterNames() { static const juce::StringArray n{"Soft", "Warm", "Hard"}; return n; }
}
namespace reverb {
inline constexpr const char *size = "size", *damping = "damping", *width = "width", *preDelay = "preDelay", *mix = "mix";
}
namespace delay {
inline constexpr const char *time = "time", *sync = "sync", *division = "division", *feedback = "feedback",
    *pingPong = "pingPong", *tone = "tone", *mix = "mix";
}
namespace limiter {
inline constexpr const char *gain = "gain", *ceiling = "ceiling", *release = "release", *truePeak = "truePeak";
}
namespace filter {
inline constexpr const char *mode = "mode", *slope = "slope", *cutoff = "cutoff", *resonance = "resonance",
    *mix = "mix", *output = "output";
inline const juce::StringArray& modeNames() { static const juce::StringArray n{"Low-pass", "High-pass", "Band-pass", "Notch"}; return n; }
inline const juce::StringArray& slopeNames() { static const juce::StringArray n{"12 dB/oct", "24 dB/oct"}; return n; }
}
namespace ringmod {
inline constexpr const char *frequency = "frequency", *fine = "fine", *width = "width", *mix = "mix";
}
namespace softclip {
inline constexpr const char *drive = "drive", *ceiling = "ceiling", *mix = "mix", *output = "output";
}
namespace vinyl {
inline constexpr const char *wow = "wow", *flutter = "flutter", *noise = "noise", *mix = "mix";
}
namespace autofilter {
inline constexpr const char *mode = "mode", *slope = "slope", *cutoff = "cutoff", *resonance = "resonance",
    *rate = "rate", *depth = "depth", *shape = "shape", *mix = "mix", *output = "output";
inline const juce::StringArray& shapeNames() { static const juce::StringArray n{"Sine", "Triangle"}; return n; }
}
namespace cabinet {
inline constexpr const char *drive = "drive", *character = "character", *cab = "cab", *tone = "tone",
    *mix = "mix", *output = "output";
inline const juce::StringArray& characterNames() { static const juce::StringArray n{"Clean", "Crunch", "Hot"}; return n; }
inline const juce::StringArray& cabNames() {
    static const juce::StringArray n{"1x12 Closed", "2x12 Closed", "4x12 Closed", "Open back"};
    return n;
}
}
namespace beatrepeat {
inline constexpr const char *interval = "interval", *gate = "gate", *variation = "variation", *mix = "mix";
inline const juce::StringArray& intervalNames() {
    static const juce::StringArray n{"1/32", "1/16", "1/8", "1/8 triplet", "1/4", "1/2", "1 bar", "2 bars"};
    return n;
}
}
namespace looper {
inline constexpr std::array<const char*, 4> record{"record1", "record2", "record3", "record4"}, mute{"mute1", "mute2", "mute3", "mute4"},
    undo{"undo1", "undo2", "undo3", "undo4"}, clear{"clear1", "clear2", "clear3", "clear4"}, level{"level1", "level2", "level3", "level4"};
inline constexpr const char *stop = "stop", *snap = "snap", *feedback = "feedback", *dry = "dry";
inline const juce::StringArray& snapNames() { static const juce::StringArray n{"Snap off", "Snap to bar"}; return n; }
}
namespace graindelay {
inline constexpr const char *size = "size", *pitch = "pitch", *density = "density", *mix = "mix";
}
namespace drumbus {
inline constexpr const char *drive = "drive", *crunch = "crunch", *threshold = "threshold", *ratio = "ratio",
    *attack = "attack", *release = "release", *transients = "transients", *boomHz = "boomHz",
    *boomDb = "boomDb", *mix = "mix", *output = "output";
}
namespace echo {
inline constexpr const char *time = "time", *feedback = "feedback", *hpHz = "hpHz", *lpHz = "lpHz",
    *modRate = "modRate", *modDepth = "modDepth", *spread = "spread", *mix = "mix";
}
namespace freqshift {
inline constexpr const char *shift = "fs_shift", *fine = "fs_fine", *spread = "fs_spread", *mix = "fs_mix";
}
namespace vocoder {
inline constexpr const char *bands = "bands", *depth = "depth", *formant = "formant",
    *attack = "attack", *release = "release",
    *rangeLo = "rangeLo", *rangeHi = "rangeHi",
    *mix = "mix", *output = "output";
}
namespace denoise {
inline constexpr const char *amount = "amount", *reduction = "reduction", *mix = "mix", *noiseOnly = "noiseOnly", *learn = "learn";
}

using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;

// Rounded by hand from 100 up: juce::String(x, 0) means "every digit", not "no decimals".
inline juce::String formatFrequency(float hz) {
    return hz >= 1000.0f ? juce::String(hz / 1000.0f, hz >= 10000.0f ? 1 : 2) + " kHz" : (hz >= 100.0f ? juce::String(juce::roundToInt(hz)) : juce::String(hz, 1)) + " Hz";
}
inline juce::String formatMilliseconds(float ms) {
    return ms >= 1000.0f ? juce::String(ms / 1000.0f, 2) + " s" : (ms >= 100.0f ? juce::String(juce::roundToInt(ms)) : juce::String(ms, 1)) + " ms";
}
// Typed values: "1.5k", "1500", "250 ms", "1.2 s", "-6", "40%".
inline float parseNumber(const juce::String& text) { return text.retainCharacters("0123456789.-").getFloatValue(); }
inline float parseFrequency(const juce::String& text) {
    return parseNumber(text) * (text.containsIgnoreCase("k") ? 1000.0f : 1.0f);
}
inline float parseMilliseconds(const juce::String& text) {
    const bool seconds = text.trim().endsWithIgnoreCase("s") && !text.trim().endsWithIgnoreCase("ms");
    return parseNumber(text) * (seconds ? 1000.0f : 1.0f);
}
struct Format {
    std::function<juce::String(float, int)> text;
    std::function<float(const juce::String&)> parse;
};

struct Range { float low, high, centre; };  // centre: value that sits in the middle of the control (0 = linear)
inline std::unique_ptr<juce::AudioParameterFloat> floatParameter(const char* id, const char* name, Range r, float def, Format format) {
    juce::NormalisableRange<float> range(r.low, r.high);
    if (r.centre > 0.0f) range.setSkewForCentre(r.centre);
    return std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 1}, name, range, def,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(std::move(format.text))
                                             .withValueFromStringFunction(std::move(format.parse)));
}
inline Format dbFormat(const char* suffix = " dB") {
    return {[suffix](float v, int) { return juce::String(v, 1) + suffix; }, [](const juce::String& t) { return parseNumber(t); }};
}
inline Format percentFormat() {
    return {[](float v, int) { return juce::String(juce::roundToInt(v * 100.0f)) + " %"; },
            [](const juce::String& t) { return parseNumber(t) / 100.0f; }};
}
inline Format frequencyFormat() {
    return {[](float v, int) { return formatFrequency(v); }, [](const juce::String& t) { return parseFrequency(t); }};
}
inline Format millisecondsFormat() {
    return {[](float v, int) { return formatMilliseconds(v); }, [](const juce::String& t) { return parseMilliseconds(t); }};
}
inline Format plainFormat(const char* suffix = "", int decimals = 2) {
    return {[suffix, decimals](float v, int) { return juce::String(v, decimals) + suffix; }, [](const juce::String& t) { return parseNumber(t); }};
}

// A parameter's current plain value (Hz, dB, a choice index, 0/1), read from the parameter
// itself. Host automation calls setValue without notifying listeners, since none may run on
// the audio thread, so APVTS's separate raw-value cache would keep the old setting.
inline double plainValue(const juce::RangedAudioParameter& p) noexcept {
    if (auto* f = dynamic_cast<const juce::AudioParameterFloat*>(&p)) return f->get();  // exact, no round trip
    return p.convertFrom0to1(p.getValue());
}

// Common behaviour: stereo in / stereo out, one parameter set, saved as XML.
class Effect : public juce::AudioProcessor {
public:
    // Set by StockEffectEditors.h. Without it the host falls back to a generic editor.
    using EditorFactory = juce::AudioProcessorEditor* (*)(Effect&);
    static inline EditorFactory editorFactory = nullptr;

    juce::AudioProcessorValueTreeState parameters;

    const juce::String getName() const override { return info.name; }
    const Info& effectInfo() const noexcept { return info; }
    // The new devices (src/devices/) describe their controls, and then get the standard panel.
    virtual const DeviceText* deviceText() const noexcept { return nullptr; }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override {
        // An effect with a sidechain input takes it in stereo, or not at all.
        for (int bus = 1; bus < layouts.inputBuses.size(); ++bus)
            if (!layouts.inputBuses[bus].isDisabled() && layouts.inputBuses[bus] != juce::AudioChannelSet::stereo()) return false;
        return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
            && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }
    // The key the host gave this block (channels 2 and 3, when the sidechain input is on), or nulls.
    std::pair<const float*, const float*> sidechainKey(const juce::AudioBuffer<float>& buffer) const {
        if (getBusCount(true) < 2 || !getBus(true, 1)->isEnabled() || buffer.getNumChannels() < 4) return {nullptr, nullptr};
        return {buffer.getReadPointer(2), buffer.getReadPointer(3)};
    }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    bool hasEditor() const override { return editorFactory != nullptr; }
    juce::AudioProcessorEditor* createEditor() override { return editorFactory ? editorFactory(*this) : nullptr; }
    void releaseResources() override {}
    // Saves each parameter's own value: APVTS's tree misses host automation, which sets values
    // without notifying it. The snapshot is a private copy, so saving sends no host edit events.
    void getStateInformation(juce::MemoryBlock& destination) override {
        auto state = parameters.copyState();
        for (auto child : state) if (auto* p = parameters.getParameter(child.getProperty("id").toString()))
            child.setProperty("value", plainValue(*p), nullptr);
        if (auto xml = state.createXml()) copyXmlToBinary(*xml, destination);
    }
    void setStateInformation(const void* data, int size) override {
        // Anything that is not this effect's own state is ignored, not trusted.
        if (auto xml = getXmlFromBinary(data, size))
            if (xml->hasTagName(parameters.state.getType())) parameters.replaceState(juce::ValueTree::fromXml(*xml));
    }
    double currentSampleRate() const noexcept { return rate.load(); }

protected:
    // `sidechainInput`: a second, stereo input the host can switch on to key the effect from another track.
    Effect(const Info& effectInformation, Layout layout, bool sidechainInput = false)
        : Effect(effectInformation, std::move(layout), buses(sidechainInput)) {}
    Effect(const Info& effectInformation, Layout layout, const BusesProperties& busLayout)
        : juce::AudioProcessor(busLayout),
          parameters(*this, nullptr, juce::String("ALIEN_") + juce::String(effectInformation.id).toUpperCase(), std::move(layout)),
          info(effectInformation) {}
    static float blockPeak(const float* left, const float* right, int count) noexcept {
        const auto l = juce::FloatVectorOperations::findMinAndMax(left, count), r = juce::FloatVectorOperations::findMinAndMax(right, count);
        return std::max({-l.getStart(), l.getEnd(), -r.getStart(), r.getEnd(), 0.0f});
    }
    // Audio thread, lock-free: keeps the higher value while the editor may be taking it.
    static void raise(std::atomic<float>& held, float peak) noexcept {
        float was = held.load(std::memory_order_relaxed);
        while (peak > was && !held.compare_exchange_weak(was, peak, std::memory_order_relaxed)) {}
    }
    // Audio thread: one parameter's plain value, read from the parameter itself (see plainValue),
    // with the type check done once when the effect is built.
    class Source {
    public:
        Source() = default;
        explicit Source(const juce::RangedAudioParameter* p) noexcept
            : parameter(p), floating(dynamic_cast<const juce::AudioParameterFloat*>(p)) {}
        double get() const noexcept {
            return floating != nullptr ? static_cast<double>(floating->get()) : static_cast<double>(parameter->convertFrom0to1(parameter->getValue()));
        }
    private:
        const juce::RangedAudioParameter* parameter{};
        const juce::AudioParameterFloat* floating{};
    };
    double value(const Source& p) const noexcept { return p.get(); }
    Source source(const char* id) const { return Source(parameters.getParameter(id)); }
    static BusesProperties buses(bool sidechainInput) {
        auto properties = BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                           .withOutput("Output", juce::AudioChannelSet::stereo(), true);
        return sidechainInput ? properties.withInput("Sidechain", juce::AudioChannelSet::stereo(), false) : properties;
    }
    // A NaN or infinity from upstream would poison feedback paths for good.
    static void sanitise(float* left, float* right, int count) noexcept {
        for (int i = 0; i < count; ++i) {
            if (!dsp::finite(left[i])) left[i] = 0.0f;
            if (!dsp::finite(right[i])) right[i] = 0.0f;
        }
    }
    std::atomic<double> rate{44100.0};
    bool prepared{false};
    const Info& info;
};

// ---- Equaliser --------------------------------------------------------------

class EqEffect final : public Effect {
public:
    EqEffect() : Effect(catalog[0], layout()) {
        for (std::size_t i = 0; i < pointers.size(); ++i) pointers[i] = source(names()[i]);
    }
    void prepareToPlay(double sampleRate, int) override { rate = sampleRate; equaliser.prepare(sampleRate); prepared = true; }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        float* left = buffer.getWritePointer(0);
        float* right = buffer.getWritePointer(1);
        sanitise(left, right, buffer.getNumSamples());
        equaliser.process(left, right, buffer.getNumSamples(), settings());
    }
    double getTailLengthSeconds() const override { return 0.1; }
    dsp::ParametricEq::Settings settings() const noexcept {
        dsp::ParametricEq::Settings s;
        s.band[0] = {value(pointers[0]), value(pointers[1]), 0.7071};
        s.band[1] = {value(pointers[2]), value(pointers[3]), value(pointers[4])};
        s.band[2] = {value(pointers[5]), value(pointers[6]), value(pointers[7])};
        s.band[3] = {value(pointers[8]), value(pointers[9]), 0.7071};
        s.outputDb = value(pointers[10]);
        return s;
    }

private:
    static const std::array<const char*, 11>& names() {
        static const std::array<const char*, 11> n{eq::lowFreq, eq::lowGain, eq::m1Freq, eq::m1Gain, eq::m1Q, eq::m2Freq,
            eq::m2Gain, eq::m2Q, eq::highFreq, eq::highGain, eq::output};
        return n;
    }
    static Layout layout() {
        Layout l;
        const auto hz = frequencyFormat();
        const auto q = plainFormat();
        l.add(floatParameter(eq::lowFreq, "Low shelf frequency", {20, 500, 100}, 100, hz));
        l.add(floatParameter(eq::lowGain, "Low shelf gain", {-18, 18, 0}, 0, dbFormat()));
        l.add(floatParameter(eq::m1Freq, "Low-mid frequency", {50, 5000, 500}, 400, hz));
        l.add(floatParameter(eq::m1Gain, "Low-mid gain", {-18, 18, 0}, 0, dbFormat()));
        l.add(floatParameter(eq::m1Q, "Low-mid Q", {0.2f, 10, 1}, 1, q));
        l.add(floatParameter(eq::m2Freq, "High-mid frequency", {200, 16000, 2500}, 3000, hz));
        l.add(floatParameter(eq::m2Gain, "High-mid gain", {-18, 18, 0}, 0, dbFormat()));
        l.add(floatParameter(eq::m2Q, "High-mid Q", {0.2f, 10, 1}, 1, q));
        l.add(floatParameter(eq::highFreq, "High shelf frequency", {1000, 20000, 6000}, 8000, hz));
        l.add(floatParameter(eq::highGain, "High shelf gain", {-18, 18, 0}, 0, dbFormat()));
        l.add(floatParameter(eq::output, "Output", {-12, 12, 0}, 0, dbFormat()));
        return l;
    }
    std::array<Source, 11> pointers{};
    dsp::ParametricEq equaliser;
};

// ---- Compressor ---------------------------------------------------------------

class CompressorEffect final : public Effect {
public:
    CompressorEffect() : Effect(catalog[1], layout(), true) {
        threshold = source(comp::threshold); ratio = source(comp::ratio); attack = source(comp::attack); release = source(comp::release);
        knee = source(comp::knee); makeup = source(comp::makeup); mix = source(comp::mix);
    }
    void prepareToPlay(double sampleRate, int) override { rate = sampleRate; compressor.prepare(sampleRate); prepared = true; }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        float* left = buffer.getWritePointer(0);
        float* right = buffer.getWritePointer(1);
        sanitise(left, right, buffer.getNumSamples());
        const auto key = sidechainKey(buffer);   // another track's signal, when the host keys it
        raise(inputPeak, blockPeak(left, right, buffer.getNumSamples()));
        compressor.process(left, right, buffer.getNumSamples(), settings(), key.first, key.second);
        raise(outputPeak, blockPeak(left, right, buffer.getNumSamples()));
        reduction.store(static_cast<float>(compressor.lastBlockReductionDb()), std::memory_order_relaxed);
        heard.store(true, std::memory_order_release);
    }
    double getTailLengthSeconds() const override { return 0.0; }
    dsp::Compressor::Settings settings() const noexcept {
        return {value(threshold), value(ratio), value(attack), value(release), value(knee), value(makeup), value(mix)};
    }
    // Gain reduction in the most recent block, for the editor's meter.
    float gainReductionDb() const noexcept { return reduction.load(std::memory_order_relaxed); }
    // The highest input and output peak (linear, louder side) since the last call, for the editor's meters.
    // Not fresh: no block has run since then, because audio stopped or the effect is bypassed.
    struct Levels { float input{}, output{}; bool fresh{}; };
    Levels takeLevels() noexcept {
        const bool fresh = heard.exchange(false, std::memory_order_acquire);
        return {inputPeak.exchange(0.0f, std::memory_order_relaxed), outputPeak.exchange(0.0f, std::memory_order_relaxed), fresh};
    }

private:
    static Layout layout() {
        Layout l;
        l.add(floatParameter(comp::threshold, "Threshold", {-60, 0, -24}, -18, dbFormat()));
        l.add(floatParameter(comp::ratio, "Ratio", {1, 20, 4}, 4, plainFormat(" : 1", 1)));
        l.add(floatParameter(comp::attack, "Attack", {0.1f, 200, 10}, 10, millisecondsFormat()));
        l.add(floatParameter(comp::release, "Release", {5, 2000, 150}, 120, millisecondsFormat()));
        l.add(floatParameter(comp::knee, "Knee", {0, 24, 0}, 6, dbFormat()));
        l.add(floatParameter(comp::makeup, "Make-up gain", {0, 24, 0}, 0, dbFormat()));
        l.add(floatParameter(comp::mix, "Mix", {0, 1, 0}, 1, percentFormat()));
        return l;
    }
    Source threshold, ratio, attack, release, knee, makeup, mix;
    std::atomic<float> reduction{0.0f}, inputPeak{0.0f}, outputPeak{0.0f};
    std::atomic<bool> heard{false};
    dsp::Compressor compressor;
};

// ---- Gate ---------------------------------------------------------------------

class GateEffect final : public Effect {
public:
    GateEffect() : Effect(catalog[7], layout(), true) {
        threshold = source(gate::threshold); range = source(gate::range); attack = source(gate::attack);
        hold = source(gate::hold); release = source(gate::release);
    }
    void prepareToPlay(double sampleRate, int) override { rate = sampleRate; engine.prepare(sampleRate); prepared = true; }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        float* left = buffer.getWritePointer(0);
        float* right = buffer.getWritePointer(1);
        sanitise(left, right, buffer.getNumSamples());
        const auto key = sidechainKey(buffer);   // another track's, bus's or return's signal, when the host keys it
        raise(inputPeak, blockPeak(left, right, buffer.getNumSamples()));
        engine.process(left, right, buffer.getNumSamples(), settings(), key.first, key.second);
        raise(outputPeak, blockPeak(left, right, buffer.getNumSamples()));
        attenuation.store(static_cast<float>(engine.lastBlockAttenuationDb()), std::memory_order_relaxed);
        heard.store(true, std::memory_order_release);
    }
    double getTailLengthSeconds() const override { return 0.0; }
    dsp::Gate::Settings settings() const noexcept {
        return {value(threshold), value(range), value(attack), value(hold), value(release)};
    }
    // How far the gate turned the sound down in the most recent block, for the editor's meter.
    float attenuationDb() const noexcept { return attenuation.load(std::memory_order_relaxed); }
    // The highest peaks (linear, louder side) coming in and leaving since the last call, and how far the latest
    // block was turned down, for the Field Station window. Not fresh: no block has run since then.
    struct Activity { float input{}, output{}, attenuationDb{}; bool fresh{}; };
    Activity takeActivity() noexcept {
        const bool fresh = heard.exchange(false, std::memory_order_acquire);
        return {inputPeak.exchange(0.0f, std::memory_order_relaxed), outputPeak.exchange(0.0f, std::memory_order_relaxed), attenuationDb(), fresh};
    }

private:
    static Layout layout() {
        Layout l;
        l.add(floatParameter(gate::threshold, "Threshold", {-80, 0, -30}, -40, dbFormat()));
        l.add(floatParameter(gate::range, "Range", {-80, 0, -24}, -80, dbFormat()));
        l.add(floatParameter(gate::attack, "Attack", {0.05f, 50, 2}, 1, millisecondsFormat()));
        l.add(floatParameter(gate::hold, "Hold", {0, 500, 60}, 50, millisecondsFormat()));
        l.add(floatParameter(gate::release, "Release", {5, 2000, 150}, 150, millisecondsFormat()));
        return l;
    }
    Source threshold, range, attack, hold, release;
    std::atomic<float> attenuation{0.0f}, inputPeak{0.0f}, outputPeak{0.0f};
    std::atomic<bool> heard{false};
    dsp::Gate engine;
};

// ---- Saturator ----------------------------------------------------------------

class SaturatorEffect final : public Effect {
public:
    SaturatorEffect() : Effect(catalog[6], layout()) {
        drive = source(saturator::drive); character = source(saturator::character); tone = source(saturator::tone);
        mix = source(saturator::mix); output = source(saturator::output);
        setLatencySamples(dsp::Saturator::latency); // fixed: the oversampling filters
    }
    void prepareToPlay(double sampleRate, int) override {
        rate = sampleRate; engine.prepare(sampleRate);
        setLatencySamples(dsp::Saturator::latency); // the host delays every other track to match
        prepared = true;
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        float* left = buffer.getWritePointer(0);
        float* right = buffer.getWritePointer(1);
        sanitise(left, right, buffer.getNumSamples());
        raise(inputPeak, blockPeak(left, right, buffer.getNumSamples()));
        engine.process(left, right, buffer.getNumSamples(), settings());
        heard.store(true, std::memory_order_release);
    }
    double getTailLengthSeconds() const override { return 0.01; }
    // The highest peak (linear, louder side) coming in since the last call, for the Field Station window.
    // Not fresh: no block has run since then.
    struct Activity { float input{}; bool fresh{}; };
    Activity takeActivity() noexcept {
        const bool fresh = heard.exchange(false, std::memory_order_acquire);
        return {inputPeak.exchange(0.0f, std::memory_order_relaxed), fresh};
    }
    dsp::Saturator::Settings settings() const noexcept {
        dsp::Saturator::Settings s;
        s.curve = static_cast<dsp::SaturationCurve>(std::clamp(static_cast<int>(value(character) + 0.5), 0, 2));
        s.driveDb = value(drive); s.toneHz = value(tone); s.mix = value(mix); s.outputDb = value(output);
        return s;
    }

private:
    static Layout layout() {
        Layout l;
        l.add(floatParameter(saturator::drive, "Drive", {0, 36, 12}, 6, dbFormat()));
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{saturator::character, 1}, "Character", saturator::characterNames(), 0));
        l.add(floatParameter(saturator::tone, "Tone", {500, 20000, 4000}, 20000,
            Format{[](float v, int) { return v >= 19999.0f ? juce::String("Open") : formatFrequency(v); },
                   [](const juce::String& t) { return t.containsIgnoreCase("open") ? 20000.0f : parseFrequency(t); }}));
        l.add(floatParameter(saturator::mix, "Mix", {0, 1, 0}, 1, percentFormat()));
        l.add(floatParameter(saturator::output, "Output", {-24, 12, 0}, 0, dbFormat()));
        return l;
    }
    Source drive, character, tone, mix, output;
    std::atomic<float> inputPeak{0.0f};
    std::atomic<bool> heard{false};
    dsp::Saturator engine;
};

// ---- Reverb -------------------------------------------------------------------

class ReverbEffect final : public Effect {
public:
    static constexpr int scratchSize = 512;
    // Wet level calibration: a steady signal comes back from the reverb at about
    // the level it went in (checked by the tests), so Mix behaves like a crossfade.
    static constexpr float wetCalibration = 0.72f;

    ReverbEffect() : Effect(catalog[2], layout()) {
        size = source(reverb::size); damping = source(reverb::damping); width = source(reverb::width);
        preDelay = source(reverb::preDelay); mix = source(reverb::mix);
    }
    void prepareToPlay(double sampleRate, int) override {
        rate = sampleRate;
        // setSampleRate snaps JUCE's internal smoothing to the parameters set just before it, so the
        // reverb starts at the current settings (and no allocation is left for the audio thread).
        engine.setParameters(currentParameters());
        engine.setSampleRate(sampleRate);
        engine.reset();
        const int maxPre = static_cast<int>(std::ceil(0.1 * sampleRate)) + 8;
        preLeft.prepare(maxPre); preRight.prepare(maxPre);
        prepared = true;
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        float* left = buffer.getWritePointer(0);
        float* right = buffer.getWritePointer(1);
        const int total = buffer.getNumSamples();
        sanitise(left, right, total);
        engine.setParameters(currentParameters());
        const double delaySamples = value(preDelay) * 0.001 * rate;
        const float wetMix = static_cast<float>(std::clamp(value(mix), 0.0, 1.0));
        for (int start = 0; start < total; start += scratchSize) {
            const int n = std::min(scratchSize, total - start);
            for (int i = 0; i < n; ++i) {
                const float inL = left[start + i], inR = right[start + i];
                if (delaySamples >= 2.0) {
                    wetLeft[static_cast<std::size_t>(i)] = preLeft.read(delaySamples); wetRight[static_cast<std::size_t>(i)] = preRight.read(delaySamples);
                } else { wetLeft[static_cast<std::size_t>(i)] = inL; wetRight[static_cast<std::size_t>(i)] = inR; }
                preLeft.push(inL); preRight.push(inR);
            }
            engine.processStereo(wetLeft.data(), wetRight.data(), n);
            for (int i = 0; i < n; ++i) {
                left[start + i] = left[start + i] * (1.0f - wetMix) + wetLeft[static_cast<std::size_t>(i)] * wetMix;
                right[start + i] = right[start + i] * (1.0f - wetMix) + wetRight[static_cast<std::size_t>(i)] * wetMix;
            }
        }
    }
    // Time for the reverb to fall 60 dB (about the slowest comb filter), plus pre-delay.
    static double tailSecondsFor(double roomSize, double preDelayMs) {
        const double feedback = 0.7 + 0.28 * std::clamp(roomSize, 0.0, 1.0);
        return std::min(30.0, 0.0367 * std::log(1000.0) / -std::log(feedback) + preDelayMs * 0.001 + 0.05);
    }
    double getTailLengthSeconds() const override { return tailSecondsFor(value(size), value(preDelay)); }

private:
    juce::Reverb::Parameters currentParameters() const {
        juce::Reverb::Parameters p;
        p.roomSize = static_cast<float>(value(size)); p.damping = static_cast<float>(value(damping));
        p.width = static_cast<float>(value(width)); p.wetLevel = wetCalibration; p.dryLevel = 0.0f; p.freezeMode = 0.0f;
        return p;
    }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(reverb::size, "Size", {0, 1, 0}, 0.5f, percentFormat()));
        l.add(floatParameter(reverb::damping, "Damping", {0, 1, 0}, 0.5f, percentFormat()));
        l.add(floatParameter(reverb::width, "Width", {0, 1, 0}, 1.0f, percentFormat()));
        l.add(floatParameter(reverb::preDelay, "Pre-delay", {0, 100, 0}, 10, millisecondsFormat()));
        l.add(floatParameter(reverb::mix, "Mix", {0, 1, 0}, 0.25f, percentFormat()));
        return l;
    }
    Source size, damping, width, preDelay, mix;
    juce::Reverb engine;
    dsp::FractionalDelayLine preLeft, preRight;
    std::array<float, scratchSize> wetLeft{}, wetRight{};
};

// ---- Delay --------------------------------------------------------------------

class DelayEffect final : public Effect {
public:
    DelayEffect() : Effect(catalog[3], layout()) {
        time = source(delay::time); sync = source(delay::sync); division = source(delay::division); feedback = source(delay::feedback);
        pingPong = source(delay::pingPong); tone = source(delay::tone); mix = source(delay::mix);
    }
    void prepareToPlay(double sampleRate, int) override { rate = sampleRate; engine.prepare(sampleRate); prepared = true; }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        float* left = buffer.getWritePointer(0);
        float* right = buffer.getWritePointer(1);
        sanitise(left, right, buffer.getNumSamples());
        const auto s = settings(hostTempo());
        lastTimeMs.store(s.timeMs, std::memory_order_relaxed);
        engine.process(left, right, buffer.getNumSamples(), s);
    }
    double getTailLengthSeconds() const override {
        return dsp::delayTailSeconds(lastTimeMs.load(std::memory_order_relaxed), value(feedback));
    }
    // The delay time in milliseconds for the current controls at a given tempo.
    dsp::StereoDelay::Settings settings(double bpm) const noexcept {
        const double ms = value(sync) > 0.5f ? dsp::syncedDelayMs(static_cast<int>(value(division) + 0.5), bpm) : value(time);
        return {ms, value(feedback), value(tone), value(mix), value(pingPong) > 0.5};
    }

private:
    double hostTempo() const noexcept {
        if (auto* head = getPlayHead())
            if (auto position = head->getPosition())
                if (auto bpm = position->getBpm()) return *bpm;
        return 120.0;
    }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(delay::time, "Time", {1, 2000, 300}, 350, millisecondsFormat()));
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{delay::sync, 1}, "Tempo sync", false));
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{delay::division, 1}, "Sync division",
            juce::StringArray{"1/16", "1/8 triplet", "1/8", "1/8 dotted", "1/4", "1/4 dotted", "1/2", "1 bar"}, 2));
        l.add(floatParameter(delay::feedback, "Feedback", {0, 0.95f, 0}, 0.4f, percentFormat()));
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{delay::pingPong, 1}, "Ping-pong", false));
        l.add(floatParameter(delay::tone, "Tone", {500, 20000, 4000}, 12000,
            Format{[](float v, int) { return v >= 19999.0f ? juce::String("Open") : formatFrequency(v); },
                   [](const juce::String& t) { return t.containsIgnoreCase("open") ? 20000.0f : parseFrequency(t); }}));
        l.add(floatParameter(delay::mix, "Mix", {0, 1, 0}, 0.3f, percentFormat()));
        return l;
    }
    Source time, sync, division, feedback, pingPong, tone, mix;
    std::atomic<double> lastTimeMs{350.0};
    dsp::StereoDelay engine;
};

// ---- Limiter ------------------------------------------------------------------

class LimiterEffect final : public Effect {
public:
    LimiterEffect() : Effect(catalog[4], layout()) {
        gain = source(limiter::gain); ceiling = source(limiter::ceiling); release = source(limiter::release);
        truePeak = parameters.getParameter(limiter::truePeak);
    }
    void prepareToPlay(double sampleRate, int) override {
        rate = sampleRate; engine.prepare(sampleRate);
        setLatencySamples(engine.latencySamples()); // the host delays every other track to match
        prepared = true;
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        float* left = buffer.getWritePointer(0);
        float* right = buffer.getWritePointer(1);
        sanitise(left, right, buffer.getNumSamples());
        engine.process(left, right, buffer.getNumSamples(), settings());
        const float held = static_cast<float>(engine.lastBlockReductionDb());
        reduction.store(held, std::memory_order_relaxed);
        raise(outputPeak, blockPeak(left, right, buffer.getNumSamples()));
        raise(heldPeak, held);
        heard.store(true, std::memory_order_release);
    }
    double getTailLengthSeconds() const override { return dsp::Limiter::lookaheadMs * 0.001; }
    dsp::Limiter::Settings settings() const noexcept { return {value(gain), value(ceiling), value(release), truePeak->getValue() >= 0.5f}; }
    float gainReductionDb() const noexcept { return reduction.load(std::memory_order_relaxed); }
    // The highest output peak (linear, louder side) and the most held back (dB) since the last call, for the
    // Field Station window. Not fresh: no block has run since then.
    struct Activity { float output{}, heldDb{}; bool fresh{}; };
    Activity takeActivity() noexcept {
        const bool fresh = heard.exchange(false, std::memory_order_acquire);
        return {outputPeak.exchange(0.0f, std::memory_order_relaxed), heldPeak.exchange(0.0f, std::memory_order_relaxed), fresh};
    }

private:
    static Layout layout() {
        Layout l;
        l.add(floatParameter(limiter::gain, "Gain", {0, 24, 0}, 0, dbFormat()));
        l.add(floatParameter(limiter::ceiling, "Ceiling", {-12, 0, 0}, -0.3f, dbFormat(" dBFS")));
        l.add(floatParameter(limiter::release, "Release", {10, 1000, 100}, 100, millisecondsFormat()));
        // Off by default so a saved project (which has no such parameter) sounds as it did.
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{limiter::truePeak, 1}, "True peak", false));
        return l;
    }
    Source gain, ceiling, release;
    juce::RangedAudioParameter* truePeak{};
    std::atomic<float> reduction{0.0f}, outputPeak{0.0f}, heldPeak{0.0f};
    std::atomic<bool> heard{false};
    dsp::Limiter engine;
};

// ---- Filter -------------------------------------------------------------------

class FilterEffect final : public Effect {
public:
    FilterEffect() : Effect(catalog[5], layout()) {
        mode = source(filter::mode); slope = source(filter::slope); cutoff = source(filter::cutoff); resonance = source(filter::resonance);
        mix = source(filter::mix); output = source(filter::output);
    }
    void prepareToPlay(double sampleRate, int) override { rate = sampleRate; engine.prepare(sampleRate); prepared = true; }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        float* left = buffer.getWritePointer(0);
        float* right = buffer.getWritePointer(1);
        sanitise(left, right, buffer.getNumSamples());
        engine.process(left, right, buffer.getNumSamples(), settings());
    }
    // A resonant filter rings on after its input stops; the tail follows cutoff and resonance.
    double getTailLengthSeconds() const override {
        const auto s = settings();
        return dsp::filterTailSeconds(s.frequency, s.resonance, s.steep);
    }
    dsp::MultimodeFilter::Settings settings() const noexcept {
        dsp::MultimodeFilter::Settings s;
        s.mode = static_cast<dsp::FilterMode>(std::clamp(static_cast<int>(value(mode) + 0.5), 0, 3));
        s.steep = value(slope) > 0.5;
        s.frequency = value(cutoff); s.resonance = value(resonance); s.mix = value(mix); s.outputDb = value(output);
        return s;
    }

private:
    static Layout layout() {
        Layout l;
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{filter::mode, 1}, "Mode", filter::modeNames(), 0));
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{filter::slope, 1}, "Slope", filter::slopeNames(), 0));
        l.add(floatParameter(filter::cutoff, "Cutoff", {20, 20000, 1000}, 1000, frequencyFormat()));
        l.add(floatParameter(filter::resonance, "Resonance (Q)", {0.5f, 10, 1.5f}, 0.7071f, plainFormat()));
        l.add(floatParameter(filter::mix, "Mix", {0, 1, 0}, 1, percentFormat()));
        l.add(floatParameter(filter::output, "Output", {-12, 12, 0}, 0, dbFormat()));
        return l;
    }
    Source mode, slope, cutoff, resonance, mix, output;
    dsp::MultimodeFilter engine;
};

// ---- Chorus -------------------------------------------------------------------
class ChorusEffect final : public Effect {
public:
    ChorusEffect() : Effect(catalog[8], layout()) { speed = source(chorus::rate); depth = source(chorus::depth); mix = source(chorus::mix); }
    void prepareToPlay(double sampleRate, int) override { rate = sampleRate; engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); swept.store(0.0, std::memory_order_relaxed); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), settings());
        swept.store(engine.position(), std::memory_order_relaxed);
    }
    // For the window: how far through its sweep the effect is, 0 to 1. It stays put while no sound runs.
    double sweepPosition() const noexcept { return swept.load(std::memory_order_relaxed); }
    dsp::StereoChorus::Settings settings() const noexcept { return {value(speed), value(depth), value(mix)}; }
    double getTailLengthSeconds() const override { return dsp::StereoChorus::tailSeconds; }
private:
    static Layout layout() {
        Layout l;
        l.add(floatParameter(chorus::rate, "Rate", {.05f, 5, .8f}, .8f, plainFormat(" Hz")));
        l.add(floatParameter(chorus::depth, "Depth", {0, 1, 0}, .5f, percentFormat()));
        l.add(floatParameter(chorus::mix, "Mix", {0, 1, 0}, .35f, percentFormat()));
        return l;
    }
    Source speed, depth, mix;
    dsp::StereoChorus engine;
    std::atomic<double> swept{0.0};
};

// ---- Phaser -------------------------------------------------------------------
class PhaserEffect final : public Effect {
public:
    PhaserEffect() : Effect(catalog[9], layout()) { speed = parameter(phaser::rate); depth = parameter(phaser::depth); feedback = parameter(phaser::feedback); mix = parameter(phaser::mix); }
    void prepareToPlay(double sampleRate, int) override { rate = sampleRate; engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), settings());
    }
    dsp::StereoPhaser::Settings settings() const noexcept { return {speed->get(), depth->get(), feedback->get(), mix->get()}; }
    double getTailLengthSeconds() const override { return dsp::StereoPhaser::tailSeconds; }
private:
    juce::AudioParameterFloat* parameter(const char* id) { return static_cast<juce::AudioParameterFloat*>(parameters.getParameter(id)); }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(phaser::rate, "Rate", {.05f, 5, .8f}, .5f, plainFormat(" Hz")));
        l.add(floatParameter(phaser::depth, "Depth", {0, 1, 0}, .7f, percentFormat()));
        l.add(floatParameter(phaser::feedback, "Feedback", {0, .85f, 0}, .3f, percentFormat()));
        l.add(floatParameter(phaser::mix, "Mix", {0, 1, 0}, .5f, percentFormat()));
        return l;
    }
    juce::AudioParameterFloat *speed{}, *depth{}, *feedback{}, *mix{};
    dsp::StereoPhaser engine;
};

// ---- Transient shaper ---------------------------------------------------------
class TransientEffect final : public Effect {
public:
    TransientEffect() : Effect(catalog[10], layout()) {
        attack = parameter(transient::attack); sustain = parameter(transient::sustain);
        mix = parameter(transient::mix); output = parameter(transient::output);
    }
    void prepareToPlay(double sampleRate, int) override { rate = sampleRate; engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), settings());
    }
    dsp::TransientShaper::Settings settings() const noexcept { return {attack->get(), sustain->get(), mix->get(), output->get()}; }
    double getTailLengthSeconds() const override { return 0; }
private:
    juce::AudioParameterFloat* parameter(const char* id) { return static_cast<juce::AudioParameterFloat*>(parameters.getParameter(id)); }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(transient::attack, "Attack", {-12, 12, 0}, 0, dbFormat()));
        l.add(floatParameter(transient::sustain, "Sustain", {-12, 12, 0}, 0, dbFormat()));
        l.add(floatParameter(transient::mix, "Mix", {0, 1, 0}, 1, percentFormat()));
        l.add(floatParameter(transient::output, "Output", {-12, 12, 0}, 0, dbFormat()));
        return l;
    }
    juce::AudioParameterFloat *attack{}, *sustain{}, *mix{}, *output{};
    dsp::TransientShaper engine;
};

class BitCrusherEffect final : public Effect {
public:
    BitCrusherEffect() : Effect(catalog[11], layout()) {
        bits = parameter(crusher::bits); reduction = parameter(crusher::reduction); mix = parameter(crusher::mix);
    }
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (prepared && buffer.getNumChannels() >= 2) engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), {bits->get(), reduction->get(), mix->get()});
    }
    double getTailLengthSeconds() const override { return 32.0 / std::max(8000.0, getSampleRate()); }
private:
    juce::AudioParameterFloat* parameter(const char* id) { return static_cast<juce::AudioParameterFloat*>(parameters.getParameter(id)); }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(crusher::bits, "Bits", {4, 24, 0}, 12, plainFormat(" bits", 0)));
        l.add(floatParameter(crusher::reduction, "Reduction", {1, 32, 0}, 1, plainFormat(" samples", 0)));
        l.add(floatParameter(crusher::mix, "Mix", {0, 1, 0}, 0, percentFormat()));
        return l;
    }
    juce::AudioParameterFloat *bits{}, *reduction{}, *mix{};
    dsp::BitCrusher engine;
};

class StereoImagerEffect final : public Effect {
public:
    StereoImagerEffect() : Effect(catalog[12], layout()) {
        width = parameter(imager::width); mix = parameter(imager::mix); output = parameter(imager::output);
    }
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (prepared && buffer.getNumChannels() >= 2) engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), {width->get(), mix->get(), output->get()});
    }
    double getTailLengthSeconds() const override { return 0; }
private:
    juce::AudioParameterFloat* parameter(const char* id) { return static_cast<juce::AudioParameterFloat*>(parameters.getParameter(id)); }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(imager::width, "Width", {0, 2, 0}, 1, percentFormat()));
        l.add(floatParameter(imager::mix, "Mix", {0, 1, 0}, 1, percentFormat()));
        l.add(floatParameter(imager::output, "Output", {-12, 12, 0}, 0, dbFormat()));
        return l;
    }
    juce::AudioParameterFloat *width{}, *mix{}, *output{};
    dsp::StereoImager engine;
};

class FlangerEffect final : public Effect {
public:
    FlangerEffect() : Effect(catalog[13], layout()) {
        speed = parameter(flanger::rate); depth = parameter(flanger::depth);
        feedback = parameter(flanger::feedback); mix = parameter(flanger::mix);
    }
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (prepared && buffer.getNumChannels() >= 2) engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), {speed->get(), depth->get(), feedback->get(), mix->get()});
    }
    double getTailLengthSeconds() const override { return dsp::StereoFlanger::tailSeconds; }
private:
    juce::AudioParameterFloat* parameter(const char* id) { return static_cast<juce::AudioParameterFloat*>(parameters.getParameter(id)); }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(flanger::rate, "Rate", {.05f, 5, .8f}, .25f, plainFormat(" Hz")));
        l.add(floatParameter(flanger::depth, "Depth", {0, 1, 0}, .7f, percentFormat()));
        l.add(floatParameter(flanger::feedback, "Feedback", {-.85f, .85f, 0}, .35f, percentFormat()));
        l.add(floatParameter(flanger::mix, "Mix", {0, 1, 0}, .5f, percentFormat()));
        return l;
    }
    juce::AudioParameterFloat *speed{}, *depth{}, *feedback{}, *mix{};
    dsp::StereoFlanger engine;
};

class DeEsserEffect final : public Effect {
public:
    DeEsserEffect() : Effect(catalog[14], layout()) {
        frequency = parameter(deesser::frequency); threshold = parameter(deesser::threshold);
        reduction = parameter(deesser::reduction); mix = parameter(deesser::mix);
    }
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (prepared && buffer.getNumChannels() >= 2) engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), {frequency->get(), threshold->get(), reduction->get(), mix->get()});
        heldBack[0].store(static_cast<float>(engine.reductionDb()), std::memory_order_relaxed);
        heard.store(true, std::memory_order_release);
    }
    // The gain held back after the last block, for the Field Station window. Not fresh: no block since the last call.
    struct Activity { std::array<float, 1> heldDb{}; bool fresh{}; };
    Activity takeActivity() noexcept {
        Activity now;
        now.fresh = heard.exchange(false, std::memory_order_acquire);
        for (std::size_t i = 0; i < heldBack.size(); ++i) now.heldDb[i] = heldBack[i].load(std::memory_order_relaxed);
        return now;
    }
    double getTailLengthSeconds() const override { return dsp::DeEsser::tailSeconds; }
private:
    juce::AudioParameterFloat* parameter(const char* id) { return static_cast<juce::AudioParameterFloat*>(parameters.getParameter(id)); }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(deesser::frequency, "Frequency", {2000, 12000, 5000}, 5000, frequencyFormat()));
        l.add(floatParameter(deesser::threshold, "Threshold", {-60, 0, 0}, -18, dbFormat(" dBFS")));
        l.add(floatParameter(deesser::reduction, "Reduction", {0, 18, 0}, 6, dbFormat()));
        l.add(floatParameter(deesser::mix, "Mix", {0, 1, 0}, 1, percentFormat()));
        return l;
    }
    juce::AudioParameterFloat *frequency{}, *threshold{}, *reduction{}, *mix{};
    std::array<std::atomic<float>, 1> heldBack{};
    std::atomic<bool> heard{false};
    dsp::DeEsser engine;
};

class MultibandEffect final : public Effect {
public:
    MultibandEffect() : Effect(catalog[15], layout()) {
        for (std::size_t i = 0; i < controls.size(); ++i)
            controls[i] = static_cast<juce::AudioParameterFloat*>(parameters.getParameter(multiband::ids[i]));
    }
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (prepared && buffer.getNumChannels() >= 2) engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(),
            {{controls[0]->get(), controls[1]->get(), controls[2]->get()}, controls[3]->get(), controls[4]->get(), controls[5]->get(), controls[6]->get(), controls[7]->get()});
        heldBack[0].store(static_cast<float>(engine.reductionDb(0)), std::memory_order_relaxed);
        heldBack[1].store(static_cast<float>(engine.reductionDb(1)), std::memory_order_relaxed);
        heldBack[2].store(static_cast<float>(engine.reductionDb(2)), std::memory_order_relaxed);
        heard.store(true, std::memory_order_release);
    }
    // The gain held back after the last block, for the Field Station window. Not fresh: no block since the last call.
    struct Activity { std::array<float, 3> heldDb{}; bool fresh{}; };
    Activity takeActivity() noexcept {
        Activity now;
        now.fresh = heard.exchange(false, std::memory_order_acquire);
        for (std::size_t i = 0; i < heldBack.size(); ++i) now.heldDb[i] = heldBack[i].load(std::memory_order_relaxed);
        return now;
    }
    double getTailLengthSeconds() const override { return dsp::MultibandCompressor::tailSeconds; }
private:
    static Layout layout() {
        Layout l;
        l.add(floatParameter(multiband::low, "Low threshold", {-60, 0, 0}, -18, dbFormat(" dBFS")));
        l.add(floatParameter(multiband::mid, "Mid threshold", {-60, 0, 0}, -18, dbFormat(" dBFS")));
        l.add(floatParameter(multiband::high, "High threshold", {-60, 0, 0}, -18, dbFormat(" dBFS")));
        l.add(floatParameter(multiband::ratio, "Ratio", {1, 20, 4}, 4, plainFormat(" : 1", 1)));
        l.add(floatParameter(multiband::attack, "Attack", {.1f, 200, 10}, 10, millisecondsFormat()));
        l.add(floatParameter(multiband::release, "Release", {5, 2000, 150}, 120, millisecondsFormat()));
        l.add(floatParameter(multiband::output, "Output", {-12, 12, 0}, 0, dbFormat()));
        l.add(floatParameter(multiband::mix, "Mix", {0, 1, 0}, 1, percentFormat()));
        return l;
    }
    std::array<juce::AudioParameterFloat*, 8> controls{};
    std::array<std::atomic<float>, 3> heldBack{};
    std::atomic<bool> heard{false};
    dsp::MultibandCompressor engine;
};

class ConvolutionEffect final : public Effect {
public:
    ConvolutionEffect() : Effect(catalog[16], layout()) {
        tone = parameter(convolution::tone); output = parameter(convolution::output); mix = parameter(convolution::mix);
    }
    void prepareToPlay(double sampleRate, int) override {
        if (!engine.prepareCustom(sampleRate, responseRate, responseLeft, responseRight))
            engine.prepare(sampleRate);
        setLatencySamples(dsp::ConvolutionReverb::latency); prepared = true;
    }
    // State and preparation run on the host control path. Audio processing only
    // reads the prepared engine, so staging a response never changes a live kernel.
    bool setResponseForNextPrepare(double sourceRate, std::vector<float> left, std::vector<float> right = {}) {
        if (!dsp::ConvolutionReverb::validCustomResponse(sourceRate, left, right)) return false;
        responseRate = sourceRate;
        responseLeft = std::move(left);
        responseRight = std::move(right);
        return true;
    }
    bool useChamberForNextPrepare() {
        if (responseLeft.empty()) return false;
        responseLeft.clear();
        responseRight.clear();
        responseRate = 0;
        return true;
    }
    void getStateInformation(juce::MemoryBlock& destination) override {
        Effect::getStateInformation(destination);
        if (responseLeft.empty()) return;
        if (auto xml = getXmlFromBinary(destination.getData(), static_cast<int>(destination.getSize()))) {
            juce::MemoryOutputStream data;
            data.writeDouble(responseRate);
            data.writeInt(static_cast<int>(responseLeft.size()));
            data.writeInt(responseRight.empty() ? 1 : 2);
            for (float sample : responseLeft) data.writeFloat(sample);
            for (float sample : responseRight) data.writeFloat(sample);
            xml->createNewChildElement(responseTag)->addTextElement(
                juce::Base64::toBase64(data.getData(), data.getDataSize()));
            copyXmlToBinary(*xml, destination);
        }
    }
    void setStateInformation(const void* data, int size) override {
        const auto xml = getXmlFromBinary(data, size);
        if (!xml || !xml->hasTagName(parameters.state.getType())) return;
        const auto* response = xml->getChildByName(responseTag);
        useChamberForNextPrepare();
        if (response) restoreResponse(response->getAllSubText());
        xml->deleteAllChildElementsWithTagName(responseTag);
        parameters.replaceState(juce::ValueTree::fromXml(*xml));
    }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (prepared && buffer.getNumChannels() >= 2) engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), {tone->get(), output->get(), mix->get()});
    }
    double getTailLengthSeconds() const override { return engine.tailSeconds(); }
    // The impulse response loaded in place of the chamber (empty for the chamber). Control thread only.
    const std::vector<float>& customResponse() const noexcept { return responseLeft; }
private:
    static constexpr auto responseTag = "ConvolutionResponseV1";
    void restoreResponse(const juce::String& encoded) {
        constexpr int headerBytes = 16;
        constexpr int maxFrames = dsp::ConvolutionReverb::maxSourceRate *
            dsp::ConvolutionReverb::maxCustomResponseSeconds;
        constexpr int maxBytes = headerBytes + 2 * maxFrames * sizeof(float);
        if (encoded.length() > 4 * ((maxBytes + 2) / 3)) return;
        juce::MemoryOutputStream decoded;
        if (!juce::Base64::convertFromBase64(decoded, encoded) || decoded.getDataSize() < headerBytes) return;
        juce::MemoryInputStream input(decoded.getData(), decoded.getDataSize(), false);
        const double sourceRate = input.readDouble();
        const int frames = input.readInt(), channels = input.readInt();
        if (frames <= 0 || frames > maxFrames || (channels != 1 && channels != 2) ||
            decoded.getDataSize() != headerBytes + frames * channels * sizeof(float)) return;
        std::vector<float> left(frames), right(channels == 2 ? frames : 0);
        for (auto& sample : left) sample = input.readFloat();
        for (auto& sample : right) sample = input.readFloat();
        setResponseForNextPrepare(sourceRate, std::move(left), std::move(right));
    }
    juce::AudioParameterFloat* parameter(const char* id) { return static_cast<juce::AudioParameterFloat*>(parameters.getParameter(id)); }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(convolution::tone, "Tone", {500, 16000, 4000}, 10000, frequencyFormat()));
        l.add(floatParameter(convolution::output, "Wet output", {-12, 12, 0}, 0, dbFormat()));
        l.add(floatParameter(convolution::mix, "Mix", {0, 1, 0}, .25f, percentFormat()));
        return l;
    }
    juce::AudioParameterFloat *tone{}, *output{}, *mix{};
    double responseRate{};
    std::vector<float> responseLeft, responseRight;
    dsp::ConvolutionReverb engine;
};

// ---- Utility / Auto Pan / Overdrive (FX-03) ------------------------------------

class UtilityEffect final : public Effect {
public:
    UtilityEffect() : Effect(catalog[19], layout()) {
        gain = parameter(utility::gain); balance = parameter(utility::balance); width = parameter(utility::width);
        mono = parameters.getParameter(utility::mono); invertLeft = parameters.getParameter(utility::invertLeft);
        invertRight = parameters.getParameter(utility::invertRight);
    }
    void prepareToPlay(double sampleRate, int) override { rate = sampleRate; engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), settings());
        const float* left = buffer.getReadPointer(0);
        const float* right = buffer.getReadPointer(1);
        raise(leftPeak, blockPeak(left, left, buffer.getNumSamples()));
        raise(rightPeak, blockPeak(right, right, buffer.getNumSamples()));
        heard.store(true, std::memory_order_release);
    }
    // The highest peak (linear) leaving on each side since the last call, for the Field Station window.
    // Not fresh: no block has run since then.
    struct Activity { float left{}, right{}; bool fresh{}; };
    Activity takeActivity() noexcept {
        const bool fresh = heard.exchange(false, std::memory_order_acquire);
        return {leftPeak.exchange(0.0f, std::memory_order_relaxed), rightPeak.exchange(0.0f, std::memory_order_relaxed), fresh};
    }
    dsp::Utility::Settings settings() const noexcept {
        return {gain->get(), balance->get(), width->get(), mono->getValue() >= 0.5f, invertLeft->getValue() >= 0.5f,
                invertRight->getValue() >= 0.5f};
    }
    double getTailLengthSeconds() const override { return 0; }
private:
    juce::AudioParameterFloat* parameter(const char* id) { return static_cast<juce::AudioParameterFloat*>(parameters.getParameter(id)); }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(utility::gain, "Gain", {-60, 24, 0}, 0, dbFormat()));
        l.add(floatParameter(utility::balance, "Balance", {-1, 1, 0}, 0, percentFormat()));
        l.add(floatParameter(utility::width, "Width", {0, 2, 0}, 1, percentFormat()));
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{utility::mono, 1}, "Mono", false));
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{utility::invertLeft, 1}, "Invert left", false));
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{utility::invertRight, 1}, "Invert right", false));
        return l;
    }
    juce::AudioParameterFloat *gain{}, *balance{}, *width{};
    juce::RangedAudioParameter *mono{}, *invertLeft{}, *invertRight{};
    std::atomic<float> leftPeak{0.0f}, rightPeak{0.0f};
    std::atomic<bool> heard{false};
    dsp::Utility engine;
};

class AutoPanEffect final : public Effect {
public:
    AutoPanEffect() : Effect(catalog[20], layout()) {
        speed = parameter(autopan::rate); depth = parameter(autopan::depth); phase = parameter(autopan::phase);
        mix = parameter(autopan::mix); shape = parameters.getParameter(autopan::shape);
    }
    void prepareToPlay(double sampleRate, int) override { rate = sampleRate; engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); swept.store(0.0, std::memory_order_relaxed); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (prepared && buffer.getNumChannels() >= 2) {
            engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), settings());
            swept.store(engine.position(), std::memory_order_relaxed);
        }
    }
    // For the window: how far through its sweep the effect is, 0 to 1. It stays put while no sound runs.
    double sweepPosition() const noexcept { return swept.load(std::memory_order_relaxed); }
    dsp::AutoPan::Settings settings() const noexcept {
        return {speed->get(), depth->get(), phase->get(), mix->get(),
                shape->getValue() >= 0.5f ? dsp::AutoPan::Shape::triangle : dsp::AutoPan::Shape::sine};
    }
    double getTailLengthSeconds() const override { return 0; }
private:
    juce::AudioParameterFloat* parameter(const char* id) { return static_cast<juce::AudioParameterFloat*>(parameters.getParameter(id)); }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(autopan::rate, "Rate", {.05f, 10, 1}, 1, plainFormat(" Hz")));
        l.add(floatParameter(autopan::depth, "Depth", {0, 1, 0}, .7f, percentFormat()));
        l.add(floatParameter(autopan::phase, "Phase", {0, 180, 0}, 180, plainFormat(" deg", 0)));
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{autopan::shape, 1}, "Shape", autopan::shapeNames(), 0));
        l.add(floatParameter(autopan::mix, "Mix", {0, 1, 0}, 1, percentFormat()));
        return l;
    }
    juce::AudioParameterFloat *speed{}, *depth{}, *phase{}, *mix{};
    juce::RangedAudioParameter* shape{};
    dsp::AutoPan engine;
    std::atomic<double> swept{0.0};
};

class OverdriveEffect final : public Effect {
public:
    OverdriveEffect() : Effect(catalog[21], layout()) {
        drive = parameter(overdrive::drive); tone = parameter(overdrive::tone); dynamics = parameter(overdrive::dynamics);
        mix = parameter(overdrive::mix); output = parameter(overdrive::output);
    }
    void prepareToPlay(double sampleRate, int) override { rate = sampleRate; engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        sanitise(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples());
        engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), settings());
    }
    dsp::Overdrive::Settings settings() const noexcept {
        return {drive->get(), tone->get(), dynamics->get(), mix->get(), output->get()};
    }
    double getTailLengthSeconds() const override { return 0; }
private:
    juce::AudioParameterFloat* parameter(const char* id) { return static_cast<juce::AudioParameterFloat*>(parameters.getParameter(id)); }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(overdrive::drive, "Drive", {0, 40, 12}, 12, dbFormat()));
        l.add(floatParameter(overdrive::tone, "Tone", {500, 20000, 4000}, 6500,
            Format{[](float v, int) { return v >= 19999.0f ? juce::String("Open") : formatFrequency(v); },
                   [](const juce::String& t) { return t.containsIgnoreCase("open") ? 20000.0f : parseFrequency(t); }}));
        l.add(floatParameter(overdrive::dynamics, "Dynamics", {0, 1, 0}, .35f, percentFormat()));
        l.add(floatParameter(overdrive::mix, "Mix", {0, 1, 0}, 1, percentFormat()));
        l.add(floatParameter(overdrive::output, "Output", {-24, 12, 0}, 0, dbFormat()));
        return l;
    }
    juce::AudioParameterFloat *drive{}, *tone{}, *dynamics{}, *mix{}, *output{};
    dsp::Overdrive engine;
};

// INTEL-01: pitch correction to a key and scale (PitchCorrect.h). Key and scale are numbered choices (C = 0; the
// scales in the Piano Roll's order, chromatic last). It reports the shifter's delay as its latency.
class PitchCorrectEffect final : public Effect {
public:
    static constexpr std::array<const char*, 12> keyNames{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    static constexpr std::array<const char*, 10> scaleNames{"Major", "Natural minor", "Harmonic minor", "Melodic minor", "Dorian",
                                                            "Mixolydian", "Major pentatonic", "Minor pentatonic", "Blues", "Chromatic"};
    PitchCorrectEffect() : Effect(catalog[17], layout()) {
        key = parameter(pitchcorrect::key); scale = parameter(pitchcorrect::scale); speed = parameter(pitchcorrect::speed); mix = parameter(pitchcorrect::mix);
        source = parameter(pitchcorrect::source);
    }
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); setLatencySamples(engine.latencySamples()); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        // Source Project: the project scale (when the project has one) in place of Key and Scale.
        const auto project = source->get() >= 0.5f ? projectScaleClasses.load(std::memory_order_relaxed) : std::uint16_t{0};
        const dsp::PitchCorrector::Settings settings{juce::roundToInt(key->get()), static_cast<ScaleType>(juce::jlimit(0, 9, juce::roundToInt(scale->get()))),
                                                     speed->get(), mix->get(), project};
        engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), settings);
        heardNote.store(static_cast<float>(engine.heardNote()), std::memory_order_relaxed);
        landingNote.store(static_cast<float>(engine.landingNote()), std::memory_order_relaxed);
        heardSound.store(true, std::memory_order_release);
    }
    double getTailLengthSeconds() const override { return dsp::PitchCorrector::windowSeconds; }
    // The note heard and where it lands (MIDI, 0 for none), for the Field Station window. Not fresh: no block since the last call.
    struct Activity { float heard{}, landing{}; bool fresh{}; };
    Activity takeActivity() noexcept {
        const bool fresh = heardSound.exchange(false, std::memory_order_acquire);
        return {heardNote.load(std::memory_order_relaxed), landingNote.load(std::memory_order_relaxed), fresh};
    }
    const dsp::PitchCorrector& corrector() const noexcept { return engine; }
private:
    juce::AudioParameterFloat* parameter(const char* id) { return static_cast<juce::AudioParameterFloat*>(parameters.getParameter(id)); }
    static Format namesFormat(const char* const* names, int count) {
        return {[names, count](float v, int) { return juce::String(names[juce::jlimit(0, count - 1, juce::roundToInt(v))]); },
                [names, count](const juce::String& t) {
                    for (int i = 0; i < count; ++i) if (t.trim().equalsIgnoreCase(names[i])) return static_cast<float>(i);
                    return parseNumber(t);
                }};
    }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(pitchcorrect::key, "Key", {0, 11, 0}, 0, namesFormat(keyNames.data(), 12)));
        l.add(floatParameter(pitchcorrect::scale, "Scale", {0, 9, 0}, 0, namesFormat(scaleNames.data(), 10)));
        l.add(floatParameter(pitchcorrect::speed, "Speed", {0, 200, 40}, 20, millisecondsFormat()));
        l.add(floatParameter(pitchcorrect::mix, "Mix", {0, 1, 0}, 1, percentFormat()));
        l.add(floatParameter(pitchcorrect::source, "Source", {0, 1, 0}, 0, namesFormat(sourceNames.data(), 2)));
        return l;
    }
    static constexpr std::array<const char*, 2> sourceNames{"Key and scale", "Project scale"};
    juce::AudioParameterFloat *key{}, *scale{}, *speed{}, *mix{}, *source{};
    std::atomic<float> heardNote{0.0f}, landingNote{0.0f};
    std::atomic<bool> heardSound{false};
    dsp::PitchCorrector engine;
};

class RingModEffect final : public Effect {
public:
    RingModEffect() : Effect(catalog[22], layout()) {
        frequency = parameter(ringmod::frequency); fine = parameter(ringmod::fine);
        width = parameter(ringmod::width); mix = parameter(ringmod::mix);
    }
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(),
                       {frequency->get(), fine->get(), width->get(), mix->get()});
        const float* left = buffer.getReadPointer(0);
        const int count = buffer.getNumSamples();
        raise(peak, blockPeak(left, buffer.getReadPointer(1), count));
        for (int i = 0; i < count; ++i) {
            if (++skipped < scopeStep) continue;
            skipped = 0;
            scope[static_cast<std::size_t>(written % scopeSamples)].store(left[i], std::memory_order_relaxed);
            written = (written + 1) % scopeSamples;
        }
        next.store(written % scopeSamples, std::memory_order_relaxed);
        heard.store(true, std::memory_order_release);
    }
    double getTailLengthSeconds() const override { return 0; }
    // The carrier now, for the Field Station window.
    double carrierHz() const noexcept { return std::max(0.0f, frequency->get() + fine->get()); }
    // Every fourth of the last samples leaving on the left, oldest first (about 20 ms at 48 kHz), and the highest peak (linear, louder side) since the last
    // call, for the Field Station window. Not fresh: no block has run since then.
    static constexpr int scopeSamples = 256, scopeStep = 4;
    struct Activity { std::array<float, scopeSamples> wave{}; float peak{}; bool fresh{}; };
    Activity takeActivity() noexcept {
        Activity a;
        a.fresh = heard.exchange(false, std::memory_order_acquire);
        a.peak = peak.exchange(0.0f, std::memory_order_relaxed);
        const int from = next.load(std::memory_order_relaxed);
        for (int i = 0; i < scopeSamples; ++i)
            a.wave[static_cast<std::size_t>(i)] = scope[static_cast<std::size_t>((from + i) % scopeSamples)].load(std::memory_order_relaxed);
        return a;
    }
private:
    std::array<std::atomic<float>, scopeSamples> scope{};
    std::atomic<float> peak{0.0f};
    std::atomic<int> next{0};
    std::atomic<bool> heard{false};
    int written{}, skipped{};   // the audio thread's own place in the scope
    juce::AudioParameterFloat* parameter(const char* id) { return static_cast<juce::AudioParameterFloat*>(parameters.getParameter(id)); }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(ringmod::frequency, "Frequency", {.1f, 8000, 200}, 200, frequencyFormat()));
        l.add(floatParameter(ringmod::fine, "Fine", {-100, 100, 0}, 0, plainFormat(" Hz", 1)));
        l.add(floatParameter(ringmod::width, "Width", {0, 1, 0}, 1, percentFormat()));
        l.add(floatParameter(ringmod::mix, "Mix", {0, 1, 0}, 1, percentFormat()));
        return l;
    }
    juce::AudioParameterFloat *frequency{}, *fine{}, *width{}, *mix{};
    dsp::RingModulator engine;
};

class SoftClipEffect final : public Effect {
public:
    SoftClipEffect() : Effect(catalog[23], layout()) {
        drive = parameter(softclip::drive); ceiling = parameter(softclip::ceiling);
        mix = parameter(softclip::mix); output = parameter(softclip::output);
    }
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (prepared && buffer.getNumChannels() >= 2)
            engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(),
                           {drive->get(), ceiling->get(), mix->get(), output->get()});
    }
    double getTailLengthSeconds() const override { return 0; }
private:
    juce::AudioParameterFloat* parameter(const char* id) { return static_cast<juce::AudioParameterFloat*>(parameters.getParameter(id)); }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(softclip::drive, "Drive", {0, 36, 12}, 6, dbFormat()));
        l.add(floatParameter(softclip::ceiling, "Ceiling", {-24, 0, -6}, -.3f, dbFormat()));
        l.add(floatParameter(softclip::mix, "Mix", {0, 1, 0}, 1, percentFormat()));
        l.add(floatParameter(softclip::output, "Output", {-24, 12, 0}, 0, dbFormat()));
        return l;
    }
    juce::AudioParameterFloat *drive{}, *ceiling{}, *mix{}, *output{};
    dsp::SoftClipper engine;
};

class VinylEffect final : public Effect {
public:
    VinylEffect() : Effect(catalog[24], layout()) {
        wow = parameter(vinyl::wow); flutter = parameter(vinyl::flutter);
        noise = parameter(vinyl::noise); mix = parameter(vinyl::mix);
    }
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (prepared && buffer.getNumChannels() >= 2)
            engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(),
                           {wow->get(), flutter->get(), noise->get(), mix->get()});
    }
    double getTailLengthSeconds() const override { return dsp::Vinyl::tailSeconds; }
private:
    juce::AudioParameterFloat* parameter(const char* id) { return static_cast<juce::AudioParameterFloat*>(parameters.getParameter(id)); }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(vinyl::wow, "Wow", {0, 1, 0}, .35f, percentFormat()));
        l.add(floatParameter(vinyl::flutter, "Flutter", {0, 1, 0}, .2f, percentFormat()));
        l.add(floatParameter(vinyl::noise, "Noise", {0, 1, 0}, .15f, percentFormat()));
        l.add(floatParameter(vinyl::mix, "Mix", {0, 1, 0}, .5f, percentFormat()));
        return l;
    }
    juce::AudioParameterFloat *wow{}, *flutter{}, *noise{}, *mix{};
    dsp::Vinyl engine;
};

class AutoFilterEffect final : public Effect {
public:
    AutoFilterEffect() : Effect(catalog[25], layout()) {
        mode = source(autofilter::mode); slope = source(autofilter::slope); shape = source(autofilter::shape);
        cutoff = source(autofilter::cutoff); resonance = source(autofilter::resonance);
        speed = source(autofilter::rate); depth = source(autofilter::depth);
        mix = source(autofilter::mix); output = source(autofilter::output);
    }
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        float* left = buffer.getWritePointer(0);
        float* right = buffer.getWritePointer(1);
        sanitise(left, right, buffer.getNumSamples());
        engine.process(left, right, buffer.getNumSamples(), settings());
    }
    double getTailLengthSeconds() const override {
        const auto s = settings();
        return dsp::filterTailSeconds(s.frequency, s.resonance, s.steep);
    }
    dsp::AutoFilter::Settings settings() const noexcept {
        dsp::AutoFilter::Settings s;
        s.mode = static_cast<dsp::FilterMode>(std::clamp(static_cast<int>(value(mode) + 0.5), 0, 3));
        s.steep = value(slope) > 0.5;
        s.frequency = value(cutoff); s.resonance = value(resonance);
        s.rateHz = value(speed); s.depthOctaves = value(depth);
        s.shape = static_cast<int>(value(shape) + 0.5) == 0 ? dsp::AutoFilter::Shape::sine : dsp::AutoFilter::Shape::triangle;
        s.mix = value(mix); s.outputDb = value(output);
        return s;
    }
private:
    static Layout layout() {
        Layout l;
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{autofilter::mode, 1}, "Mode", filter::modeNames(), 0));
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{autofilter::slope, 1}, "Slope", filter::slopeNames(), 0));
        l.add(floatParameter(autofilter::cutoff, "Cutoff", {20, 20000, 1000}, 1000, frequencyFormat()));
        l.add(floatParameter(autofilter::resonance, "Resonance (Q)", {0.5f, 10, 1.5f}, 0.7071f, plainFormat()));
        l.add(floatParameter(autofilter::rate, "Rate", {.05f, 20, 1}, 1, plainFormat(" Hz")));
        l.add(floatParameter(autofilter::depth, "Depth", {0, 4, 1}, 1, plainFormat(" oct", 1)));
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{autofilter::shape, 1}, "Shape", autofilter::shapeNames(), 0));
        l.add(floatParameter(autofilter::mix, "Mix", {0, 1, 0}, 1, percentFormat()));
        l.add(floatParameter(autofilter::output, "Output", {-12, 12, 0}, 0, dbFormat()));
        return l;
    }
    Source mode, slope, shape, cutoff, resonance, speed, depth, mix, output;
    dsp::AutoFilter engine;
};

class CabinetAmpEffect final : public Effect {
public:
    CabinetAmpEffect() : Effect(catalog[26], layout()) {
        drive = source(cabinet::drive); character = source(cabinet::character); cab = source(cabinet::cab);
        tone = source(cabinet::tone); mix = source(cabinet::mix); output = source(cabinet::output);
    }
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        sanitise(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples());
        engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), settings());
    }
    double getTailLengthSeconds() const override { return 0; }
    dsp::CabinetAmp::Settings settings() const noexcept {
        dsp::CabinetAmp::Settings s;
        s.driveDb = value(drive);
        s.character = static_cast<dsp::CabinetAmp::Character>(std::clamp(static_cast<int>(value(character) + 0.5), 0, 2));
        s.cab = static_cast<dsp::CabinetAmp::Cab>(std::clamp(static_cast<int>(value(cab) + 0.5), 0, 3));
        s.tone = value(tone); s.mix = value(mix); s.outputDb = value(output);
        return s;
    }
private:
    static Layout layout() {
        Layout l;
        l.add(floatParameter(cabinet::drive, "Drive", {0, 40, 12}, 18, dbFormat()));
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{cabinet::character, 1}, "Character",
                                                           cabinet::characterNames(), 1));
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{cabinet::cab, 1}, "Cabinet",
                                                           cabinet::cabNames(), 1));
        l.add(floatParameter(cabinet::tone, "Tone", {0, 1, 0}, .55f, percentFormat()));
        l.add(floatParameter(cabinet::mix, "Mix", {0, 1, 0}, 1, percentFormat()));
        l.add(floatParameter(cabinet::output, "Output", {-24, 12, 0}, 0, dbFormat()));
        return l;
    }
    Source drive, character, cab, tone, mix, output;
    dsp::CabinetAmp engine;
};

class BeatRepeatEffect final : public Effect {
public:
    BeatRepeatEffect() : Effect(catalog[27], layout()) {
        interval = source(beatrepeat::interval); gate = source(beatrepeat::gate);
        variation = source(beatrepeat::variation); mix = source(beatrepeat::mix);
    }
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        sanitise(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples());
        engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), settings(hostTempo()));
        progress.store(static_cast<float>(engine.intervalProgress()), std::memory_order_relaxed);
        heard.store(true, std::memory_order_release);
    }
    double getTailLengthSeconds() const override { return 0; }
    // How far through the interval the sound has got (0..1), for the Field Station window.
    // Not fresh: no block has run since the last call.
    struct Activity { float progress{}; bool fresh{}; };
    Activity takeActivity() noexcept {
        const bool fresh = heard.exchange(false, std::memory_order_acquire);
        return {progress.load(std::memory_order_relaxed), fresh};
    }
    dsp::BeatRepeat::Settings settings(double bpm) const noexcept {
        dsp::BeatRepeat::Settings s;
        s.interval = std::clamp(static_cast<int>(value(interval) + 0.5), 0, static_cast<int>(dsp::beatRepeatBeats.size()) - 1);
        s.gate = value(gate); s.variation = value(variation); s.mix = value(mix); s.bpm = bpm;
        return s;
    }
private:
    double hostTempo() const noexcept {
        if (auto* head = getPlayHead())
            if (auto position = head->getPosition())
                if (auto bpm = position->getBpm()) return *bpm;
        return 120.0;
    }
    static Layout layout() {
        Layout l;
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{beatrepeat::interval, 1}, "Interval",
                                                           beatrepeat::intervalNames(), 1));
        l.add(floatParameter(beatrepeat::gate, "Gate", {0, 1, 0}, .5f, percentFormat()));
        l.add(floatParameter(beatrepeat::variation, "Variation", {0, 1, 0}, 0, percentFormat()));
        l.add(floatParameter(beatrepeat::mix, "Mix", {0, 1, 0}, .5f, percentFormat()));
        return l;
    }
    Source interval, gate, variation, mix;
    std::atomic<float> progress{0.0f};
    std::atomic<bool> heard{false};
    dsp::BeatRepeat engine;
};

class GrainDelayEffect final : public Effect {
public:
    GrainDelayEffect() : Effect(catalog[28], layout()) {
        size = source(graindelay::size); pitch = source(graindelay::pitch);
        density = source(graindelay::density); mix = source(graindelay::mix);
    }
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        sanitise(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples());
        engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), settings());
    }
    double getTailLengthSeconds() const override { return dsp::GrainDelay::maxGrainMs * 0.001 + 0.05; }
    dsp::GrainDelay::Settings settings() const noexcept {
        dsp::GrainDelay::Settings s;
        s.sizeMs = value(size); s.pitch = value(pitch); s.density = value(density); s.mix = value(mix);
        return s;
    }
private:
    static Layout layout() {
        Layout l;
        l.add(floatParameter(graindelay::size, "Size", {1, 150, 40}, 40, millisecondsFormat()));
        l.add(floatParameter(graindelay::pitch, "Pitch", {-12, 12, 0}, 0, plainFormat(" st", 1)));
        l.add(floatParameter(graindelay::density, "Density", {0, 1, 0}, .5f, percentFormat()));
        l.add(floatParameter(graindelay::mix, "Mix", {0, 1, 0}, .5f, percentFormat()));
        return l;
    }
    Source size, pitch, density, mix;
    dsp::GrainDelay engine;
};

// ---- Drum Bus --------------------------------------------------------
class DrumBusEffect final : public Effect {
public:
    DrumBusEffect() : Effect(catalog[29], layout()) {
        drive = parameter(drumbus::drive); crunch = parameter(drumbus::crunch);
        threshold = parameter(drumbus::threshold); ratio = parameter(drumbus::ratio);
        attack = parameter(drumbus::attack); release = parameter(drumbus::release);
        transients = parameter(drumbus::transients); boomHz = parameter(drumbus::boomHz);
        boomDb = parameter(drumbus::boomDb); mix = parameter(drumbus::mix); output = parameter(drumbus::output);
    }
    void prepareToPlay(double sampleRate, int) override { rate = sampleRate; engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        sanitise(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples());
        engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), settings());
        heldBack.store(static_cast<float>(engine.heldBackDb()), std::memory_order_relaxed);
        heard.store(true, std::memory_order_release);
    }
    // The gain held back after the last block, for the Field Station window. Not fresh: no block since the last call.
    struct Activity { float heldDb{}; bool fresh{}; };
    Activity takeActivity() noexcept {
        const bool fresh = heard.exchange(false, std::memory_order_acquire);
        return {heldBack.load(std::memory_order_relaxed), fresh};
    }
    dsp::DrumBus::Settings settings() const noexcept {
        return {drive->get(), crunch->get(), threshold->get(), ratio->get(),
                attack->get(), release->get(), transients->get(),
                boomHz->get(), boomDb->get(), mix->get(), output->get()};
    }
    double getTailLengthSeconds() const override { return 0; }
private:
    juce::AudioParameterFloat* parameter(const char* id) { return static_cast<juce::AudioParameterFloat*>(parameters.getParameter(id)); }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(drumbus::drive, "Drive", {0, 24, 6}, 6, dbFormat()));
        l.add(floatParameter(drumbus::crunch, "Crunch", {0, 1, 0}, .5f, percentFormat()));
        l.add(floatParameter(drumbus::threshold, "Threshold", {-40, 0, -18}, -12, dbFormat()));
        l.add(floatParameter(drumbus::ratio, "Ratio", {1, 20, 4}, 3,
            Format{[](float v, int) { return juce::String(v, 1) + ":1"; },
                   [](const juce::String& t) { return parseNumber(t); }}));
        l.add(floatParameter(drumbus::attack, "Attack", {0.1f, 100, 10}, 10, millisecondsFormat()));
        l.add(floatParameter(drumbus::release, "Release", {10, 500, 80}, 80, millisecondsFormat()));
        l.add(floatParameter(drumbus::transients, "Transients", {-1, 1, 0}, 0, percentFormat()));
        l.add(floatParameter(drumbus::boomHz, "Boom Freq", {30, 200, 80}, 80, frequencyFormat()));
        l.add(floatParameter(drumbus::boomDb, "Boom", {-12, 12, 0}, 0, dbFormat()));
        l.add(floatParameter(drumbus::mix, "Mix", {0, 1, 0}, 1, percentFormat()));
        l.add(floatParameter(drumbus::output, "Output", {-24, 12, 0}, 0, dbFormat()));
        return l;
    }
    juce::AudioParameterFloat *drive{}, *crunch{}, *threshold{}, *ratio{}, *attack{}, *release{},
        *transients{}, *boomHz{}, *boomDb{}, *mix{}, *output{};
    std::atomic<float> heldBack{0.0f};
    std::atomic<bool> heard{false};
    dsp::DrumBus engine;
};

// ---- Echo --------------------------------------------------------
class EchoEffect final : public Effect {
public:
    EchoEffect() : Effect(catalog[30], layout()) {
        time = source(echo::time); feedback = source(echo::feedback);
        hp = source(echo::hpHz); lp = source(echo::lpHz);
        modR = source(echo::modRate); modD = source(echo::modDepth);
        spread = source(echo::spread); mix = source(echo::mix);
    }
    void prepareToPlay(double sampleRate, int) override { rate = sampleRate; engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        sanitise(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples());
        const auto s = settings();
        lastTimeMs.store(s.timeMs, std::memory_order_relaxed);
        raise(inputPeak, blockPeak(buffer.getReadPointer(0), buffer.getReadPointer(1), buffer.getNumSamples()));
        heardSamples.fetch_add(buffer.getNumSamples(), std::memory_order_relaxed);
        engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), s);
    }
    double getTailLengthSeconds() const override {
        return dsp::delayTailSeconds(lastTimeMs.load(std::memory_order_relaxed), value(feedback));
    }
    // What went in since the last call, for the editor: its highest peak (linear, louder side) and how much time it took.
    struct Heard { float peak{}; double seconds{}; };
    Heard takeHeard() noexcept {
        return {inputPeak.exchange(0.0f, std::memory_order_relaxed), static_cast<double>(heardSamples.exchange(0, std::memory_order_relaxed)) / rate.load()};
    }
    dsp::Echo::Settings settings() const noexcept {
        return {value(time), value(feedback), value(hp), value(lp),
                value(modR), value(modD), value(spread), value(mix)};
    }
private:
    static Layout layout() {
        Layout l;
        l.add(floatParameter(echo::time, "Time", {1, 2000, 300}, 350, millisecondsFormat()));
        l.add(floatParameter(echo::feedback, "Feedback", {0, 0.95f, 0}, 0.4f, percentFormat()));
        l.add(floatParameter(echo::hpHz, "HP", {20, 2000, 200}, 80, frequencyFormat()));
        l.add(floatParameter(echo::lpHz, "LP", {200, 20000, 4000}, 12000,
            Format{[](float v, int) { return v >= 19999.0f ? juce::String("Open") : formatFrequency(v); },
                   [](const juce::String& t) { return t.containsIgnoreCase("open") ? 20000.0f : parseFrequency(t); }}));
        l.add(floatParameter(echo::modRate, "Mod Rate", {0.01f, 20, 1}, 0.5f,
            Format{[](float v, int) { return juce::String(v, 2) + " Hz"; }, [](const juce::String& t) { return parseNumber(t); }}));
        l.add(floatParameter(echo::modDepth, "Mod Depth", {0, 1, 0}, 0.3f, percentFormat()));
        l.add(floatParameter(echo::spread, "Spread", {0, 1, 0}, 0.5f, percentFormat()));
        l.add(floatParameter(echo::mix, "Mix", {0, 1, 0}, 0.3f, percentFormat()));
        return l;
    }
    Source time, feedback, hp, lp, modR, modD, spread, mix;
    std::atomic<double> lastTimeMs{350.0};
    std::atomic<float> inputPeak{0.0f};
    std::atomic<std::int64_t> heardSamples{0};
    dsp::Echo engine;
};

// ---- Frequency Shifter -------------------------------------------------------
class FrequencyShifterEffect final : public Effect {
public:
    FrequencyShifterEffect() : Effect(catalog[31], layout()) {
        shiftSrc = source(freqshift::shift); fineSrc = source(freqshift::fine);
        spreadSrc = source(freqshift::spread); mixSrc = source(freqshift::mix);
    }
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        sanitise(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples());
        engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), settings());
    }
    double getTailLengthSeconds() const override { return 0.01; }
    dsp::FrequencyShifter::Settings settings() const noexcept {
        dsp::FrequencyShifter::Settings s;
        s.shiftHz = value(shiftSrc); s.fineHz = value(fineSrc);
        s.spread = value(spreadSrc); s.mix = value(mixSrc);
        return s;
    }
private:
    static Layout layout() {
        Layout l;
        l.add(floatParameter(freqshift::shift, "Shift", {-5000, 5000, 0}, 0, plainFormat(" Hz", 1)));
        l.add(floatParameter(freqshift::fine, "Fine", {-10, 10, 0}, 0, plainFormat(" Hz", 2)));
        l.add(floatParameter(freqshift::spread, "Spread", {0, 1, 0}, 0, percentFormat()));
        l.add(floatParameter(freqshift::mix, "Mix", {0, 1, 0}, .5f, percentFormat()));
        return l;
    }
    Source shiftSrc, fineSrc, spreadSrc, mixSrc;
    dsp::FrequencyShifter engine;
};

// ---- Looper ---------------------------------------------------------------------

// A footswitch can tap a button and let go before the audio thread runs, so each press is counted.
class LooperButton final : public juce::AudioParameterBool {
public:
    using juce::AudioParameterBool::AudioParameterBool;
    std::uint32_t presses() const noexcept { return count.load(); }
private:
    void valueChanged(bool on) override {
        if (on) { if (!down.exchange(true)) ++count; }
        else down = false;
    }
    std::atomic<std::uint32_t> count{0};
    std::atomic<bool> down{false};
};

class LooperEffect final : public Effect {
public:
    LooperEffect() : Effect(catalog[32], layout()) {
        for (std::size_t l = 0; l < lanes.size(); ++l)
            lanes[l] = {trigger(looper::record[l]), trigger(looper::mute[l]), trigger(looper::undo[l]), trigger(looper::clear[l]), source(looper::level[l])};
        stop = trigger(looper::stop); snap = source(looper::snap); feedback = source(looper::feedback); dry = source(looper::dry);
    }
    // Keeps the loops when the rate is unchanged, and carries them across a rate change.
    void prepareToPlay(double sampleRate, int) override {
        const juce::ScopedLock guard(stateLock);
        rate = sampleRate;
        if (prepared && engine_.sampleRate() == sampleRate) return;
        if (prepared) refreshSaved();
        apply(sampleRate);
        prepared = true;
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        sanitise(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples());
        const juce::SpinLock::ScopedTryLockType lock(engineLock);
        if (!lock.isLocked()) return;   // a state is being loaded: the input passes
        engine_.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples(), settings());
        // Recording and overdubbing change what the project should save, though no parameter may have.
        if (const auto edits = engine_.edits(); edits != reported) {
            reported = edits;
            updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
        }
    }
    double getTailLengthSeconds() const override { return 0; }
    void getStateInformation(juce::MemoryBlock& destination) override {
        const juce::ScopedLock guard(stateLock);
        if (prepared) refreshSaved();
        Effect::getStateInformation(destination);
        std::array<bool, dsp::Looper::lanes> leftOut{};
        const auto used = destination.getSize();
        looperstate::append(saved, destination, saveBudget > used ? saveBudget - used : 0, leftOut);
        for (std::size_t l = 0; l < leftOut.size(); ++l) tooBig[l] = leftOut[l];
    }
    void setStateInformation(const void* data, int size) override {
        const auto xml = getXmlFromBinary(data, size);
        if (!xml || !xml->hasTagName(parameters.state.getType())) return;
        const juce::ScopedLock guard(stateLock);
        Effect::setStateInformation(data, size);
        // Buttons act on a press, so a state saved while one was down must not press it again.
        for (const auto* ids : {&looper::record, &looper::mute, &looper::undo, &looper::clear})
            for (const char* id : *ids) release(id);
        release(looper::stop);
        // The audio block follows the XML block: its magic, its length, the text and a terminator.
        const auto bytes = static_cast<const std::uint8_t*>(data);
        const auto offset = static_cast<std::int64_t>(juce::ByteOrder::littleEndianInt(bytes + 4)) + 9;
        saved = {};
        if (offset < size)
            if (auto loaded = looperstate::read(bytes + offset, static_cast<std::size_t>(size - offset))) saved = std::move(*loaded);
        for (auto& flag : tooBig) flag = false;
        if (prepared) apply(engine_.sampleRate());
    }
    const dsp::Looper& engine() const noexcept { return engine_; }
    // The last save left this lane out because it did not fit.
    bool notSaved(int lane) const noexcept { return tooBig[static_cast<std::size_t>(lane)]; }
    // Bytes the saved state may take, so it stays inside the host's cap for this effect.
    std::size_t saveBudget{48u * 1024 * 1024 - 64 * 1024};
private:
    static constexpr std::uint32_t stale = 0xffffffffu;
    // Each press is handed to the engine as one block down, with a block up before the next.
    struct Trigger {
        const LooperButton* button{};
        std::uint32_t seen{};
        bool down{};
        bool pulse() noexcept {
            const auto pressed = button->presses();
            if (pressed - seen > 2) seen = pressed - 2;   // presses made while nothing was processing are not replayed
            down = !down && pressed != seen;
            if (down) ++seen;
            return down;
        }
        void forget() noexcept { seen = button->presses(); down = false; }
    };
    struct LaneSources { Trigger record, mute, undo, clear; Source level; };
    Trigger trigger(const char* id) { return {static_cast<const LooperButton*>(parameters.getParameter(id))}; }
    dsp::Looper::Settings settings() noexcept {
        dsp::Looper::Settings s;
        for (std::size_t l = 0; l < lanes.size(); ++l) {
            auto& from = lanes[l];
            s.lane[l] = {from.record.pulse(), from.mute.pulse(), from.undo.pulse(), from.clear.pulse(),
                         static_cast<float>(value(from.level))};
        }
        s.stop = stop.pulse(); s.snapToBar = value(snap) > 0.5;
        s.feedback = static_cast<float>(value(feedback)); s.dry = static_cast<float>(value(dry));
        if (auto* head = getPlayHead())
            if (const auto position = head->getPosition()) {
                if (const auto bpm = position->getBpm()) s.bpm = *bpm;
                if (const auto signature = position->getTimeSignature(); signature && signature->denominator > 0)
                    s.beatsPerBar = signature->numerator * 4.0 / signature->denominator;
            }
        return s;
    }
    void release(const char* id) {
        if (auto* p = parameters.getParameter(id); p->getValue() != 0.0f) p->setValueNotifyingHost(0.0f);
    }
    // Brings `saved` up to date, encoding only the lanes that changed. A lane being overdubbed is saved as it
    // was before that overdub.
    void refreshSaved() {
        for (int l = 0; l < dsp::Looper::lanes; ++l) {
            const auto i = static_cast<std::size_t>(l);
            const auto state = engine_.state(l);
            if (state == dsp::Looper::State::empty || state == dsp::Looper::State::recording) {
                saved.lanes[i] = {};
                revisions[i] = stale;
            } else {
                if (const auto revision = engine_.revision(l); revision != revisions[i]) {
                    dsp::Looper::Loop loop;
                    if (engine_.read(l, loop)) { saved.lanes[i] = looperstate::encode(loop); revisions[i] = revision; }
                }
            }
            saved.lanes[i].muted = engine_.muted(l);
            saved.lanes[i].offset = engine_.offset(l);
        }
        saved.base = engine_.base();
        saved.rate = engine_.sampleRate();
        saved.stopped = engine_.stopped();
    }
    // Replaces the engine's loops with `saved`, at `sampleRate`. Decoding happens before the audio thread is held off.
    void apply(double sampleRate) {
        std::array<std::optional<dsp::Looper::Loop>, dsp::Looper::lanes> loops;
        for (std::size_t l = 0; l < loops.size(); ++l) loops[l] = looperstate::decode(saved.lanes[l]);
        const juce::SpinLock::ScopedLockType lock(engineLock);
        engine_.prepare(sampleRate);
        for (int l = 0; l < dsp::Looper::lanes; ++l) {
            const auto i = static_cast<std::size_t>(l);
            if (loops[i]) engine_.load(l, *loops[i], saved.base, saved.rate);
            else saved.lanes[i] = {};
            // The encoded audio is reused as it is only when nothing was resampled.
            revisions[i] = loops[i] && saved.rate == engine_.sampleRate() ? engine_.revision(l) : stale;
        }
        engine_.setStopped(saved.stopped);
        for (auto& lane : lanes) for (auto* t : {&lane.record, &lane.mute, &lane.undo, &lane.clear}) t->forget();
        stop.forget();
        reported = engine_.edits();
    }
    static Layout layout() {
        Layout l;
        for (int i = 0; i < 4; ++i) {
            const auto n = juce::String(i + 1);
            const auto button = [&l, &n](const char* id, const char* name) {
                l.add(std::make_unique<LooperButton>(juce::ParameterID{id, 1}, juce::String(name) + " " + n, false));
            };
            const auto lane = static_cast<std::size_t>(i);
            button(looper::record[lane], "Record"); button(looper::mute[lane], "Mute");
            button(looper::undo[lane], "Undo"); button(looper::clear[lane], "Clear");
            l.add(floatParameter(looper::level[lane], (juce::String("Level ") + n).toRawUTF8(), {0, 2, 0}, 1, percentFormat()));
        }
        l.add(std::make_unique<LooperButton>(juce::ParameterID{looper::stop, 1}, "Stop all", false));
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{looper::snap, 1}, "Snap", looper::snapNames(), 1));
        l.add(floatParameter(looper::feedback, "Feedback", {0, 1, 0}, 1, percentFormat()));
        l.add(floatParameter(looper::dry, "Dry", {0, 1, 0}, 1, percentFormat()));
        return l;
    }
    std::array<LaneSources, dsp::Looper::lanes> lanes;
    Trigger stop;
    Source snap, feedback, dry;
    dsp::Looper engine_;
    juce::SpinLock engineLock;          // process() only tries it
    juce::CriticalSection stateLock;    // state calls and prepare
    looperstate::Saved saved;
    std::array<std::uint32_t, dsp::Looper::lanes> revisions{stale, stale, stale, stale};
    std::array<std::atomic<bool>, dsp::Looper::lanes> tooBig{};
    std::uint32_t reported{};
};

class VocoderEffect final : public Effect {
public:
    VocoderEffect() : Effect(catalog[33], layout(), true) {
        bands = source(vocoder::bands); depth = source(vocoder::depth);
        formant = source(vocoder::formant); attack = source(vocoder::attack);
        release = source(vocoder::release); rangeLo = source(vocoder::rangeLo);
        rangeHi = source(vocoder::rangeHi); mix = source(vocoder::mix);
        output = source(vocoder::output);
    }
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); prepared = true; }
    void reset() override { engine.reset(); }
    double getTailLengthSeconds() const override { return 0; }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        auto* left = buffer.getWritePointer(0);
        auto* right = buffer.getWritePointer(1);
        sanitise(left, right, buffer.getNumSamples());
        const auto key = sidechainKey(buffer);
        const float* modL = key.first; const float* modR = key.second;
        engine.process(left, right, buffer.getNumSamples(),
            {static_cast<int>(value(bands)), value(depth), value(formant),
             value(attack), value(release), value(rangeLo), value(rangeHi),
             value(mix), value(output)}, modL, modR);
    }
private:
    static Layout layout() {
        Layout l;
        l.add(floatParameter(vocoder::bands, "Bands", {4, 32, 16}, 16,
            Format{[](float v, int) { return juce::String(static_cast<int>(v)) + " bands"; }, [](const juce::String& t) { return parseNumber(t); }}));
        l.add(floatParameter(vocoder::depth, "Depth", {0, 1, 0}, 1, percentFormat()));
        l.add(floatParameter(vocoder::formant, "Formant", {-24, 24, 0}, 0,
            Format{[](float v, int) { return juce::String(v, 1) + " st"; }, [](const juce::String& t) { return parseNumber(t); }}));
        l.add(floatParameter(vocoder::attack, "Attack", {0.1f, 50, 5}, 5, millisecondsFormat()));
        l.add(floatParameter(vocoder::release, "Release", {1, 200, 30}, 30, millisecondsFormat()));
        l.add(floatParameter(vocoder::rangeLo, "Range Lo", {20, 2000, 80}, 80, frequencyFormat()));
        l.add(floatParameter(vocoder::rangeHi, "Range Hi", {500, 20000, 12000}, 12000, frequencyFormat()));
        l.add(floatParameter(vocoder::mix, "Mix", {0, 1, 0}, 1, percentFormat()));
        l.add(floatParameter(vocoder::output, "Output", {-24, 12, 0}, 0, dbFormat()));
        return l;
    }
    Source bands, depth, formant, attack, release, rangeLo, rangeHi, mix, output;
    dsp::Vocoder engine;
};

// ---- Denoise ---------------------------------------------------------------------

// The learned noise is part of the state, beside the parameters. Learn is a switch the user holds the noise up to: it is
// not automated, and a state saved while it was on opens with it off.
class DenoiseEffect final : public Effect {
public:
    DenoiseEffect() : Effect(catalog[34], layout()) {
        amount = source(denoise::amount); reduction = source(denoise::reduction); mix = source(denoise::mix);
        noiseOnly = source(denoise::noiseOnly); learn = source(denoise::learn);
        setLatencySamples(dsp::LiveDenoiser::latency);
    }
    void prepareToPlay(double sampleRate, int) override {
        rate = sampleRate;
        engine.prepare(sampleRate);
        setLatencySamples(dsp::LiveDenoiser::latency); // the host delays every other track to match
        prepared = true;
    }
    void reset() override { engine.reset(); }
    double getTailLengthSeconds() const override { return 0; }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        auto* left = buffer.getWritePointer(0);
        auto* right = buffer.getWritePointer(1);
        sanitise(left, right, buffer.getNumSamples());
        const auto before = engine.profileVersion();
        engine.process(left, right, buffer.getNumSamples(),
                       {value(learn) >= 0.5, value(noiseOnly) >= 0.5, value(amount), value(reduction), value(mix)});
        // A new profile changes what the project should save, though no parameter need have moved.
        if (engine.profileVersion() != before) updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
    }
    void getStateInformation(juce::MemoryBlock& destination) override {
        juce::MemoryBlock plain;
        Effect::getStateInformation(plain);
        auto xml = getXmlFromBinary(plain.getData(), static_cast<int>(plain.getSize()));
        if (!xml) return;
        xml->removeAttribute("noiseRate");
        xml->removeAttribute("noiseProfile");
        if (engine.hasProfile()) {
            const auto profile = engine.profile();
            juce::MemoryOutputStream bytes;
            for (const auto& side : profile.magnitudes) for (const float v : side) bytes.writeFloat(v);
            xml->setAttribute("noiseRate", profile.sampleRate);
            xml->setAttribute("noiseProfile", bytes.getMemoryBlock().toBase64Encoding());
        }
        copyXmlToBinary(*xml, destination);
    }
    void setStateInformation(const void* data, int size) override {
        const auto xml = getXmlFromBinary(data, size);
        if (!xml || !xml->hasTagName(parameters.state.getType())) return;
        Effect::setStateInformation(data, size);
        if (auto* p = parameters.getParameter(denoise::learn)) p->setValueNotifyingHost(0.0f);
        if (!loadProfile(*xml)) engine.clearProfile();
    }
    const dsp::LiveDenoiser& denoiser() const noexcept { return engine; }
    void forgetNoise() { engine.clearProfile(); updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true)); }

private:
    bool loadProfile(const juce::XmlElement& xml) {
        juce::MemoryBlock bytes;
        dsp::LiveDenoiser::Profile profile;
        if (!bytes.fromBase64Encoding(xml.getStringAttribute("noiseProfile"))
            || bytes.getSize() != 2 * dsp::LiveDenoiser::bins * sizeof(float)) return false;
        juce::MemoryInputStream in(bytes, false);
        for (auto& side : profile.magnitudes) for (float& v : side) v = in.readFloat();
        profile.sampleRate = xml.getDoubleAttribute("noiseRate");
        return engine.setProfile(profile);
    }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(denoise::amount, "Amount", {0, 1, 0}, .5f, percentFormat()));
        l.add(floatParameter(denoise::reduction, "Reduction", {0, 40, 0}, 20, dbFormat()));
        l.add(floatParameter(denoise::mix, "Mix", {0, 1, 0}, 1, percentFormat()));
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{denoise::noiseOnly, 1}, "Noise only", false));
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{denoise::learn, 1}, "Learn noise", false,
                                                         juce::AudioParameterBoolAttributes().withAutomatable(false)));
        return l;
    }
    Source amount, reduction, mix, noiseOnly, learn;
    dsp::LiveDenoiser engine;
};

}  // namespace alien::stock

#include "ExternalEffect.h"
#include "ExternalInstrument.h"

#include "devices/Devices.h"

namespace alien::stock {
inline std::unique_ptr<Effect> create(const juce::String& id);
}
#include "UserDeviceEffect.h"

namespace alien::stock {

// ---- Catalogue and project-file identity -----------------------------------------

inline std::unique_ptr<Effect> create(const juce::String& id) {
    if (id == catalog[0].id) return std::make_unique<EqEffect>();
    if (id == catalog[18].id) return std::make_unique<ExternalEffect>();
    if (id == catalog[1].id) return std::make_unique<CompressorEffect>();
    if (id == catalog[2].id) return std::make_unique<ReverbEffect>();
    if (id == catalog[3].id) return std::make_unique<DelayEffect>();
    if (id == catalog[4].id) return std::make_unique<LimiterEffect>();
    if (id == catalog[5].id) return std::make_unique<FilterEffect>();
    if (id == catalog[6].id) return std::make_unique<SaturatorEffect>();
    if (id == catalog[7].id) return std::make_unique<GateEffect>();
    if (id == catalog[8].id) return std::make_unique<ChorusEffect>();
    if (id == catalog[9].id) return std::make_unique<PhaserEffect>();
    if (id == catalog[10].id) return std::make_unique<TransientEffect>();
    if (id == catalog[11].id) return std::make_unique<BitCrusherEffect>();
    if (id == catalog[12].id) return std::make_unique<StereoImagerEffect>();
    if (id == catalog[13].id) return std::make_unique<FlangerEffect>();
    if (id == catalog[14].id) return std::make_unique<DeEsserEffect>();
    if (id == catalog[15].id) return std::make_unique<MultibandEffect>();
    if (id == catalog[16].id) return std::make_unique<ConvolutionEffect>();
    if (id == catalog[17].id) return std::make_unique<PitchCorrectEffect>();
    if (id == catalog[19].id) return std::make_unique<UtilityEffect>();
    if (id == catalog[20].id) return std::make_unique<AutoPanEffect>();
    if (id == catalog[21].id) return std::make_unique<OverdriveEffect>();
    if (id == catalog[22].id) return std::make_unique<RingModEffect>();
    if (id == catalog[23].id) return std::make_unique<SoftClipEffect>();
    if (id == catalog[24].id) return std::make_unique<VinylEffect>();
    if (id == catalog[25].id) return std::make_unique<AutoFilterEffect>();
    if (id == catalog[26].id) return std::make_unique<CabinetAmpEffect>();
    if (id == catalog[27].id) return std::make_unique<BeatRepeatEffect>();
    if (id == catalog[28].id) return std::make_unique<GrainDelayEffect>();
    if (id == catalog[29].id) return std::make_unique<DrumBusEffect>();
    if (id == catalog[30].id) return std::make_unique<EchoEffect>();
    if (id == catalog[31].id) return std::make_unique<FrequencyShifterEffect>();
    if (id == catalog[32].id) return std::make_unique<LooperEffect>();
    if (id == catalog[33].id) return std::make_unique<VocoderEffect>();
    if (id == catalog[34].id) return std::make_unique<DenoiseEffect>();
    if (id == userdevice::info.id) return std::make_unique<UserDeviceEffect>();   // REQ-21: not a catalog tool
    return createDevice(id);
}

// How a stock effect is recorded in a project's rack, in the same shape as a hosted plugin.
inline juce::PluginDescription describe(const Info& info) {
    juce::PluginDescription d;
    d.name = info.name; d.descriptiveName = info.summary; d.pluginFormatName = formatName; d.category = "Stock FX";
    d.manufacturerName = "Alien Studio"; d.version = "1.0"; d.fileOrIdentifier = info.id; d.isInstrument = false;
    d.numInputChannels = 2; d.numOutputChannels = 2; d.uniqueId = d.deprecatedUid = juce::String(info.id).hashCode();
    return d;
}
inline bool isStock(const juce::PluginDescription& d) { return d.pluginFormatName == formatName; }
inline juce::PluginDescription describeInstrument(const Info& info) {
    auto d = describe(info); d.category = "Stock instrument"; d.isInstrument = true; return d;
}
inline bool isStockInstrument(const juce::PluginDescription& d) { return isStock(d) && d.isInstrument; }
inline std::unique_ptr<Effect> createInstrument(const juce::String& id) {
    if (id == instrumentCatalog[0].id) return std::make_unique<ExternalInstrument>();
    return createDeviceInstrument(id);
}

} // namespace alien::stock

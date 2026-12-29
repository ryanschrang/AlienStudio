#pragma once
// Alien Ley Lines (docs/NEW_DEVICES_PLAN.md, E1): up to 24 damped strings tuned to the project scale, rung by whatever
// comes in. Devices.h includes this; include StockEffects.h, not this file.
#include "DeviceSupport.h"

namespace alien::stock {
namespace leylines {
inline constexpr const char *ring = "ring", *brightness = "brightness", *lowNote = "lowNote", *span = "span",
    *tuning = "tuning", *drift = "drift", *width = "width", *mix = "mix";
inline constexpr std::array<locale::Id, 3> tunings{locale::Id::leyTuningScale, locale::Id::leyTuningOctaves,
                                                   locale::Id::leyTuningFifths};
inline constexpr Control controls[] = {
    {ring, locale::Id::leyRing},       {brightness, locale::Id::leyBrightness}, {lowNote, locale::Id::leyLowNote},
    {span, locale::Id::leySpan},       {tuning, locale::Id::leyTuning, tunings}, {drift, locale::Id::leyDrift},
    {width, locale::Id::leyWidth},     {mix, locale::Id::leyMix},
};
inline constexpr DeviceText text{locale::Id::leyTip, controls};
} // namespace leylines

class LeyLinesEffect final : public Effect {
public:
    static constexpr int stringCount = 24;

    LeyLinesEffect() : Effect(catalog[35], layout()) {
        ring = source(leylines::ring); brightness = source(leylines::brightness); lowNote = source(leylines::lowNote);
        span = source(leylines::span); tuning = source(leylines::tuning); drift = source(leylines::drift);
        width = source(leylines::width); mix = source(leylines::mix);
    }
    const DeviceText* deviceText() const noexcept override { return &leylines::text; }
    // A dark tone lets a string's loop gain be raised, which can at most double its ring at the bottom.
    double getTailLengthSeconds() const override { return std::min(30.0, 2.0 * value(ring) + 1.0); }

    void prepareToPlay(double sampleRate, int) override {
        rate = sampleRate;
        lines.assign(static_cast<std::size_t>(2 * stringCount * length), 0.0f);
        clock.prepare(sampleRate);
        widthGlide.prepare(sampleRate, 0.02);
        mixGlide.prepare(sampleRate, 0.02);
        widthGlide.snap(static_cast<float>(value(width)));
        mixGlide.snap(static_cast<float>(value(mix)));
        fadeStep = static_cast<float>(1.0 / (fadeSeconds * sampleRate));
        highPass = static_cast<float>(1.0 - std::exp(-2.0 * juce::MathConstants<double>::pi * 100.0 / sampleRate));
        reset();
    }
    void reset() override {
        std::fill(lines.begin(), lines.end(), 0.0f);
        for (auto& bank : banks) bank = {};
        clock.reset();
        active = -1;
        fade = 1.0f;
        position = 0;
        rumble = 0.0f;
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        const int count = buffer.getNumSamples();
        auto* left = buffer.getWritePointer(0);
        auto* right = buffer.getWritePointer(1);
        sanitise(left, right, count);
        if (count == 0 || lines.empty()) return;
        const auto now = clock.advance(getPlayHead(), count);
        const double seconds = now.ppq * 60.0 / now.bpm, sampleRate = currentSampleRate();
        retune();
        widthGlide.aim(static_cast<float>(value(width)));
        mixGlide.aim(static_cast<float>(value(mix)));
        for (int start = 0; start < count; start += chunk) {
            const int end = std::min(count, start + chunk);
            const bool fading = fade < 1.0f;
            const double at = seconds + start / sampleRate;
            update(active, at);
            if (fading) update(1 - active, at);
            for (int i = start; i < end; ++i) {
                const float input = 0.5f * (left[i] + right[i]);
                rumble += highPass * (input - rumble);
                const float excite = input - rumble, spread = widthGlide.next(), wet = mixGlide.next();
                float wetLeft = 0.0f, wetRight = 0.0f;
                play(active, excite, spread, fading ? fade : 1.0f, wetLeft, wetRight);
                if (fading) {   // the old tuning rings out its last moment, no longer fed
                    play(1 - active, 0.0f, spread, 1.0f - fade, wetLeft, wetRight);
                    fade = std::min(1.0f, fade + fadeStep);
                }
                position = (position + 1) & mask;
                left[i] += wet * (1.5f * limit(wetLeft / 1.5f) - left[i]);
                right[i] += wet * (1.5f * limit(wetRight / 1.5f) - right[i]);
            }
        }
    }

private:
    static constexpr int length = 4096, mask = length - 1, chunk = 32, highestNote = 108;
    static constexpr double fadeSeconds = 0.15;

    struct String {
        double frequency{}, driftRate{}, driftPhase{};
        float a{}, b{}, c{}, d{};     // the four taps of the fractional delay
        float damping{}, gain{}, feed{}, held{};
        int whole{2};
    };
    struct Bank {
        std::array<String, stringCount> strings;
        int count{};
        std::uint32_t key{};
    };

    // Linear below 0.8, never past 1.2: keeps a resonating loop bounded.
    static float limit(float x) noexcept {
        const float size = std::abs(x);
        return size <= 0.8f ? x : std::copysign(0.8f + 0.4f * std::tanh((size - 0.8f) / 0.4f), x);
    }
    void play(int which, float excite, float spread, float level, float& left, float& right) noexcept {
        auto& bank = banks[static_cast<std::size_t>(which)];
        const float scale = level * 1.4f / std::sqrt(static_cast<float>(std::max(1, bank.count)));
        for (int s = 0; s < bank.count; ++s) {
            auto& string = bank.strings[static_cast<std::size_t>(s)];
            float* line = lines.data() + static_cast<std::size_t>((which * stringCount + s) * length);
            const int first = position - string.whole + 1;
            const float y = string.a * line[first & mask] + string.b * line[(first - 1) & mask]
                          + string.c * line[(first - 2) & mask] + string.d * line[(first - 3) & mask];
            string.held += string.damping * (y - string.held);
            line[position] = limit(string.gain * string.held + string.feed * excite);
            const float out = y * scale, pan = (s & 1) != 0 ? spread : -spread;
            left += out * (1.0f - std::max(0.0f, pan));
            right += out * (1.0f + std::min(0.0f, pan));
        }
    }
    // Coefficients for the controls as they are now, and the drift at this song time.
    void update(int which, double seconds) noexcept {
        auto& bank = banks[static_cast<std::size_t>(which)];
        const double sampleRate = currentSampleRate(), pi = juce::MathConstants<double>::pi;
        const double cutoff = std::min(0.45 * sampleRate, 600.0 * std::pow(20.0, value(brightness)));
        const double pole = std::exp(-2.0 * pi * cutoff / sampleRate);
        const double ringSeconds = value(ring), wander = 0.006 * value(drift);
        for (int s = 0; s < bank.count; ++s) {
            auto& string = bank.strings[static_cast<std::size_t>(s)];
            const double frequency = string.frequency
                * (1.0 + wander * std::sin(2.0 * pi * (string.driftRate * seconds + string.driftPhase)));
            const double w = 2.0 * pi * frequency / sampleRate;
            const double filterDelay = std::atan2(pole * std::sin(w), 1.0 - pole * std::cos(w)) / w;
            const double filterGain = (1.0 - pole) / std::sqrt(1.0 - 2.0 * pole * std::cos(w) + pole * pole);
            const double delay = juce::jlimit(2.0, static_cast<double>(length - 4), sampleRate / frequency - filterDelay);
            const double decay = std::pow(10.0, -3.0 / (ringSeconds * frequency));
            const double gain = std::min(decay / filterGain, std::sqrt(decay));
            string.whole = static_cast<int>(delay);
            const float f = static_cast<float>(delay - string.whole);
            string.a = -f * (f - 1.0f) * (f - 2.0f) / 6.0f;
            string.b = (f + 1.0f) * (f - 1.0f) * (f - 2.0f) / 2.0f;
            string.c = -(f + 1.0f) * f * (f - 2.0f) / 2.0f;
            string.d = (f + 1.0f) * f * (f - 1.0f) / 6.0f;
            string.damping = static_cast<float>(1.0 - pole);
            string.gain = static_cast<float>(gain);
            string.feed = std::max(0.08f, static_cast<float>(std::sqrt(1.0 - std::min(1.0, gain * gain))));
        }
    }
    // A new scale, tuning, low note or span takes the other bank of strings and crossfades to it.
    void retune() noexcept {
        const auto classes = static_cast<std::uint32_t>(projectScaleClasses.load(std::memory_order_relaxed)) & 0x0fffu;
        const auto root = static_cast<std::uint32_t>(projectScaleRoot.load(std::memory_order_relaxed)) % 12u;
        const auto mode = static_cast<std::uint32_t>(juce::roundToInt(value(tuning)));
        const auto low = static_cast<std::uint32_t>(juce::roundToInt(value(lowNote)));
        const auto octaves = static_cast<std::uint32_t>(juce::roundToInt(value(span)));
        const auto key = classes | (root << 12) | (mode << 16) | (low << 18) | (octaves << 25);
        if (active >= 0 && (key == banks[static_cast<std::size_t>(active)].key || fade < 1.0f)) return;
        const int next = active < 0 ? 0 : 1 - active;
        std::fill_n(lines.begin() + next * stringCount * length, stringCount * length, 0.0f);
        configure(banks[static_cast<std::size_t>(next)], static_cast<std::uint16_t>(classes), static_cast<int>(root),
                  static_cast<int>(mode), static_cast<int>(low), static_cast<int>(octaves));
        banks[static_cast<std::size_t>(next)].key = key;
        fade = active < 0 ? 1.0f : 0.0f;
        active = next;
    }
    static void configure(Bank& bank, std::uint16_t classes, int root, int mode, int low, int octaves) noexcept {
        std::array<int, 64> notes{};
        int found = 0;
        for (int note = low; note <= std::min(highestNote, low + 12 * octaves) && found < 64; ++note) {
            const int fromRoot = devices::pitchClass(note - root);
            if (mode == 0 ? devices::inScale(note, classes) : fromRoot == 0 || (mode == 2 && fromRoot == 7))
                notes[static_cast<std::size_t>(found++)] = note;
        }
        // Too many notes: take 24 evenly. Few (octaves, fifths): a second, slightly sharp string on each.
        const int copies = found > 0 && found <= stringCount / 2 ? 2 : 1;
        bank.count = std::min(stringCount, found * copies);
        for (int s = 0; s < bank.count; ++s) {
            const int index = found > stringCount ? juce::roundToInt(s * (found - 1) / static_cast<double>(stringCount - 1))
                                                  : s / copies;
            const double cents = s % copies == 0 ? 0.0 : 4.0;
            devices::Random random(devices::seedFrom(static_cast<std::uint64_t>(s)));
            auto& string = bank.strings[static_cast<std::size_t>(s)];
            string = {};
            string.frequency = 440.0 * std::pow(2.0, (notes[static_cast<std::size_t>(index)] - 69 + cents / 100.0) / 12.0);
            string.driftRate = 0.08 + 0.3 * random.unit();
            string.driftPhase = random.unit();
        }
    }
    static Layout layout() {
        Layout l;
        const auto whole = [](const char* id, const char* name, float low, float high, float def, Format format) {
            return std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 1}, name,
                juce::NormalisableRange<float>(low, high, 1.0f), def,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction(std::move(format.text))
                                                     .withValueFromStringFunction(std::move(format.parse)));
        };
        l.add(floatParameter(leylines::ring, "Ring", {0.2f, 12, 2.5f}, 2.5f, plainFormat(" s", 1)));
        l.add(floatParameter(leylines::brightness, "Brightness", {0, 1, 0}, 0.6f, percentFormat()));
        l.add(whole(leylines::lowNote, "Low note", 36, 72, 48,
                    {[](float v, int) { return juce::MidiMessage::getMidiNoteName(juce::roundToInt(v), true, true, 4); },
                     [](const juce::String& t) {
                         for (int note = 36; note <= 72; ++note)
                             if (t.trim().equalsIgnoreCase(juce::MidiMessage::getMidiNoteName(note, true, true, 4)))
                                 return static_cast<float>(note);
                         return parseNumber(t);
                     }}));
        l.add(whole(leylines::span, "Span", 2, 4, 3, plainFormat(" oct", 0)));
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{leylines::tuning, 1}, "Tuning",
            juce::StringArray{"Project scale", "Octaves", "Fifths"}, 0));
        l.add(floatParameter(leylines::drift, "Drift", {0, 1, 0}, 0.15f, percentFormat()));
        l.add(floatParameter(leylines::width, "Width", {0, 1, 0}, 0.8f, percentFormat()));
        l.add(floatParameter(leylines::mix, "Mix", {0, 1, 0}, 0.3f, percentFormat()));
        return l;
    }

    Source ring, brightness, lowNote, span, tuning, drift, width, mix;
    std::vector<float> lines;
    std::array<Bank, 2> banks;
    devices::BeatClock clock;
    devices::Smoother widthGlide, mixGlide;
    int active{-1}, position{};
    float fade{1.0f}, fadeStep{}, highPass{}, rumble{};
};

} // namespace alien::stock

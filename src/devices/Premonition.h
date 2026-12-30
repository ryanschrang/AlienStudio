#pragma once
// Alien Premonition (docs/NEW_DEVICES_PLAN.md, E3): the last slice of the song's grid comes back reversed, swelling up
// to the next grid line. Include StockEffects.h, not this file.
#include "DeviceSupport.h"

namespace alien::stock {
namespace premonition {
inline constexpr const char *length = "length", *swell = "swell", *octave = "octave", *feedback = "feedback",
    *tone = "tone", *duck = "duck", *mix = "mix";
inline constexpr std::array<double, 5> quarters{0.5, 1, 2, 4, 8};   // per choice of Length, in quarter notes
inline constexpr std::array<locale::Id, 5> lengths{locale::Id::premonitionEighth, locale::Id::premonitionQuarter,
    locale::Id::premonitionHalf, locale::Id::premonitionBar, locale::Id::premonitionBars};
inline constexpr Control controls[] = {
    {length, locale::Id::premonitionLength, lengths}, {swell, locale::Id::premonitionSwell},
    {octave, locale::Id::premonitionOctave},          {feedback, locale::Id::premonitionFeedback},
    {tone, locale::Id::premonitionTone},              {duck, locale::Id::premonitionDuck},
    {mix, locale::Id::premonitionMix},
};
inline constexpr DeviceText text{locale::Id::premonitionTip, controls};
} // namespace premonition

class PremonitionEffect final : public Effect {
public:
    static constexpr double longestSeconds = 16.0;   // two bars in full down to 30 BPM

    PremonitionEffect() : Effect(catalog[37], layout()) {
        length = source(premonition::length); swell = source(premonition::swell); octave = source(premonition::octave);
        feedback = source(premonition::feedback); tone = source(premonition::tone); duck = source(premonition::duck);
        mix = source(premonition::mix);
    }
    const DeviceText* deviceText() const noexcept override { return &premonition::text; }
    // The slice being recorded, the one playing, and one more for each round of feedback that is still heard. A round
    // passes the swell twice, early and late, so it keeps at most half of the feedback. 30 seconds is the most the app
    // renders after a song, so under 32 BPM a two-bar slice can lose its last two seconds there.
    double getTailLengthSeconds() const override {
        const double slice = sliceQuarters(tempo.load()) * 60.0 / tempo.load(), again = value(feedback);
        const double rounds = again > 0.001 ? std::ceil(-3.0 / std::log10(0.5 * again)) : 0.0;
        return std::min(30.0, slice * (2.0 + rounds));
    }

    void prepareToPlay(double sampleRate, int) override {
        rate = sampleRate;
        capacity = static_cast<int>(longestSeconds * sampleRate) + 1;
        // 16 bits and four times full scale: two slices of sixteen seconds stay under 25 MB at 192 kHz.
        for (auto& slice : slices) slice.assign(static_cast<std::size_t>(capacity) * 2, 0);
        clock.prepare(sampleRate);
        mixGlide.prepare(sampleRate, 0.02);
        mixGlide.snap(static_cast<float>(value(mix)));
        release = static_cast<float>(std::exp(-1.0 / (0.2 * sampleRate)));
        reset();
    }
    void reset() override {
        clock.reset();
        recording = 0;
        first = written = playedFirst = playedEnd = 0;
        current = 0;
        started = false;
        held = {};
        loudness = 0.0f;
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        const int count = buffer.getNumSamples();
        float* side[2]{buffer.getWritePointer(0), buffer.getWritePointer(1)};
        sanitise(side[0], side[1], count);
        if (count == 0 || slices[0].empty()) return;
        const auto now = clock.advance(getPlayHead(), count);
        tempo.store(now.bpm);
        const double sampleRate = currentSampleRate(), perSample = now.bpm / (60.0 * sampleRate);
        const double grid = sliceQuarters(now.bpm);
        if (now.jumped || grid != lastGrid) started = false;
        lastGrid = grid;
        const float exponent = static_cast<float>(0.5 * std::pow(8.0, value(swell)));
        const float shine = static_cast<float>(value(octave)), again = static_cast<float>(value(feedback));
        const float duckAmount = static_cast<float>(value(duck));
        const double brightness = value(tone);
        const float open = brightness >= 0.999 ? 1.0f : static_cast<float>(1.0 - std::exp(
            -2.0 * juce::MathConstants<double>::pi * std::min(0.45 * sampleRate, 800.0 * std::pow(22.5, brightness)) / sampleRate));
        const float edge = static_cast<float>(1.0 / (0.005 * sampleRate));
        mixGlide.aim(static_cast<float>(value(mix)));
        for (int i = 0; i < count; ++i) {
            const double at = now.ppq + i * perSample;
            const auto index = static_cast<std::int64_t>(std::floor(at / grid + 1.0e-9));
            if (!started) {                                    // a start, a jump or a new length: nothing to play yet
                started = true;
                recording = index;
                first = written = juce::jlimit(0, capacity - 1, juce::roundToInt((at / grid - static_cast<double>(index)) * grid / perSample));
                playedFirst = playedEnd = 0;
            } else if (index != recording) {                   // a grid line: what was recorded is played back
                const bool next = index == recording + 1;
                playedFirst = first;
                playedEnd = next ? written : 0;
                current = 1 - current;
                recording = index;
                first = written = 0;
            }
            const float progress = static_cast<float>(juce::jlimit(0.0, 1.0, at / grid - static_cast<double>(index)));
            const int since = written;
            float wet[2]{};
            if (playedEnd > 0) {
                const float left = static_cast<float>(grid / perSample) * (1.0f - progress);   // samples to the line
                const float envelope = std::pow(progress, exponent) * juce::jlimit(0.0f, 1.0f, left * edge);
                const int backwards = playedEnd - 1 - since;
                // An octave up is read twice as fast, so it fills the second half of the slice.
                const int half = playedEnd / 2, higher = playedEnd - 1 - 2 * (since - half);
                for (int c = 0; c < 2; ++c) {
                    float y = read(backwards, c);
                    if (shine > 0.0f && since >= half) y += shine * read(higher, c);
                    wet[c] = envelope * y / (1.0f + shine);
                }
            }
            const float level = std::max(std::abs(side[0][i]), std::abs(side[1][i]));
            loudness = level > loudness ? level : level + (loudness - level) * release;
            const float ducked = 1.0f - duckAmount * std::min(1.0f, loudness * 4.0f), wetAmount = mixGlide.next();
            const bool room = written < capacity;
            for (int c = 0; c < 2; ++c) {
                const float dry = side[c][i];
                if (room) slices[current][static_cast<std::size_t>(written) * 2 + c] = pack(dry + again * wet[c]);
                held[c] += open * (wet[c] - held[c]);
                side[c][i] = dry + wetAmount * (held[c] * ducked - dry);
            }
            if (room) ++written;
        }
    }

private:
    static constexpr float scale = 32767.0f / 4.0f;
    static std::int16_t pack(float x) noexcept { return static_cast<std::int16_t>(juce::jlimit(-32767.0f, 32767.0f, x * scale)); }
    float read(int index, int channel) const noexcept {
        if (index < playedFirst || index >= playedEnd) return 0.0f;
        return static_cast<float>(slices[1 - current][static_cast<std::size_t>(index) * 2 + channel]) / scale;
    }
    // The chosen length, halved until it fits the longest slice.
    double sliceQuarters(double bpm) const noexcept {
        double grid = premonition::quarters[static_cast<std::size_t>(juce::jlimit(0, 4, juce::roundToInt(value(length))))];
        while (grid * 60.0 / bpm > longestSeconds && grid > 0.01) grid *= 0.5;
        return grid;
    }
    static Layout layout() {
        Layout l;
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{premonition::length, 1}, "Length",
            juce::StringArray{"1/8", "1/4", "1/2", "1 bar", "2 bars"}, 2));
        l.add(floatParameter(premonition::swell, "Swell", {0, 1, 0}, 0.4f, percentFormat()));
        l.add(floatParameter(premonition::octave, "Octave", {0, 1, 0}, 0, percentFormat()));
        l.add(floatParameter(premonition::feedback, "Feedback", {0, 0.8f, 0}, 0, percentFormat()));
        l.add(floatParameter(premonition::tone, "Tone", {0, 1, 0}, 0.8f, percentFormat()));
        l.add(floatParameter(premonition::duck, "Duck", {0, 1, 0}, 0.3f, percentFormat()));
        l.add(floatParameter(premonition::mix, "Mix", {0, 1, 0}, 0.4f, percentFormat()));
        return l;
    }

    Source length, swell, octave, feedback, tone, duck, mix;
    std::array<std::vector<std::int16_t>, 2> slices;
    devices::BeatClock clock;
    devices::Smoother mixGlide;
    std::atomic<double> tempo{120.0};
    std::array<float, 2> held{};
    std::int64_t recording{};
    double lastGrid{};
    int capacity{}, first{}, written{}, playedFirst{}, playedEnd{}, current{};
    float loudness{}, release{};
    bool started{};
};

} // namespace alien::stock

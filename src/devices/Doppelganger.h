#pragma once
// Alien Doppelganger (docs/NEW_DEVICES_PLAN.md, E4): up to three voices singing in the project scale beside a monophonic
// line. The tracker and the shifters are Pitch Correct's (PitchCorrect.h). Include StockEffects.h, not this file.
#include "DeviceSupport.h"
#include <algorithm>

namespace alien::stock {
namespace doppel {
inline constexpr const char *voice1 = "voice1", *voice2 = "voice2", *voice3 = "voice3", *glide = "glide",
    *drift = "drift", *lag = "lag", *spread = "spread", *tone = "tone", *mix = "mix";
inline constexpr int unison = 9;   // the choice that is no steps; choice 0 is off
inline constexpr std::array<locale::Id, 18> intervals{locale::Id::doppelOff,
    locale::Id::doppelDown8, locale::Id::doppelDown7, locale::Id::doppelDown6, locale::Id::doppelDown5,
    locale::Id::doppelDown4, locale::Id::doppelDown3, locale::Id::doppelDown2, locale::Id::doppelDown1,
    locale::Id::doppelUnison,
    locale::Id::doppelUp1, locale::Id::doppelUp2, locale::Id::doppelUp3, locale::Id::doppelUp4,
    locale::Id::doppelUp5, locale::Id::doppelUp6, locale::Id::doppelUp7, locale::Id::doppelUp8};

// What an interval of `semitones` (0 to 20) is called; `number` counts the letter names it spans, 1 to 13.
inline juce::String numberName(int number) {
    constexpr std::array<locale::Id, 13> numbers{locale::Id::doppelFirst, locale::Id::doppelSecond, locale::Id::doppelThird,
        locale::Id::doppelFourth, locale::Id::doppelFifth, locale::Id::doppelSixth, locale::Id::doppelSeventh,
        locale::Id::doppelOctave, locale::Id::doppelNinth, locale::Id::doppelTenth, locale::Id::doppelEleventh,
        locale::Id::doppelTwelfth, locale::Id::doppelThirteenth};
    return locale::tr(numbers[static_cast<std::size_t>(juce::jlimit(1, 13, number) - 1)]);
}
inline juce::String qualityName(int semitones, int number) {
    constexpr std::array<int, 7> major{0, 2, 4, 5, 7, 9, 11};
    const int degree = (number - 1) % 7, off = semitones - major[static_cast<std::size_t>(degree)] - 12 * ((number - 1) / 7);
    const bool perfect = degree == 0 || degree == 3 || degree == 4;
    if (off == 0) return locale::tr(perfect ? locale::Id::doppelPerfect : locale::Id::doppelMajor);
    if (off == 1) return locale::tr(locale::Id::doppelAugmented);
    if (off == -1 && !perfect) return locale::tr(locale::Id::doppelMinor);
    if (off == (perfect ? -1 : -2)) return locale::tr(locale::Id::doppelDiminished);
    return {};
}
inline juce::String named(const juce::String& quality, int number) {
    return locale::tr(locale::Id::doppelNamed).replace("%1", quality).replace("%2", numberName(number)).trim();
}
// "+4 (major third up)". In a seven-note scale a step is an interval number and the quality depends on the note sung, so
// both qualities are given; in other scales the intervals are named by their size, or given as a range when many differ.
inline juce::String intervalLabel(int choice, std::uint16_t classes) {
    const int steps = choice - unison;
    if (choice <= 0) return {};
    const auto figure = locale::tr(intervals[static_cast<std::size_t>(choice)]);
    if (steps == 0) return figure + " (" + numberName(1) + ")";
    std::vector<int> sizes;
    int notes = 0;
    for (int note = 60; note < 72; ++note) {
        if (classes != 0 && ((classes >> (note % 12)) & 1) == 0) continue;
        ++notes;
        sizes.push_back(std::abs(devices::scaleStep(note, steps, classes) - note));
    }
    if (notes == 0) return figure;
    std::sort(sizes.begin(), sizes.end());
    sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());
    const auto either = [](const juce::String& a, const juce::String& b) {
        return locale::tr(locale::Id::doppelEither).replace("%1", a).replace("%2", b);
    };
    constexpr std::array<int, 21> numberOf{1, 2, 2, 3, 3, 4, 4, 5, 6, 6, 7, 7, 8, 9, 9, 10, 10, 11, 11, 12, 13};
    juce::String name;
    const bool few = sizes.size() <= 2 && sizes.back() <= 20;
    if (few && notes == 7) {
        const int number = std::abs(steps) + 1;
        const auto low = qualityName(sizes.front(), number), high = qualityName(sizes.back(), number);
        if (number == 8 && sizes.size() == 1 && sizes.front() == 12) name = numberName(8);
        else if (low.isNotEmpty() && high.isNotEmpty()) name = named(sizes.size() == 1 ? low : either(low, high), number);
    } else if (few) {
        const auto bySize = [&](int size) {
            const int number = numberOf[static_cast<std::size_t>(size)];
            return size == 12 ? numberName(8) : named(qualityName(size, number), number);
        };
        name = sizes.size() == 1 ? bySize(sizes.front()) : either(bySize(sizes.front()), bySize(sizes.back()));
    }
    if (name.isEmpty())
        name = locale::tr(locale::Id::doppelRange).replace("%1", juce::String(sizes.front())).replace("%2", juce::String(sizes.back()));
    return figure + " (" + locale::tr(steps > 0 ? locale::Id::doppelAbove : locale::Id::doppelBelow).replace("%1", name) + ")";
}

inline constexpr Control controls[] = {
    {voice1, locale::Id::doppelVoice1, intervals, 2, intervalLabel}, {voice2, locale::Id::doppelVoice2, intervals, 2, intervalLabel},
    {voice3, locale::Id::doppelVoice3, intervals, 2, intervalLabel}, {glide, locale::Id::doppelGlide},
    {drift, locale::Id::doppelDrift},              {lag, locale::Id::doppelLag},
    {spread, locale::Id::doppelSpread},            {tone, locale::Id::doppelTone},
    {mix, locale::Id::doppelMix},
};
inline constexpr DeviceText text{locale::Id::doppelTip, controls, 144};   // room for an interval's name
} // namespace doppel

class DoppelgangerEffect final : public Effect {
public:
    static constexpr int voices = 3;

    DoppelgangerEffect() : Effect(catalog[38], layout()) {
        interval = {source(doppel::voice1), source(doppel::voice2), source(doppel::voice3)};
        glide = source(doppel::glide); drift = source(doppel::drift); lag = source(doppel::lag);
        spread = source(doppel::spread); tone = source(doppel::tone); mix = source(doppel::mix);
    }
    const DeviceText* deviceText() const noexcept override { return &doppel::text; }
    double getTailLengthSeconds() const override { return 0.6; }

    void prepareToPlay(double sampleRate, int) override {
        rate = sampleRate;
        tracker.prepare(sampleRate);
        for (auto& shifter : shifters) shifter.prepare(sampleRate);
        const auto longest = static_cast<std::size_t>(sampleRate * 0.13) + 2;
        for (auto& line : lags) line.assign(longest, 0.0f);
        clock.prepare(sampleRate);
        mixGlide.prepare(sampleRate, 0.02);
        mixGlide.snap(static_cast<float>(value(mix)));
        rise = static_cast<float>(1.0 - std::exp(-1.0 / (0.01 * sampleRate)));
        fall = static_cast<float>(1.0 - std::exp(-1.0 / (0.08 * sampleRate)));
        reset();
    }
    void reset() override {
        tracker.reset();
        for (auto& shifter : shifters) shifter.reset();
        for (auto& line : lags) std::fill(line.begin(), line.end(), 0.0f);
        clock.reset();
        lagAt = {}; darkened = {}; presence = {};
        note = 0;
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        const int count = buffer.getNumSamples();
        auto* left = buffer.getWritePointer(0);
        auto* right = buffer.getWritePointer(1);
        sanitise(left, right, count);
        if (count == 0 || lags[0].empty()) return;
        const auto now = clock.advance(getPlayHead(), count);
        const double sampleRate = currentSampleRate(), pi = juce::MathConstants<double>::pi;
        const auto classes = projectScaleClasses.load(std::memory_order_relaxed);
        const double wander = value(drift), width = value(spread);
        const float open = static_cast<float>(1.0 - std::exp(-2.0 * pi * std::min(0.45 * sampleRate,
            1000.0 * std::pow(16.0, value(tone))) / sampleRate));
        const float speed = static_cast<float>(value(glide));
        mixGlide.aim(static_cast<float>(value(mix)));
        std::array<float, chunk> l{}, r{}, wetLeft{}, wetRight{};
        for (int start = 0; start < count; start += chunk) {
            const int size = std::min(chunk, count - start);
            std::copy_n(left + start, size, l.begin());
            std::copy_n(right + start, size, r.begin());
            tracker.process(l.data(), r.data(), size, {0, ScaleType::chromatic, 0.0f, 1.0f, 0x0fff, 0.0});
            const double heard = tracker.heardNote();
            if (heard > 0.0) note = juce::roundToInt(heard);
            wetLeft = {}; wetRight = {};
            const double seconds = now.ppq * 60.0 / now.bpm + start / sampleRate;
            for (int v = 0; v < voices; ++v) {
                const int choice = juce::roundToInt(value(interval[static_cast<std::size_t>(v)]));
                auto& level = presence[static_cast<std::size_t>(v)];
                const float wanted = choice > 0 && heard > 0.0 ? 1.0f : 0.0f;
                // The interval between two scale notes, so the singer's own bends stay.
                double semitones = 0.0;
                if (choice > 0 && note > 0)
                    semitones = devices::scaleStep(note, choice - doppel::unison, classes) - devices::nearestScaleNote(note, classes);
                const double cents = 14.0 * wander * std::sin(2.0 * pi * (rates[v] * seconds + 0.31 * v));
                std::copy_n(left + start, size, l.begin());
                std::copy_n(right + start, size, r.begin());
                shifters[static_cast<std::size_t>(v)].process(l.data(), r.data(), size,
                    {0, ScaleType::chromatic, speed, 1.0f, 0, std::pow(2.0, (semitones + cents / 100.0) / 12.0)});
                auto& line = lags[static_cast<std::size_t>(v)];
                auto& at = lagAt[static_cast<std::size_t>(v)];
                const int length = static_cast<int>(line.size());
                const int behind = static_cast<int>(value(lag) * (v + 1) * 0.04 * sampleRate);
                const float pan = static_cast<float>(width) * pans[v];
                auto& dull = darkened[static_cast<std::size_t>(v)];
                for (int i = 0; i < size; ++i) {
                    level += (wanted > level ? rise : fall) * (wanted - level);
                    line[static_cast<std::size_t>(at)] = 0.5f * (l[static_cast<std::size_t>(i)] + r[static_cast<std::size_t>(i)]);
                    const float voice = line[static_cast<std::size_t>((at - behind + length) % length)];
                    at = (at + 1) % length;
                    dull += open * (voice - dull);
                    const float out = 0.7f * level * dull;
                    wetLeft[static_cast<std::size_t>(i)] += out * (1.0f - std::max(0.0f, pan));
                    wetRight[static_cast<std::size_t>(i)] += out * (1.0f + std::min(0.0f, pan));
                }
            }
            for (int i = 0; i < size; ++i) {
                const float wet = mixGlide.next();
                left[start + i] += wet * (wetLeft[static_cast<std::size_t>(i)] - left[start + i]);
                right[start + i] += wet * (wetRight[static_cast<std::size_t>(i)] - right[start + i]);
            }
        }
    }

private:
    static constexpr int chunk = 64;
    static constexpr std::array<double, voices> rates{0.23, 0.37, 0.29};
    static constexpr std::array<float, voices> pans{-1.0f, 1.0f, 0.3f};

    static Layout layout() {
        Layout l;
        juce::StringArray names{"Off"};
        for (int steps = -8; steps <= 8; ++steps) names.add(steps > 0 ? "+" + juce::String(steps) : juce::String(steps));
        const auto voice = [&](const char* id, const char* name, int def) {
            l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{id, 1}, name, names, def));
        };
        voice(doppel::voice1, "Voice 1", doppel::unison + 2);
        voice(doppel::voice2, "Voice 2", 0);
        voice(doppel::voice3, "Voice 3", 0);
        l.add(floatParameter(doppel::glide, "Glide", {0, 200, 40}, 30, millisecondsFormat()));
        l.add(floatParameter(doppel::drift, "Drift", {0, 1, 0}, 0.25f, percentFormat()));
        l.add(floatParameter(doppel::lag, "Lag", {0, 1, 0}, 0.25f, percentFormat()));
        l.add(floatParameter(doppel::spread, "Spread", {0, 1, 0}, 0.6f, percentFormat()));
        l.add(floatParameter(doppel::tone, "Tone", {0, 1, 0}, 0.7f, percentFormat()));
        l.add(floatParameter(doppel::mix, "Mix", {0, 1, 0}, 0.4f, percentFormat()));
        return l;
    }

    std::array<Source, voices> interval;
    Source glide, drift, lag, spread, tone, mix;
    dsp::PitchCorrector tracker;
    std::array<dsp::PitchCorrector, voices> shifters;
    std::array<std::vector<float>, voices> lags;
    std::array<int, voices> lagAt{};
    std::array<float, voices> darkened{}, presence{};
    devices::BeatClock clock;
    devices::Smoother mixGlide;
    float rise{}, fall{};
    int note{};
};

} // namespace alien::stock

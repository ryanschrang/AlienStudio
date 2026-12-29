#pragma once
// Alien Vortex (docs/NEW_DEVICES_PLAN.md, E2): eight filters an octave apart, all moving one way. Each fades in at one
// end of the range and out at the other, so the sweep never arrives. Include StockEffects.h, not this file.
#include "DeviceSupport.h"

namespace alien::stock {
namespace vortex {
inline constexpr const char *direction = "direction", *sync = "sync", *speed = "speed", *shape = "shape",
    *focus = "focus", *spiral = "spiral", *stereo = "stereo", *mix = "mix";
inline constexpr std::array<double, 7> syncBars{0, 1, 2, 4, 8, 16, 32};   // per choice; 0 is free running
inline constexpr std::array<locale::Id, 2> directions{locale::Id::vortexUp, locale::Id::vortexDown};
inline constexpr std::array<locale::Id, 7> syncs{locale::Id::vortexFree, locale::Id::vortexBar1, locale::Id::vortexBar2,
    locale::Id::vortexBar4, locale::Id::vortexBar8, locale::Id::vortexBar16, locale::Id::vortexBar32};
inline constexpr std::array<locale::Id, 2> shapes{locale::Id::vortexPeaks, locale::Id::vortexNotches};
inline constexpr Control controls[] = {
    {direction, locale::Id::vortexDirection, directions}, {sync, locale::Id::vortexSync, syncs},
    {speed, locale::Id::vortexSpeed},                     {shape, locale::Id::vortexShape, shapes},
    {focus, locale::Id::vortexFocus},                     {spiral, locale::Id::vortexSpiral},
    {stereo, locale::Id::vortexStereo},                   {mix, locale::Id::vortexMix},
};
inline constexpr DeviceText text{locale::Id::vortexTip, controls};
} // namespace vortex

class VortexEffect final : public Effect {
public:
    static constexpr int filters = 8;
    static constexpr double lowest = 40.0;   // Hz; the range is eight octaves above it

    VortexEffect() : Effect(catalog[36], layout()) {
        direction = source(vortex::direction); sync = source(vortex::sync); speed = source(vortex::speed);
        shape = source(vortex::shape); focus = source(vortex::focus); spiral = source(vortex::spiral);
        stereo = source(vortex::stereo); mix = source(vortex::mix);
    }
    const DeviceText* deviceText() const noexcept override { return &vortex::text; }
    double getTailLengthSeconds() const override { return 1.0 + 2.0 * value(spiral); }

    void prepareToPlay(double sampleRate, int) override {
        rate = sampleRate;
        // Two slightly different echo times, so the spiral's repeats spread.
        for (int c = 0; c < 2; ++c) trail[c].assign(static_cast<std::size_t>(sampleRate * (c == 0 ? 0.093 : 0.117)) + 1, 0.0f);
        clock.prepare(sampleRate);
        mixGlide.prepare(sampleRate, 0.02);
        spiralGlide.prepare(sampleRate, 0.02);
        mixGlide.snap(static_cast<float>(value(mix)));
        spiralGlide.snap(static_cast<float>(value(spiral)));
        reset();
    }
    void reset() override {
        for (auto& side : states) side = {};
        for (auto& side : trail) std::fill(side.begin(), side.end(), 0.0f);
        clock.reset();
        travelled = 0.0;
        echoAt = {};
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        const int count = buffer.getNumSamples();
        float* side[2]{buffer.getWritePointer(0), buffer.getWritePointer(1)};
        sanitise(side[0], side[1], count);
        if (count == 0 || trail[0].empty()) return;
        const auto now = clock.advance(getPlayHead(), count);
        const double sampleRate = currentSampleRate();
        const double bars = vortex::syncBars[static_cast<std::size_t>(juce::jlimit(0, 6, juce::roundToInt(value(sync))))];
        const double perSample = value(speed) / sampleRate;                  // free: octaves a sample
        const double quartersPerSample = now.bpm / (60.0 * sampleRate);
        const double heading = value(direction) > 0.5 ? -1.0 : 1.0;
        const double offset = 0.5 * value(stereo);
        const bool notches = value(shape) > 0.5;
        const double damping = 1.0 / (1.0 + 11.0 * value(focus));          // 1 / Q
        if (now.jumped) travelled = now.ppq * 60.0 / now.bpm * value(speed);   // free running restarts from the song
        mixGlide.aim(static_cast<float>(value(mix)));
        spiralGlide.aim(static_cast<float>(value(spiral)));
        for (int start = 0; start < count; start += chunk) {
            const int end = std::min(count, start + chunk);
            const double position = heading * (bars > 0.0 ? (now.ppq + start * quartersPerSample) / (4.0 * bars)
                                                          : travelled + start * perSample);
            std::array<std::array<Coefficients, filters>, 2> tuned;
            for (int c = 0; c < 2; ++c)
                for (int k = 0; k < filters; ++k) {
                    double place = std::fmod(k + position + c * offset, static_cast<double>(filters));
                    if (place < 0.0) place += filters;
                    tuned[c][k] = coefficients(lowest * std::pow(2.0, place), place, damping, sampleRate);
                }
            for (int i = start; i < end; ++i) {
                const float wetAmount = mixGlide.next(), feedback = 0.6f * spiralGlide.next();
                for (int c = 0; c < 2; ++c) {
                    auto& line = trail[c];
                    auto& at = echoAt[c];
                    const float dry = side[c][i];
                    const float input = dry + feedback * line[at];
                    float y = notches ? input : 0.0f;
                    for (int k = 0; k < filters; ++k) {
                        const auto& t = tuned[c][k];
                        auto& s = states[c][k];
                        const float x = notches ? y : input;
                        const float v1 = t.a1 * s.first + t.a2 * (x - s.second);
                        const float v2 = s.second + t.a2 * s.first + t.a3 * (x - s.second);
                        s.first = 2.0f * v1 - s.first;
                        s.second = 2.0f * v2 - s.second;
                        const float band = t.k * v1 * t.weight;
                        if (notches) y -= band; else y += band;
                    }
                    const float wet = 2.0f * std::tanh(0.6f * y);
                    // The peaks add up to at most twice the input, so halve what goes round again.
                    line[at] = notches ? wet : 0.5f * wet;
                    at = at + 1 < static_cast<int>(line.size()) ? at + 1 : 0;
                    side[c][i] = dry + wetAmount * (wet - dry);
                }
            }
        }
        travelled += count * perSample;
    }

private:
    static constexpr int chunk = 16;
    struct Coefficients { float a1{}, a2{}, a3{}, k{}, weight{}; };
    struct State { float first{}, second{}; };

    // A state-variable band-pass, stable while it moves, and how loud it is at this place in the range.
    static Coefficients coefficients(double frequency, double place, double damping, double sampleRate) noexcept {
        const double pi = juce::MathConstants<double>::pi;
        const double g = std::tan(pi * std::min(frequency, 0.45 * sampleRate) / sampleRate);
        const double a1 = 1.0 / (1.0 + g * (g + damping));
        const double bell = std::sin(pi * place / filters);
        return {static_cast<float>(a1), static_cast<float>(g * a1), static_cast<float>(g * g * a1),
                static_cast<float>(damping), static_cast<float>(bell * bell)};
    }
    static Layout layout() {
        Layout l;
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{vortex::direction, 1}, "Direction",
            juce::StringArray{"Up", "Down"}, 0));
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{vortex::sync, 1}, "Sync",
            juce::StringArray{"Free", "1 bar", "2 bars", "4 bars", "8 bars", "16 bars", "32 bars"}, 3));
        l.add(floatParameter(vortex::speed, "Speed", {0.01f, 4, 0.2f}, 0.1f, plainFormat(" Hz")));
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{vortex::shape, 1}, "Shape",
            juce::StringArray{"Peaks", "Notches"}, 0));
        l.add(floatParameter(vortex::focus, "Focus", {0, 1, 0}, 0.4f, percentFormat()));
        l.add(floatParameter(vortex::spiral, "Spiral", {0, 1, 0}, 0, percentFormat()));
        l.add(floatParameter(vortex::stereo, "Stereo offset", {0, 1, 0}, 0.25f, percentFormat()));
        l.add(floatParameter(vortex::mix, "Mix", {0, 1, 0}, 0.6f, percentFormat()));
        return l;
    }

    Source direction, sync, speed, shape, focus, spiral, stereo, mix;
    std::array<std::array<State, filters>, 2> states{};
    std::array<std::vector<float>, 2> trail;   // the spiral's echo
    std::array<int, 2> echoAt{};
    devices::BeatClock clock;
    devices::Smoother mixGlide, spiralGlide;
    double travelled{};
};

} // namespace alien::stock

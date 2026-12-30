#pragma once
// Alien Doppelganger: a C in C major with a voice two steps up adds an E, and unpitched sound adds nothing.
// StockDevicesTests only.
#include "StockEffects.h"
#include <cmath>
#include <vector>

namespace doppel_checks {
inline double strength(const std::vector<float>& x, double hz, double rate) {
    const double c = 2.0 * std::cos(2.0 * juce::MathConstants<double>::pi * hz / rate);
    double a = 0.0, b = 0.0;
    for (const float v : x) { const double s = v + c * a - b; b = a; a = s; }
    return std::sqrt(std::max(0.0, a * a + b * b - c * a * b)) / static_cast<double>(x.size());
}
inline void run(void (*require)(bool, const juce::String&)) {
    using namespace alien;
    using stock::doppel::intervalLabel;
    using stock::doppel::unison;
    const auto says = [&](int steps, int scale, const juce::String& wanted) {
        const auto got = intervalLabel(unison + steps, static_cast<std::uint16_t>(scale));
        require(got == wanted, "Doppelganger interval " + juce::String(steps) + ": " + got);
    };
    says(4, 0x0fff, "+4 (major third up)");
    says(4, 0, "+4 (major third up)");
    says(2, 0x0ab5, "+2 (minor or major third up)");
    says(-4, 0x0ab5, "-4 (diminished or perfect fifth down)");
    says(7, 0x0ab5, "+7 (octave up)");
    says(2, 0x0295, "+2 (major third or perfect fourth up)");   // C major pentatonic
    says(0, 0x0ab5, "0 (unison)");
    locale::setLanguage(locale::Language::spanish);
    says(4, 0x0fff, juce::String::fromUTF8("+4 (tercera mayor arriba)"));
    says(2, 0x0ab5, juce::String::fromUTF8("+2 (tercera menor o mayor arriba)"));
    locale::setLanguage(locale::Language::english);
    constexpr double rate = 48000.0;
    constexpr int size = 512;
    const auto before = stock::projectScaleClasses.load();
    stock::projectScaleClasses = 0x0ab5;   // C major
    auto device = stock::create("doppelganger");
    for (const auto& [id, plain] : {std::pair<const char*, float>{"mix", 1.0f}, {"glide", 0.0f}, {"drift", 0.0f}, {"lag", 0.0f}}) {
        auto* parameter = device->parameters.getParameter(id);
        parameter->setValueNotifyingHost(parameter->convertTo0to1(plain));
    }
    device->setRateAndBufferSizeDetails(rate, size);
    device->prepareToPlay(rate, size);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer(2, size);
    std::vector<float> sung;
    double phase = 0.0;
    for (int b = 0; b < 190; ++b) {
        for (int i = 0; i < size; ++i) {
            const float x = 0.4f * static_cast<float>(std::sin(phase));
            phase += 2.0 * juce::MathConstants<double>::pi * 261.6256 / rate;
            buffer.setSample(0, i, x); buffer.setSample(1, i, x);
        }
        device->processBlock(buffer, midi);
        if (b >= 40)
            for (int i = 0; i < size; ++i) sung.push_back(buffer.getSample(0, i));
    }
    // The two-tap shifter puts its lines a few hertz beside the note, so take the strongest within 8 Hz.
    const auto around = [&](double hz) {
        double best = 0.0;
        for (double at = hz - 8.0; at <= hz + 8.0; at += 0.25) best = std::max(best, strength(sung, at, rate));
        return best;
    };
    const double e = around(329.6276), c = around(261.6256), g = around(391.9954);
    require(e > 0.03 && e > 3.0 * c && e > 3.0 * g,
            "Doppelganger sings E over C: E " + juce::String(e, 4) + ", C " + juce::String(c, 4) + ", G " + juce::String(g, 4));

    device->reset();
    juce::Random random(5);
    double sum = 0.0;
    for (int b = 0; b < 120; ++b) {
        for (int i = 0; i < size; ++i) {
            const float x = random.nextFloat() * 0.6f - 0.3f;
            buffer.setSample(0, i, x); buffer.setSample(1, i, x);
        }
        device->processBlock(buffer, midi);
        if (b >= 40)
            for (int i = 0; i < size; ++i) sum += static_cast<double>(buffer.getSample(0, i)) * buffer.getSample(0, i);
    }
    const double level = std::sqrt(sum / (80 * size));
    require(level < 0.005, "Doppelganger adds nothing to noise: " + juce::String(level, 5));
    stock::projectScaleClasses = before;
}
} // namespace doppel_checks

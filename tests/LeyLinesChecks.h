#pragma once
// Alien Ley Lines: the strings ring on the project scale, and a change of scale does not click. StockDevicesTests only.
#include "StockEffects.h"
#include <cmath>
#include <vector>

namespace leylines_checks {
inline void set(alien::stock::Effect& device, const char* id, float plain) {
    auto* parameter = device.parameters.getParameter(id);
    parameter->setValueNotifyingHost(parameter->convertTo0to1(plain));
}
// How strongly `x` holds one frequency (Goertzel).
inline double strength(const std::vector<float>& x, double hz, double rate) {
    const double c = 2.0 * std::cos(2.0 * juce::MathConstants<double>::pi * hz / rate);
    double a = 0.0, b = 0.0;
    for (const float v : x) { const double s = v + c * a - b; b = a; a = s; }
    return std::sqrt(std::max(0.0, a * a + b * b - c * a * b)) / static_cast<double>(x.size());
}
inline void run(void (*require)(bool, const juce::String&)) {
    using namespace alien;
    constexpr double rate = 48000.0;
    constexpr int size = 512;
    const auto classesBefore = stock::projectScaleClasses.load();
    const auto rootBefore = stock::projectScaleRoot.load();
    stock::projectScaleClasses = 0x0ab5;   // C major
    stock::projectScaleRoot = 0;
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer(2, size);

    auto device = stock::create("leylines");
    set(*device, "mix", 1.0f); set(*device, "drift", 0.0f); set(*device, "width", 0.0f);
    set(*device, "ring", 4.0f); set(*device, "brightness", 0.8f); set(*device, "lowNote", 60.0f); set(*device, "span", 2.0f);
    device->setRateAndBufferSizeDetails(rate, size);
    device->prepareToPlay(rate, size);
    juce::Random random(3);
    std::vector<float> ringing;
    for (int b = 0; b < 150; ++b) {
        for (int i = 0; i < size; ++i) {
            const float noise = b < 20 ? random.nextFloat() * 0.5f - 0.25f : 0.0f;
            buffer.setSample(0, i, noise); buffer.setSample(1, i, noise);
        }
        device->processBlock(buffer, midi);
        if (b >= 24)
            for (int i = 0; i < size; ++i) ringing.push_back(buffer.getSample(0, i));
    }
    const auto at = [&](int note) { return strength(ringing, 440.0 * std::pow(2.0, (note - 69) / 12.0), rate); };
    double weakestOn = 1.0, strongestOff = 0.0;
    for (const int note : {60, 62, 64, 65, 67, 69, 71}) weakestOn = std::min(weakestOn, at(note));
    for (const int note : {61, 63, 66, 68, 70}) strongestOff = std::max(strongestOff, at(note));
    require(weakestOn > 4.0 * strongestOff, "Ley Lines rings on the notes of the scale, not between them: "
            + juce::String(weakestOn, 6) + " against " + juce::String(strongestOff, 6));

    // A steady tone while the scale changes: no step larger than the strings make anyway.
    device->reset();
    double phase = 0.0;
    float last = 0.0f, before = 0.0f, during = 0.0f;
    for (int b = 0; b < 200; ++b) {
        for (int i = 0; i < size; ++i) {
            const float tone = 0.3f * static_cast<float>(std::sin(phase));
            phase += 2.0 * juce::MathConstants<double>::pi * 261.6256 / rate;
            buffer.setSample(0, i, tone); buffer.setSample(1, i, tone);
        }
        if (b == 100) stock::projectScaleClasses = 0x0ad5;   // D major: C sharp and F sharp
        device->processBlock(buffer, midi);
        for (int i = 0; i < size; ++i) {
            const float step = std::abs(buffer.getSample(0, i) - last);
            last = buffer.getSample(0, i);
            if (b >= 60 && b < 100) before = std::max(before, step);
            if (b >= 100 && b < 130) during = std::max(during, step);
        }
    }
    require(during <= before * 1.2f, "a scale change does not click: " + juce::String(during, 5) + " against " + juce::String(before, 5));

    stock::projectScaleClasses = classesBefore;
    stock::projectScaleRoot = rootBefore;
}
} // namespace leylines_checks

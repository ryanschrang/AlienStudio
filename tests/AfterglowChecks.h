#pragma once
// Alien Afterglow: a held moment stays at its level for a minute, and survives a save and reload. StockDevicesTests only.
#include "StockEffects.h"
#include <cmath>
#include <vector>

namespace afterglow_checks {
inline void set(alien::stock::Effect& device, const char* id, float plain) {
    auto* parameter = device.parameters.getParameter(id);
    parameter->setValueNotifyingHost(parameter->convertTo0to1(plain));
}
// The level of `seconds` of silence in, from the left channel.
inline double listen(alien::stock::Effect& device, double seconds) {
    constexpr int size = 512;
    juce::AudioBuffer<float> buffer(2, size);
    juce::MidiBuffer midi;
    double sum = 0.0;
    const int blocks = static_cast<int>(seconds * 48000.0 / size);
    for (int b = 0; b < blocks; ++b) {
        buffer.clear();
        device.processBlock(buffer, midi);
        for (int i = 0; i < size; ++i) sum += static_cast<double>(buffer.getSample(0, i)) * buffer.getSample(0, i);
    }
    return std::sqrt(sum / std::max(1, blocks * size));
}
inline void run(void (*require)(bool, const juce::String&)) {
    using namespace alien;
    constexpr double rate = 48000.0;
    constexpr int size = 512;
    auto device = stock::create("afterglow");
    set(*device, "mix", 1.0f);
    device->setRateAndBufferSizeDetails(rate, size);
    device->prepareToPlay(rate, size);
    juce::AudioBuffer<float> buffer(2, size);
    juce::MidiBuffer midi;
    double angle = 0.0;
    for (int b = 0; b < 190; ++b) {
        for (int i = 0; i < size; ++i) {
            const float x = 0.3f * static_cast<float>(std::sin(angle) + std::sin(angle * 2.5));
            angle += 2.0 * juce::MathConstants<double>::pi * 220.0 / rate;
            buffer.setSample(0, i, x); buffer.setSample(1, i, x);
        }
        if (b == 140) set(*device, "hold", 1.0f);
        device->processBlock(buffer, midi);
    }
    listen(*device, 3.0);
    const double early = listen(*device, 4.0);
    listen(*device, 50.0);
    const double late = listen(*device, 4.0);
    require(early > 0.03, "Afterglow sounds on after the input stops: " + juce::String(early, 4));
    require(late > 0.85 * early && late < 1.15 * early, "Afterglow holds its level for a minute: " + juce::String(early, 4)
            + " then " + juce::String(late, 4));

    juce::MemoryBlock saved;
    device->getStateInformation(saved);
    auto again = stock::create("afterglow");
    again->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    again->setRateAndBufferSizeDetails(rate, size);
    again->prepareToPlay(rate, size);
    listen(*again, 1.0);
    const double reloaded = listen(*again, 4.0);
    require(reloaded > 0.85 * early && reloaded < 1.15 * early, "a reloaded Afterglow plays what it held: " + juce::String(reloaded, 4));

    set(*again, "hold", 0.0f);
    listen(*again, 12.0);
    require(listen(*again, 1.0) < 0.001, "Afterglow lets go when Hold is off");
    juce::MemoryBlock released;
    again->getStateInformation(released);
    require(released.getSize() < saved.getSize() / 2, "nothing is saved once Hold is off");
}
} // namespace afterglow_checks

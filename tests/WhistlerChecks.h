#pragma once
// Alien Whistler: legato notes glide, detached notes do not, and letting a key go returns to the one still held.
// StockDevicesTests only.
#include "StockEffects.h"
#include <cmath>

namespace whistler_checks {
inline void run(void (*require)(bool, const juce::String&)) {
    using namespace alien;
    constexpr double rate = 48000.0;
    constexpr int size = 480;
    auto device = stock::createInstrument("whistler");
    auto& whistler = static_cast<stock::Whistler&>(*device);
    const auto set = [&](const char* id, float plain) {
        auto* parameter = device->parameters.getParameter(id);
        parameter->setValueNotifyingHost(parameter->convertTo0to1(plain));
    };
    set("glide", 500.0f); set("fall", 0.0f); set("release", 100.0f); set("space", 0.0f);
    device->setRateAndBufferSizeDetails(rate, size);
    device->prepareToPlay(rate, size);
    juce::AudioBuffer<float> buffer(2, size);
    const auto block = [&](std::initializer_list<juce::MidiMessage> messages) {
        juce::MidiBuffer midi;
        for (const auto& message : messages) midi.addEvent(message, 0);
        device->processBlock(buffer, midi);
    };
    const auto on = [](int note) { return juce::MidiMessage::noteOn(1, note, 0.8f); };
    const auto off = [](int note) { return juce::MidiMessage::noteOff(1, note); };
    const auto at = [&](double note) { return std::abs(whistler.soundingPitch() - note) < 0.05; };

    block({on(60)});
    require(at(60), "Whistler starts on the note");
    block({on(72)});
    require(whistler.soundingPitch() > 60.0 && whistler.soundingPitch() < 66.0, "Whistler glides between legato notes");
    for (int i = 0; i < 100; ++i) block({});
    require(at(72), "Whistler arrives on the newest note");
    block({off(72)});
    for (int i = 0; i < 100; ++i) block({});
    require(at(60), "Whistler returns to the key still held");
    block({off(60)});
    for (int i = 0; i < 20; ++i) block({});
    require(buffer.getMagnitude(0, size) == 0.0f, "Whistler falls silent after its release");
    block({on(67)});
    require(at(67), "Whistler does not glide between detached notes");
}
} // namespace whistler_checks

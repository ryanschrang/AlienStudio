#pragma once
// Alien Premonition: the output is the previous slice reversed, ending on the grid line, and a jump of the transport
// clears it. StockDevicesTests only.
#include "StockEffects.h"
#include <cmath>
#include <vector>

namespace premonition_checks {
struct Head final : juce::AudioPlayHead {
    PositionInfo info;
    juce::Optional<PositionInfo> getPosition() const override { return info; }
};
inline void run(void (*require)(bool, const juce::String&)) {
    using namespace alien;
    constexpr double rate = 48000.0;
    constexpr int size = 480, slice = 24000;   // a quarter note at 120
    auto device = stock::create("premonition");
    for (const auto& [id, plain] : {std::pair<const char*, float>{"length", 1.0f}, {"mix", 1.0f}, {"duck", 0.0f},
                                    {"tone", 1.0f}, {"swell", 0.0f}}) {
        auto* parameter = device->parameters.getParameter(id);
        parameter->setValueNotifyingHost(parameter->convertTo0to1(plain));
    }
    Head head;
    head.info.setBpm(120.0);
    head.info.setIsPlaying(true);
    device->setPlayHead(&head);
    device->setRateAndBufferSizeDetails(rate, size);
    device->prepareToPlay(rate, size);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer(2, size);
    std::vector<float> out;
    const auto play = [&](double fromQuarter, int blocks, int click) {
        for (int b = 0; b < blocks; ++b) {
            head.info.setPpqPosition(fromQuarter + b * 0.02);
            buffer.clear();
            if (b == click / size) buffer.setSample(0, click % size, 0.8f);
            device->processBlock(buffer, midi);
            for (int i = 0; i < size; ++i) out.push_back(buffer.getSample(0, i));
        }
    };
    play(0.0, 2 * slice / size, 2400);
    int loudest = 0;
    for (int i = 0; i < 2 * slice; ++i)
        if (std::abs(out[static_cast<std::size_t>(i)]) > std::abs(out[static_cast<std::size_t>(loudest)])) loudest = i;
    require(std::abs(loudest - (slice + slice - 1 - 2400)) <= 2,
            "Premonition plays the previous slice backwards, ending on the grid: heard at " + juce::String(loudest));
    require(std::abs(out[static_cast<std::size_t>(loudest)] - 0.8f * std::sqrt(0.9f)) < 0.02f, "Premonition swells");

    out.clear();
    play(2.0, slice / size, 2400);       // records a click
    play(9.0, slice / size, 1 << 30);    // the transport jumps: nothing of it is left
    float after = 0.0f;
    for (std::size_t i = static_cast<std::size_t>(slice); i < out.size(); ++i) after = std::max(after, std::abs(out[i]));
    require(after < 1.0e-6f, "Premonition forgets the slice at a jump");

    // Two bars at 30 BPM is sixteen seconds, and all of it plays: a click near its start comes back near the end of the next.
    constexpr int longest = 16 * 48000, click = 2400;
    auto* length = device->parameters.getParameter("length");
    length->setValueNotifyingHost(length->convertTo0to1(4.0f));
    head.info.setBpm(30.0);
    device->prepareToPlay(rate, size);
    float heard = 0.0f;
    int where = 0;
    for (int b = 0; b < 2 * longest / size; ++b) {
        head.info.setPpqPosition(b * 0.005);
        buffer.clear();
        if (b == click / size) buffer.setSample(0, click % size, 0.8f);
        device->processBlock(buffer, midi);
        for (int i = 0; i < size && b * size + i >= longest; ++i)
            if (std::abs(buffer.getSample(0, i)) > heard) { heard = std::abs(buffer.getSample(0, i)); where = b * size + i; }
    }
    require(std::abs(where - (2 * longest - 1 - click)) <= 2,
            "Premonition plays all of two bars at 30 BPM: heard at " + juce::String(where));
    require(std::abs(device->getTailLengthSeconds() - 30.0) < 1.0e-9, "Premonition's tail stays within 30 seconds");
}
} // namespace premonition_checks

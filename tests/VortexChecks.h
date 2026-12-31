#pragma once
// Alien Vortex: the sweep's position follows the song, and the loudness does not jump as a filter wraps.
// StockDevicesTests only.
#include "StockEffects.h"
#include <cmath>
#include <vector>

namespace vortex_checks {
struct Head final : juce::AudioPlayHead {
    PositionInfo info;
    juce::Optional<PositionInfo> getPosition() const override { return info; }
};
inline void run(void (*require)(bool, const juce::String&)) {
    using namespace alien;
    constexpr double rate = 48000.0, bpm = 120.0;
    constexpr int size = 480;                       // 0.02 quarters a block
    juce::MidiBuffer midi;
    // The same noise at the same song position, whether the song got there by playing or by starting there.
    const auto render = [&](double fromQuarter, double toQuarter) {
        auto device = stock::create("vortex");
        for (const auto& [id, plain] : {std::pair<const char*, float>{"mix", 1.0f}, {"sync", 1.0f}, {"focus", 0.6f}}) {
            auto* parameter = device->parameters.getParameter(id);
            parameter->setValueNotifyingHost(parameter->convertTo0to1(plain));
        }
        Head head;
        head.info.setBpm(bpm);
        head.info.setIsPlaying(true);
        device->setPlayHead(&head);
        device->setRateAndBufferSizeDetails(rate, size);
        device->prepareToPlay(rate, size);
        std::vector<float> out;
        juce::AudioBuffer<float> buffer(2, size);
        const int blocks = juce::roundToInt((toQuarter - fromQuarter) * 50.0);
        for (int b = 0; b < blocks; ++b) {
            const double quarter = fromQuarter + b * 0.02;
            head.info.setPpqPosition(quarter);
            juce::Random noise(juce::roundToInt(quarter * 50.0) + 1);
            for (int i = 0; i < size; ++i) {
                const float x = noise.nextFloat() * 0.5f - 0.25f;
                buffer.setSample(0, i, x); buffer.setSample(1, i, x);
            }
            device->processBlock(buffer, midi);
            for (int i = 0; i < size; ++i) out.push_back(buffer.getSample(0, i));
        }
        return out;
    };
    const auto whole = render(0.0, 12.0), late = render(8.0, 12.0);
    float worst = 0.0f;
    for (std::size_t i = late.size() / 2; i < late.size(); ++i)
        worst = std::max(worst, std::abs(late[i] - whole[whole.size() - late.size() + i]));
    require(worst < 0.005f, "Vortex sweeps to the song position: differs by " + juce::String(worst, 5));

    // Loudness in tenth-of-a-quarter windows over three bars (twelve wraps of one filter or another).
    std::vector<double> levels;
    constexpr std::size_t window = 24000;   // one quarter
    for (std::size_t at = window; at + window <= whole.size(); at += window / 2) {
        double sum = 0.0;
        for (std::size_t i = at; i < at + window; ++i) sum += static_cast<double>(whole[i]) * whole[i];
        levels.push_back(std::sqrt(sum / window));
    }
    double worstStep = 1.0;
    for (std::size_t i = 1; i < levels.size(); ++i)
        worstStep = std::max(worstStep, std::max(levels[i], levels[i - 1]) / std::max(1.0e-9, std::min(levels[i], levels[i - 1])));
    require(worstStep < 1.3, "Vortex has no level jump as it wraps: " + juce::String(worstStep, 3));
}
} // namespace vortex_checks

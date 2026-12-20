#pragma once
// REQ-17, REQ-22: how much of each audio block a track's plugins use, and the delay they add, as the Mixer strip shows them.
// Pure helpers: the audio thread only reads the clock and stores one number per track.
#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace alien::track_load {
inline constexpr float maxShare = 4.0f;   // the readout stops at 400 percent

// The share of a block's time budget `ticks` took: 0 is idle, 1 is the whole block. Never negative, never NaN.
inline float share(std::int64_t ticks, std::int64_t ticksPerSecond, int samples, double rate) noexcept {
    if (ticks <= 0 || ticksPerSecond <= 0 || samples <= 0 || !(rate > 0.0)) return 0.0f;
    const double budget = static_cast<double>(ticksPerSecond) * static_cast<double>(samples) / rate;
    const double value = static_cast<double>(ticks) / budget;
    return std::isfinite(value) ? static_cast<float>(std::min(value, static_cast<double>(maxShare))) : 0.0f;
}
// One-pole smoothing, so the figure does not flicker from block to block. A bad earlier value starts again from `now`.
inline float smoothed(float previous, float now) noexcept {
    const float from = std::isfinite(previous) ? std::clamp(previous, 0.0f, maxShare) : now;
    const float to = std::isfinite(now) ? std::clamp(now, 0.0f, maxShare) : 0.0f;
    return from + 0.05f * (to - from);
}
inline int percent(float shareOfBlock) noexcept { return std::isfinite(shareOfBlock) ? juce::roundToInt(100.0f * std::clamp(shareOfBlock, 0.0f, maxShare)) : 0; }
inline double latencyMs(std::int64_t samples, double rate) noexcept {
    return samples > 0 && rate > 0.0 ? 1000.0 * static_cast<double>(samples) / rate : 0.0;
}
// "CPU 3%  12 ms"
inline juce::String text(float shareOfBlock, double latencyMilliseconds) {
    const double ms = std::isfinite(latencyMilliseconds) ? std::max(0.0, latencyMilliseconds) : 0.0;
    return "CPU " + juce::String(percent(shareOfBlock)) + "%  " + juce::String(juce::roundToInt(ms)) + " ms";
}
// REQ-22: what each plugin of one rack costs. The audio thread stores one smoothed share per plugin; the message thread
// lists them, dearest first, so a crackling session shows its cause.
struct PluginCost { juce::String name; float share{}; };
inline void sortByCost(std::vector<PluginCost>& costs) {
    std::stable_sort(costs.begin(), costs.end(), [](const PluginCost& a, const PluginCost& b) { return a.share > b.share; });
}
// "Reverb  12%": one line of the list.
inline juce::String costLine(const PluginCost& cost) {
    return (cost.name.isEmpty() ? juce::String("Plugin") : cost.name) + "  " + juce::String(percent(cost.share)) + "%";
}
} // namespace alien::track_load

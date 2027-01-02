#pragma once
#include "EffectSlotMix.h"
#include "PluginRuntime.h"
#include "RetiringMailbox.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <vector>

// REQ-21: hearing a device while it is built in Plug Studio. Its stock effects run on one track, after the track's own
// effects and before its fader, without going into the project. The message thread builds the chain and hands it over;
// the audio thread only plays it. build() and follow() are in DeviceAuditionBuild.h, which needs the plugin host.
namespace alien {

class DeviceAuditionChain {
public:
    // Message thread. Nullptr, with the reason, when an effect cannot be made.
    static std::shared_ptr<DeviceAuditionChain> build(const PluginRackState& rack, int track, double rate, juce::String& error);
    ~DeviceAuditionChain() { for (auto& block : blocks) block->processor->releaseResources(); }

    // Message thread. Takes the settings of a device with the same effects in the same order, so a knob is heard without a
    // break. False when the effects differ (build another chain).
    bool follow(const PluginRackState& rack);
    int track() const noexcept { return row; }
    double rate() const noexcept { return sampleRate; }
    // Message thread: fades back to the track as it is.
    void stop() noexcept { playing.store(false, std::memory_order_release); }

    // Audio thread.
    void process(juce::AudioBuffer<float>& buffer, int samples) noexcept {
        const float target = playing.load(std::memory_order_acquire) ? 1.0f : 0.0f;
        if ((target == 0.0f && level == 0.0f) || samples > PluginRuntime::blockSize || buffer.getNumChannels() < 2) return;
        for (int c = 0; c < 2; ++c) std::copy_n(buffer.getReadPointer(c), samples, original[static_cast<std::size_t>(c)].data());
        for (auto& block : blocks) {
            if (block->bypass.load(std::memory_order_relaxed)) continue;
            for (int c = 0; c < 2; ++c) std::copy_n(buffer.getReadPointer(c), samples, dry[static_cast<std::size_t>(c)].data());
            juce::AudioBuffer<float> view(buffer.getArrayOfWritePointers(), 2, samples);
            midi.clear();
            block->processor->processBlock(view, midi);
            block->mix.process(buffer.getWritePointer(0), buffer.getWritePointer(1), dry[0].data(), dry[1].data(), samples,
                               block->processor->getLatencySamples(), block->wet.load(std::memory_order_relaxed));
        }
        auto* left = buffer.getWritePointer(0);
        auto* right = buffer.getWritePointer(1);
        for (int i = 0; i < samples; ++i) {
            level = target > level ? std::min(target, level + step) : std::max(target, level - step);
            if (!std::isfinite(left[i]) || !std::isfinite(right[i])) left[i] = right[i] = 0.0f;
            left[i] = original[0][static_cast<std::size_t>(i)] + (left[i] - original[0][static_cast<std::size_t>(i)]) * level;
            right[i] = original[1][static_cast<std::size_t>(i)] + (right[i] - original[1][static_cast<std::size_t>(i)]) * level;
        }
    }

private:
    DeviceAuditionChain(int trackSlot, double deviceRate)
        : row(trackSlot), sampleRate(deviceRate), step(static_cast<float>(1.0 / std::max(1.0, deviceRate * 0.01))) {}
    static std::unique_ptr<juce::AudioProcessor> stockOf(const PluginState& state, juce::String& error);
    struct Block {
        std::uint64_t device{};
        juce::String description;
        juce::String state;   // message thread: of a device slot, the state last taken (EXT-01)
        std::unique_ptr<juce::AudioProcessor> processor;
        EffectSlotMix mix;
        std::atomic<float> wet{1.0f};
        std::atomic<bool> bypass{false};
    };
    using Samples = std::array<std::array<float, PluginRuntime::blockSize>, 2>;
    std::vector<std::unique_ptr<Block>> blocks;
    const int row;
    const double sampleRate;
    const float step;
    float level{};                      // audio thread: 0 the track as it is, 1 through the device
    std::atomic<bool> playing{true};
    Samples original{}, dry{};
    juce::MidiBuffer midi;
};

// The engine's end: which chain plays, if any.
class DeviceAudition {
public:
    // Message thread.
    void play(std::shared_ptr<DeviceAuditionChain> chain) {
        auto holder = std::make_shared<Holder>();
        holder->chain = std::move(chain);
        box.publish(std::move(holder));
    }
    // Audio thread, once per processing block.
    void process(std::array<juce::AudioBuffer<float>, maxSessionTracks>& tracks, std::size_t inUse, int samples, double rate) noexcept {
        box.consume();
        const auto* holder = box.current();
        if (holder == nullptr || holder->chain == nullptr || holder->chain->rate() != rate) return;
        const auto track = static_cast<std::size_t>(std::max(0, holder->chain->track()));
        if (track < inUse) holder->chain->process(tracks[track], samples);
    }

private:
    struct Holder { std::shared_ptr<DeviceAuditionChain> chain; };
    RetiringMailbox<Holder> box{std::make_shared<const Holder>()};
};

} // namespace alien

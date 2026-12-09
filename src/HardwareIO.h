#pragma once
#include <atomic>
#include <cstdint>

namespace alien {

// The audio device's channels for the block being rendered, as devices that talk to outboard hardware see them.
// The engine fills it on the audio thread before every block; the pointers are only valid inside that block.
// Outputs 1 and 2 carry the mix, so they are never offered as sends.
struct HardwareIO {
    const float* const* inputs{};
    float* const* outputs{};
    std::atomic<int> inputCount{0}, outputCount{0};   // also read by device windows
    int offset{};        // first sample of this block in the device buffers
    int deviceBlock{};   // the device's buffer size
    // Which sends devices wrote to (bit n: channel n), so a channel two devices share can be reported.
    mutable std::uint32_t claimed{}, claimedTwice{};   // audio thread, this block
    std::atomic<std::uint32_t> sharedSends{0};         // the last finished block's shared channels

    // A track's MIDI output, as an External Instrument needs it. The engine fills it; null in most tests (the offline render engine fills it too, but a render is refused while a device is active).
    struct MidiPort {
        enum class State { none, missing, open };   // no output set; set but its port is not open; ready
        State (*state)(void* context, int track) noexcept{};
        void (*note)(void* context, int track, int note, float velocity, bool on, int sampleOffset) noexcept{};
        void* context{};
    } midi;

    void claim(int channel) const noexcept {
        if (channel < 0 || channel >= 32) return;
        const auto bit = std::uint32_t{1} << channel;
        claimedTwice |= claimed & bit;
        claimed |= bit;
    }
    void newBlock() noexcept {
        sharedSends.store(claimedTwice, std::memory_order_relaxed);
        claimed = claimedTwice = 0;
    }

    const float* input(int channel) const noexcept {
        if (inputs == nullptr || channel < 0 || channel >= inputCount.load(std::memory_order_relaxed)) return nullptr;
        return inputs[channel] != nullptr ? inputs[channel] + offset : nullptr;
    }
    float* send(int channel) const noexcept {
        if (outputs == nullptr || channel < 2 || channel >= outputCount.load(std::memory_order_relaxed)) return nullptr;
        return outputs[channel] != nullptr ? outputs[channel] + offset : nullptr;
    }
};

// A hosted processor that reads or writes hardware channels.
struct HardwareDevice {
    virtual ~HardwareDevice() = default;
    virtual void bindHardware(const HardwareIO*) noexcept = 0;
    virtual void bindTrack(int) noexcept {}   // the track whose instrument slot holds the device
};

}  // namespace alien

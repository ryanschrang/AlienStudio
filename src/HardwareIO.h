#pragma once
#include <atomic>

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
};

}  // namespace alien

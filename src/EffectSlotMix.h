#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace alien {

// The control thread prepares the dry history. The callback only reads and writes
// that storage. Linear gains preserve the level when dry and wet are identical.
class EffectSlotMix {
public:
    void prepare(int capacity, double sampleRate, float wet) {
        left.assign(static_cast<std::size_t>(capacity) + 1, 0.0f);
        right.assign(left.size(), 0.0f);
        cursor = 0;
        current = target = wet;
        rampLength = std::max(1, static_cast<int>(sampleRate * 0.01));
        remaining = 0;
    }

    bool process(float* wetLeft, float* wetRight, const float* dryLeft, const float* dryRight,
                 int count, int latency, float wet) noexcept {
        if (latency < 0 || static_cast<std::size_t>(latency) >= left.size()) return wet == 1.0f && current == 1.0f;
        if (wet != target) {
            target = wet;
            remaining = rampLength;
            increment = (target - current) / static_cast<float>(remaining);
        }
        if (latency == 0 && current == 1.0f && remaining == 0) return true;
        const auto length = left.size();
        auto read = cursor + length - static_cast<std::size_t>(latency);
        if (read >= length) read -= length;
        for (int i = 0; i < count; ++i) {
            left[cursor] = dryLeft[i];
            right[cursor] = dryRight[i];
            if (remaining > 0) {
                current += increment;
                if (--remaining == 0) current = target;
            }
            if (current != 1.0f) {
                const float dry = 1.0f - current;
                wetLeft[i] = wetLeft[i] * current + left[read] * dry;
                wetRight[i] = wetRight[i] * current + right[read] * dry;
            }
            if (++cursor == length) cursor = 0;
            if (++read == length) read = 0;
        }
        return true;
    }

private:
    std::vector<float> left, right;
    std::size_t cursor{};
    float current{1.0f}, target{1.0f}, increment{};
    int rampLength{1}, remaining{};
};

} // namespace alien

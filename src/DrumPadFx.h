#pragma once

#include "StockSampleDsp.h"
#include <array>
#include <cstdint>

namespace alien {

inline constexpr int drumPadCount = 128;

enum class DrumPadEffect : std::uint8_t { off, saturation, bitCrusher, mono };

struct DrumPadInsert {
    DrumPadEffect effect{};
    std::uint8_t amount{}; // percent
    bool operator==(const DrumPadInsert&) const = default;

    bool valid() const noexcept {
        return effect <= DrumPadEffect::mono && (effect == DrumPadEffect::off ? amount == 0 : amount > 0 && amount <= 100);
    }
};

inline constexpr std::size_t drumPadInsertCount = 3;
using DrumPadInsertChain = std::array<DrumPadInsert, drumPadInsertCount>;

// These insert kernels have no latency or tails.
inline void processDrumPadInsert(const DrumPadInsert& slot, float& left, float& right) noexcept {
    const float amount = static_cast<float>(slot.amount) * 0.01f;
    switch (slot.effect) {
    case DrumPadEffect::off: break;
    case DrumPadEffect::saturation: {
        const float drive = 1.0f + amount * 7.0f;
        left = static_cast<float>(dsp::saturate(dsp::SaturationCurve::soft, left * drive));
        right = static_cast<float>(dsp::saturate(dsp::SaturationCurve::soft, right * drive));
        break;
    }
    case DrumPadEffect::bitCrusher: {
        const int bits = 16 - (slot.amount * 12 + 50) / 100;
        const double scale = 1 << (bits - 1);
        left = static_cast<float>(dsp::quantizeBipolar(left, scale));
        right = static_cast<float>(dsp::quantizeBipolar(right, scale));
        break;
    }
    case DrumPadEffect::mono: {
        const float side = (left - right) * 0.5f * amount;
        left -= side;
        right += side;
        break;
    }
    }
}

inline void processDrumPadInserts(const DrumPadInsertChain& chain, float& left, float& right) noexcept {
    for (const auto& slot : chain) processDrumPadInsert(slot, left, right);
}

} // namespace alien

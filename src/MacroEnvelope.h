#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// REQ-29 (format 138): a note envelope on a rack macro. A note on the Session track it listens to starts an ADSR that
// moves the macro, so every parameter the macro is mapped to follows each note. Advanced once per block. Plain numbers:
// the audio thread evaluates it.
namespace alien {
// The most envelopes that run at once, across every rack; the audio thread keeps one state for each.
inline constexpr int maxMacroEnvelopes = 64;

// Which keys a track has down, and how many notes have started on it. A note shorter than a block still counts.
struct NoteGate {
    std::array<std::uint64_t, 2> keys{};
    std::uint32_t starts{};
    void note(int key, bool on) noexcept {
        if (key < 0 || key > 127) return;
        auto& word = keys[static_cast<std::size_t>(key / 64)];
        const auto bit = std::uint64_t{1} << (key % 64);
        if (on) { word |= bit; ++starts; } else word &= ~bit;
    }
    void clear() noexcept { keys = {}; }
    bool held() const noexcept { return (keys[0] | keys[1]) != 0; }
};

struct MacroEnvelope {
    bool on{};
    std::uint64_t source{};      // the Session track whose notes start it, by its universal track identity (0: none)
    float attackMs{10.0f};       // 1 to 5000
    float decayMs{200.0f};       // 1 to 5000
    float sustain{0.5f};         // 0 to 1
    float releaseMs{300.0f};     // 1 to 10000
    float depth{0.5f};           // -1 to 1: how far the macro moves at full level
    static constexpr float minMs = 1.0f, maxMs = 5000.0f, maxReleaseMs = 10000.0f;
    bool operator==(const MacroEnvelope&) const = default;
    bool isDefault() const { return *this == MacroEnvelope{}; }
    bool valid() const {
        return std::isfinite(attackMs) && attackMs >= minMs && attackMs <= maxMs && std::isfinite(decayMs) && decayMs >= minMs && decayMs <= maxMs
            && std::isfinite(sustain) && sustain >= 0.0f && sustain <= 1.0f && std::isfinite(releaseMs) && releaseMs >= minMs && releaseMs <= maxReleaseMs
            && std::isfinite(depth) && depth >= -1.0f && depth <= 1.0f && (!on || source != 0);
    }
    struct State { float level{}; bool attacking{}; std::uint32_t starts{}; };
    // The level after one block, given the source track's gate. A new note starts the attack again from the current
    // level. Audio thread safe.
    float advance(State& state, std::uint32_t starts, bool held, double seconds) const noexcept {
        const bool triggered = starts != state.starts;
        state.starts = starts;
        if (triggered) state.attacking = true;
        const auto step = [seconds](float ms) { return static_cast<float>(seconds * 1000.0 / std::max(minMs, ms)); };
        if (state.attacking && (held || triggered)) {
            state.level += step(attackMs);
            if (state.level >= 1.0f) { state.level = 1.0f; state.attacking = false; }
        } else if (held) {
            state.level = std::max(sustain, state.level - (1.0f - sustain) * step(decayMs));
        } else {
            state.attacking = false;
            state.level = std::max(0.0f, state.level - step(releaseMs));
        }
        return state.level;
    }
};
} // namespace alien

#pragma once
// INTEL-01: which octave and inversion to play a chord in, so that one chord moves to the next by small steps. Shared by
// the Session Players and the chord assistant's previews. Pure; no allocation.
#include "PianoRollChordStamp.h"
#include <cstdlib>
#include <limits>

namespace alien {

// The voicing nearest to the one before it (`before` empty for a first chord), so the hand moves as little as it can.
// `root` is a pitch class.
inline ChordPitches nearestVoicing(int root, ChordType quality, const ChordPitches& before) noexcept {
    ChordPitches best;
    double bestCost = std::numeric_limits<double>::max();
    ChordStampSettings plain;
    plain.type = quality;
    const auto count = chordPitches(plain).count;
    for (int octave = 48; octave <= 72; octave += 12)
        for (std::size_t inversion = 0; inversion < count; ++inversion) {
            ChordStampSettings stamp;
            stamp.root = octave + root;
            stamp.type = quality;
            stamp.inversion = static_cast<int>(inversion);
            const auto candidate = chordPitches(stamp);
            if (candidate.count == 0) continue;
            double middle = 0.0, cost = 0.0;
            for (std::size_t i = 0; i < candidate.count; ++i) middle += candidate.values[i];
            middle /= static_cast<double>(candidate.count);
            for (std::size_t i = 0; before.count > 0 && i < candidate.count; ++i) {
                int nearest = 127;
                for (std::size_t j = 0; j < before.count; ++j) nearest = std::min(nearest, std::abs(candidate.values[i] - before.values[j]));
                cost += nearest;
            }
            // Around E4: a pull that keeps a long progression from drifting up or down the keyboard.
            cost += std::abs(middle - 64.0) * (before.count == 0 ? 1.0 : 0.35);
            if (cost < bestCost) { bestCost = cost; best = candidate; }
        }
    return best;
}

} // namespace alien

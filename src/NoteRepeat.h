#pragma once
// MIDI-07 Note repeat: while a live key is held, it is struck again on every line of a beat grid (a quarter note down
// to a 32nd, straight or triplet), at the velocity it was pressed with. The grid follows the transport's beat when it
// plays and a free-running beat at the project tempo when it does not, so repeats stay in time with the music.
//
// The engine calls press/release for the live notes it plays (after Play in key), and advance() once per block with
// the block's beat span; each retrigger is a note-off then a note-on of the held note. Releasing a note ends its
// repeats, and the release itself is the player's own note-off, so nothing is left hanging. A note pressed less than
// half a grid step before a line waits for the next one, so a press just before the beat does not sound twice.
// Block-accurate (repeats land at the start of the block holding the line). Fixed storage: no allocation, no locks.
#include <array>
#include <cmath>
#include <cstdint>

namespace alien {

class NoteRepeat {
public:
    static constexpr int maxHeld = 32;
    // Rates: 0 off; then 1/4, 1/8, 1/8 triplet, 1/16, 1/16 triplet, 1/32 (in beats).
    static constexpr std::array<double, 7> rateBeats{0.0, 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125};
    static constexpr std::array<const char*, 7> rateNames{"Off", "1/4", "1/8", "1/8 triplet", "1/16", "1/16 triplet", "1/32"};
    static constexpr int rateCount = static_cast<int>(rateBeats.size());

    // `source` tells apart where a note came from (a MIDI channel, or the typing keyboard), so its release matches.
    void press(int note, float velocity, int source, double beat) noexcept {
        if (note < 0 || note > 127 || !(velocity > 0.0f)) return;
        for (auto& h : held) if (h.active && h.note == note && h.source == source) { h.velocity = velocity; h.pressed = beat; return; }
        for (auto& h : held) if (!h.active) { h = {true, static_cast<std::int16_t>(note), static_cast<std::int16_t>(source), velocity, beat}; return; }
        // Full: the oldest press makes way (its own note-off still comes from the player).
        auto* oldest = &held[0];
        for (auto& h : held) if (h.pressed < oldest->pressed) oldest = &h;
        *oldest = {true, static_cast<std::int16_t>(note), static_cast<std::int16_t>(source), velocity, beat};
    }
    void release(int note, int source) noexcept {
        for (auto& h : held) if (h.active && h.note == note && h.source == source) h.active = false;
    }
    // Every note from `source` (a channel's all-notes-off), or every note when source is -1.
    void releaseAll(int source = -1) noexcept {
        for (auto& h : held) if (source < 0 || h.source == source) h.active = false;
    }
    int heldCount() const noexcept { int n = 0; for (const auto& h : held) n += h.active ? 1 : 0; return n; }

    // The grid lines in (from, to]: each held note pressed at least half a step before a line is struck again there.
    // emit(note, velocity, source): velocity 0 is the note-off before the strike.
    template <class Emit>
    int advance(double from, double to, int rate, Emit&& emit) noexcept {
        if (rate <= 0 || rate >= rateCount || !(to > from) || !std::isfinite(from) || !std::isfinite(to)) return 0;
        const double step = rateBeats[static_cast<std::size_t>(rate)];
        int struck = 0;
        // At most one strike per block, on the last line it holds (a locate, or a block longer than a step, skips).
        double line = std::floor(to / step + 1e-9) * step;
        if (line <= from + 1e-9) return 0;
        for (auto& h : held) {
            if (!h.active || line - h.pressed < step * 0.5 - 1e-9) continue;
            emit(static_cast<int>(h.note), 0.0f, static_cast<int>(h.source));
            emit(static_cast<int>(h.note), h.velocity, static_cast<int>(h.source));
            ++struck;
        }
        return struck;
    }

private:
    struct Held { bool active{}; std::int16_t note{}, source{}; float velocity{}; double pressed{}; };
    std::array<Held, maxHeld> held{};
};

} // namespace alien

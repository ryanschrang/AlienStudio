#pragma once
// INTEL-01 / MIDI-05 live arpeggiator: while it is on, the live keys held down (MIDI input and the typing keyboard,
// after Play in key) are not played as a chord; instead one of them sounds on each line of a beat grid, in a chosen
// order (up, down, up and down, as played, or a seeded random walk), over one to four octaves. The grid follows the
// transport's beat when it plays and a free-running beat at the tempo when it does not, like Note repeat.
//
// The engine calls press/release for the live notes it would have played and advance() once per block with the
// block's beat span. Each strike is the previous arpeggio note's note-off (if it is still sounding) then the new
// note-on; the note-off also comes `gate` of a step after the strike. When the last key is let go, or the arpeggiator
// is turned off, the sounding note ends at the next block, so nothing hangs. release() says whether the note was the
// arpeggiator's, so a key pressed before it was turned on still gets its own note-off.
// Block-accurate (one strike per block, at the start of the block holding the line). Fixed storage: no allocation,
// no locks.
#include "NoteRepeat.h"
#include "MusicalContext.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

namespace alien {

class Arpeggiator {
public:
    static constexpr int maxHeld = 32, maxOctaves = 4;
    enum class Order { up, down, upDown, asPlayed, random };
    static constexpr std::array<const char*, 5> orderNames{"Up", "Down", "Up and down", "As played", "Random"};
    static constexpr int orderCount = static_cast<int>(orderNames.size());
    // The share of a step each note sounds for before its note-off.
    static constexpr double gate = 0.5;

    // `source` tells apart where a note came from (a MIDI channel, or the typing keyboard), so its release matches.
    void press(int note, float velocity, int source) noexcept {
        if (note < 0 || note > 127 || !(velocity > 0.0f)) return;
        for (auto& h : held) if (h.active && h.note == note && h.source == source) { h.velocity = velocity; return; }
        Held* slot = nullptr;
        for (auto& h : held) if (!h.active) { slot = &h; break; }
        if (slot == nullptr) {   // full: the oldest press makes way
            slot = &held[0];
            for (auto& h : held) if (h.order < slot->order) slot = &h;
        }
        *slot = {true, static_cast<std::int16_t>(note), static_cast<std::int16_t>(source), velocity, ++pressCount};
    }
    // True when the arpeggiator was holding the note: the caller then does not pass the release on.
    bool release(int note, int source) noexcept {
        bool mine = false;
        for (auto& h : held) if (h.active && h.note == note && h.source == source) { h.active = false; mine = true; }
        return mine;
    }
    // Every note from `source` (a channel's all-notes-off), or every note when source is -1.
    void releaseAll(int source = -1) noexcept {
        for (auto& h : held) if (source < 0 || h.source == source) h.active = false;
    }
    // A panic: the engine silences everything itself, so only forget what was held and sounding.
    void reset() noexcept { releaseAll(); sounding = {}; position = 0; walk = 0x9E3779B9u; }
    int heldCount() const noexcept { int n = 0; for (const auto& h : held) n += h.active ? 1 : 0; return n; }
    int soundingNote() const noexcept { return sounding.active ? sounding.note : -1; }

    // The block (from, to] in beats. rate indexes NoteRepeat::rateBeats (0 off). emit(note, velocity, source):
    // velocity 0 is a note-off.
    template <class Emit>
    int advance(double from, double to, int rate, int orderIndex, int octaves, Emit&& emit, std::uint16_t pitchMask = 0) noexcept {
        if (!(to > from) || !std::isfinite(from) || !std::isfinite(to)) return 0;
        const bool on = rate > 0 && rate < NoteRepeat::rateCount;
        if (!on) {   // turned off: end the sounding note and let the keys go (their releases then pass through)
            stopSounding(emit);
            releaseAll(); position = 0;
            return 0;
        }
        const double step = NoteRepeat::rateBeats[static_cast<std::size_t>(rate)];
        const int count = heldCount();
        if (count == 0) { stopSounding(emit); position = 0; return 0; }
        if (sounding.active && to >= sounding.off - 1e-9) stopSounding(emit);
        const double line = std::floor(to / step + 1e-9) * step;
        if (line <= from + 1e-9) return 0;
        // The notes to step through: the held keys in order, then the same an octave up, and so on.
        const auto order = static_cast<Order>(orderIndex >= 0 && orderIndex < orderCount ? orderIndex : 0);
        std::array<Held, maxHeld> keys{};
        int n = 0;
        for (const auto& h : held) if (h.active) keys[static_cast<std::size_t>(n++)] = h;
        for (int i = 1; i < n; ++i)   // insertion sort: by pitch, or by when pressed
            for (int j = i; j > 0; --j) {
                auto& a = keys[static_cast<std::size_t>(j - 1)]; auto& b = keys[static_cast<std::size_t>(j)];
                const bool swap = order == Order::asPlayed ? b.order < a.order : (b.note < a.note || (b.note == a.note && b.order < a.order));
                if (!swap) break;
                std::swap(a, b);
            }
        const int span = std::clamp(octaves, 1, maxOctaves);
        const int total = n * span;
        auto noteAt = [&](int index, int& source, float& velocity) {
            const auto& k = keys[static_cast<std::size_t>(index % n)];
            source = k.source; velocity = k.velocity;
            return k.note + 12 * (index / n);
        };
        int index = 0;
        switch (order) {
        case Order::down: index = total - 1 - position % total; break;
        case Order::upDown: {
            const int cycle = total > 1 ? 2 * total - 2 : 1;   // the top and bottom are not played twice
            const int p = position % cycle;
            index = p < total ? p : cycle - p;
            break;
        }
        case Order::random:
            walk ^= walk << 13; walk ^= walk >> 17; walk ^= walk << 5;
            index = static_cast<int>(walk % static_cast<std::uint32_t>(total));
            break;
        default: index = position % total; break;
        }
        ++position;
        int source = 0; float velocity = 0.0f;
        int note = noteAt(index, source, velocity);
        while (note > 127) note -= 12;   // octaves past the top of the keyboard fold back down
        // Re-evaluate the Song chord at every strike, so a held key follows a changing progression.
        note = music::nearestIn(note, pitchMask);
        stopSounding(emit);
        emit(note, velocity, source);
        sounding = {true, note, source, line + step * gate};
        return 1;
    }

private:
    struct Held { bool active{}; std::int16_t note{}, source{}; float velocity{}; std::uint64_t order{}; };
    struct Sounding { bool active{}; int note{}, source{}; double off{}; };
    template <class Emit> void stopSounding(Emit& emit) noexcept {
        if (sounding.active) emit(sounding.note, 0.0f, sounding.source);
        sounding = {};
    }
    std::array<Held, maxHeld> held{};
    Sounding sounding{};
    std::uint64_t pressCount{};
    int position{};
    std::uint32_t walk{0x9E3779B9u};
};

} // namespace alien

#pragma once
#include "ChordFit.h"
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

// REQ-41: parts follow the chord track. A following track remembers the chords its part was written against. While the
// Song plays, each note moves from the chord written at that place to the chord there now. The notes themselves are
// never changed, so turning the setting off gives the written part back.
//
// A note keeps its place in the chord (root, third, fifth, ...). Other notes move as far as the root does. Where either
// list has no chord, or the chord is unchanged, the note is played as written.
namespace alien::chord_follow {
// The chords a part was written against, in Song order. Shared with playback and never edited.
using Written = std::shared_ptr<const std::vector<timeline::SongChord>>;

// Real-time safe: no allocation.
inline const timeline::SongChord* chordAt(const std::vector<timeline::SongChord>& chords, std::int64_t tick) noexcept {
    for (const auto& chord : chords) {
        if (chord.start > tick) break;
        if (tick < chord.end) return &chord;
    }
    return nullptr;
}

// Which member of the chord an interval above the root is: 1, 3 (or a sus note), 5, 6, 7, 9, 11 or 13.
inline int degreeOf(int interval, ChordType quality) noexcept {
    if (interval == 0) return 1;
    if (interval <= 5) return 3;
    if (interval <= 8) return 5;
    if (interval == 9) return quality == ChordType::diminished7 ? 7 : 6;
    if (interval <= 11) return 7;
    if (interval <= 15) return 9;
    if (interval <= 18) return 11;
    return 13;
}

// `pitch` with pitch class `pitchClass`, as near to it as an octave allows.
inline int nearestOfClass(int pitch, int pitchClass) noexcept {
    return pitch + ((pitchClass - pitch % 12 + 18) % 12) - 6;
}

// Where a note written over `written` is played over `now`. Real-time safe.
inline int followPitch(int pitch, const timeline::SongChord& written, const timeline::SongChord& now) noexcept {
    if (written.root == now.root && written.quality == now.quality && written.shape.bass == now.shape.bass) return pitch;
    const int shift = ((now.root - written.root + 18) % 12) - 6;   // the short way round: -6 to 5
    const int moved = pitch + shift;
    int result = moved;
    const int pitchClass = pitch % 12;
    if (written.shape.bass >= 0 && pitchClass == written.shape.bass) {   // the written bass note plays the new one
        result = nearestOfClass(moved, now.shape.bass >= 0 ? now.shape.bass : now.root);
    } else {
        const auto from = chordIntervals(written.quality);
        for (std::size_t i = 0; i < from.count; ++i) {
            if ((written.root + from.values[i]) % 12 != pitchClass) continue;
            const int degree = degreeOf(from.values[i], written.quality);
            const auto to = chordIntervals(now.quality);
            std::size_t found = to.count;
            for (std::size_t j = 0; j < to.count; ++j)
                if (degreeOf(to.values[j], now.quality) == degree) { found = j; break; }
            // A chord without that member (a seventh over a triad) gives the closest tone it has.
            result = found < to.count ? nearestOfClass(moved, (now.root + to.values[found]) % 12) : chord_fit::nearestTone(moved, now);
            break;
        }
    }
    while (result < 0) result += 12;
    while (result > 127) result -= 12;
    return result;
}

// Audio thread. Which pitch each written note of one track is sounding, so its note-off finds it after the chords have
// changed. Fixed size: nothing is allocated.
class Sounding {
public:
    static constexpr int channels = 17;   // 0 (no channel of its own) and MIDI 1 to 16

    void clear() noexcept { *this = {}; }
    // Records a note-on and returns the pitch to play. A written note already sounding keeps the pitch it has.
    int press(int channel, int written, int pitch) noexcept {
        if (!inRange(channel, written) || pitch < 0 || pitch > 127) return pitch;
        auto& note = notes[static_cast<std::size_t>(channel)][static_cast<std::size_t>(written)];
        if (note.depth == 0) note.pitch = static_cast<std::uint8_t>(pitch);
        ++note.depth;
        ++held[note.pitch];
        return note.pitch;
    }
    struct Release { int pitch; bool last; };   // last: no other written note still holds that pitch
    Release release(int channel, int written) noexcept {
        if (!inRange(channel, written)) return {written, true};
        auto& note = notes[static_cast<std::size_t>(channel)][static_cast<std::size_t>(written)];
        if (note.depth == 0) return {written, true};
        --note.depth;
        auto& count = held[note.pitch];
        if (count > 0) --count;
        return {note.pitch, count == 0};
    }

private:
    struct Note { std::uint8_t pitch{}; std::uint8_t depth{}; };
    static bool inRange(int channel, int pitch) noexcept { return channel >= 0 && channel < channels && pitch >= 0 && pitch < 128; }
    std::array<std::array<Note, 128>, channels> notes{};
    std::array<std::uint16_t, 128> held{};
};
} // namespace alien::chord_follow

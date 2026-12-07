#pragma once
#include "Timeline.h"
#include <array>

// Fit notes to the Song's chords (T2-04, CHORD-01): each note of a Song MIDI clip moves to the nearest tone of the
// chord sounding where this placement plays it, so a part written against one progression follows the chord track.
// Notes where the chord track has no chord keep their pitch. A note's position is read through the placement's
// offset and loop (Timeline::chordForPlacementCursor), so a looped or trimmed placement uses the chords it is heard
// under; a clip that other placements also play changes for them too. Notes the fit lands on the same pitch at the
// same start are one note, the longer kept (notes already doubled before the fit stay as they were). The result goes
// through SetPlacementClipNotes: no new command.
namespace alien::chord_fit {
// Pitch classes of the chord's tones.
inline std::array<bool, 12> tones(const timeline::SongChord& chord) {
    std::array<bool, 12> classes{};
    ChordStampSettings settings;
    settings.root = 60 + chord.root;
    settings.type = chord.quality;
    const auto pitches = chordPitches(settings);
    for (std::size_t i = 0; i < pitches.count; ++i) classes[static_cast<std::size_t>(pitches.values[i] % 12)] = true;
    return classes;
}
// The nearest chord tone to `pitch`, down on a tie, kept within MIDI's range.
inline int nearestTone(int pitch, const timeline::SongChord& chord) {
    const auto classes = tones(chord);
    const auto isTone = [&](int p) { return p >= 0 && p <= 127 && classes[static_cast<std::size_t>(p % 12)]; };
    for (int distance = 0; distance < 12; ++distance) {
        if (isTone(pitch - distance)) return pitch - distance;
        if (isTone(pitch + distance)) return pitch + distance;
    }
    return pitch;
}

struct Fit {
    PianoRollPattern notes;
    int underChords{};   // notes the chord track has a chord for
    int moved{};         // of those, notes whose pitch changed
    int merged{};        // notes dropped because the fit put them on another note
    bool changes() const noexcept { return moved > 0 || merged > 0; }
};
// The clip's notes fitted to the chords placement `region` (which plays `clip`) is heard under.
inline Fit fit(const timeline::Timeline& song, const timeline::Region& region, const PianoRollPattern& clip) {
    Fit result;
    result.notes = clip;
    const auto loop = static_cast<std::int64_t>(clip.loopSteps) * PianoRollPattern::ticksPerStep;
    std::array<bool, PianoRollPattern::maxNotes> changed{};
    for (std::size_t i = 0; i < result.notes.notes.size(); ++i) {
        auto& note = result.notes.notes[i];
        const auto* chord = song.chordForPlacementCursor(region.id, region.clip, PianoRollPattern::toTicks(note.startStep), loop);
        if (chord == nullptr) continue;
        ++result.underChords;
        const int pitch = nearestTone(note.pitch, *chord);
        if (pitch != note.pitch) { note.pitch = pitch; changed[i] = true; ++result.moved; }
    }
    // A moved note that lands on another at the same start becomes one note with the longer length. Notes that were
    // already doubled before the fit are left as they were.
    for (std::size_t i = 0; i < result.notes.notes.size(); ++i)
        for (std::size_t j = result.notes.notes.size(); j-- > i + 1;) {
            const auto& a = result.notes.notes[i];
            const auto& b = result.notes.notes[j];
            if ((!changed[i] && !changed[j]) || a.pitch != b.pitch
                || PianoRollPattern::toTicks(a.startStep) != PianoRollPattern::toTicks(b.startStep)) continue;
            if (b.lengthSteps > a.lengthSteps) result.notes.notes[i].lengthSteps = b.lengthSteps;
            result.notes.erase(b.id);
            for (std::size_t k = j + 1; k <= result.notes.notes.size(); ++k) changed[k - 1] = changed[k];
            ++result.merged;
        }
    return result;
}
} // namespace alien::chord_fit

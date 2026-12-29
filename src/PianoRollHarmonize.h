#pragma once
// REQ-45: chords for a melody. The selected notes are read bar by bar (16 steps), the chord assistant's plain ("Safe")
// row is worked out for them in the project's key, and each bar that has melody gets its chord below the lowest
// selected note. One pattern change; notes already there are kept.
#include "ChordIdeas.h"
#include "PianoRollProgression.h"
#include <algorithm>
#include <vector>

namespace alien {

inline ChordStampResult harmonizeSelection(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                           const ProjectMusicalScale& scale, float velocity = 0.6f) {
    constexpr double barSteps = 16.0;
    std::vector<std::uint16_t> melody;
    int first = -1, lowest = 128;
    for (const auto& note : pattern.notes) {
        if (!selection.contains(note.id)) continue;
        const int from = static_cast<int>(note.startStep / barSteps);
        const double end = std::min(note.startStep + note.lengthSteps, static_cast<double>(pattern.loopSteps));
        const int to = std::max(from, static_cast<int>((end - PianoRollPattern::minLength) / barSteps));
        if (first < 0) first = 0;
        if (to >= static_cast<int>(melody.size())) melody.resize(static_cast<std::size_t>(to) + 1, 0);
        for (int bar = from; bar <= to; ++bar)
            melody[static_cast<std::size_t>(bar)] |= static_cast<std::uint16_t>(1u << (note.pitch % 12));
        lowest = std::min(lowest, note.pitch);
    }
    if (first < 0 || melody.size() > static_cast<std::size_t>(music::maxIdeaBars)) return {};
    while (first < static_cast<int>(melody.size()) && melody[static_cast<std::size_t>(first)] == 0) ++first;
    if (first == static_cast<int>(melody.size())) return {};
    music::IdeaRequest request;
    request.song.scale = scale;
    request.song.melody.assign(melody.begin() + first, melody.end());
    request.bars = static_cast<int>(request.song.melody.size());
    std::vector<ClipChord> chords;
    for (const auto& idea : music::chordIdea(request, music::IdeaKind::safe)) {
        const auto index = static_cast<std::size_t>(idea.bar - 1);
        if (index >= request.song.melody.size() || request.song.melody[index] == 0) continue;
        const double start = (first + static_cast<int>(index)) * barSteps;
        chords.push_back({start, std::min(barSteps, pattern.loopSteps - start), idea.root, idea.quality});
    }
    return insertClipChords(pattern, chords, std::max(24, lowest - 24), velocity);
}
}

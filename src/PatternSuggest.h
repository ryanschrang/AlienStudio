#pragma once
// INTEL-01: which of the Piano Roll's generators fits the clip being edited, from what the project already says (the
// scale, the Song chords over the clip) and what the clip already holds. Each suggestion names a tool and the settings
// to open it with; nothing is written until the user applies it.
#include "PianoRollBassLine.h"
#include "PianoRollScale.h"
#include <bit>
#include <string>
#include <vector>

namespace alien::music {

enum class PatternKind { chords, bassLine, progression, seedMelody, euclidean };

struct PatternSuggestion {
    PatternKind kind{};
    std::string title, reason;
    BassStyle bass{BassStyle::quarterNotes};
    int hits{}, rotation{};   // a Euclidean rhythm over 16 steps
};

struct PatternContext {
    ProjectMusicalScale scale;
    int loopSteps{16};
    bool chordsOverClip{};
};

inline std::vector<PatternSuggestion> suggestPatterns(const PatternContext& context, const PianoRollPattern& pattern) {
    std::vector<PatternSuggestion> list;
    const bool empty = pattern.notes.size() == 0;
    bool anyLow = false, allLow = !empty, anyChordal = false;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) {
        const auto& note = pattern.notes[i];
        anyLow |= note.pitch < 52;
        allLow &= note.pitch < 52;
        for (std::size_t j = i + 1; j < pattern.notes.size(); ++j)
            anyChordal |= std::abs(pattern.notes[j].startStep - note.startStep) < 0.01 && pattern.notes[j].pitch != note.pitch;
    }
    const bool keyed = context.scale.defined && context.scale.valid() && std::popcount(scaleMask(context.scale.type)) == 7;

    if (context.chordsOverClip && !anyChordal)
        list.push_back({PatternKind::chords, "Play the Song chords", "The chord track has chords over this clip and it holds none yet."});
    if (context.chordsOverClip && !allLow && !anyLow) {
        list.push_back({PatternKind::bassLine, "Bass line: quarter notes", "Roots from the chord track; nothing in the clip is in the bass register.",
                        BassStyle::quarterNotes});
        list.push_back({PatternKind::bassLine, "Bass line: root and fifth", "A moving bass from the same chords.", BassStyle::rootAndFifth});
    }
    if (!context.chordsOverClip && keyed && !anyChordal && context.loopSteps >= 4)
        list.push_back({PatternKind::progression, "Chord progression in the project key", "A key is set and there are no chords over this clip."});
    if ((context.chordsOverClip || keyed) && !anyChordal)
        list.push_back({PatternKind::seedMelody, "Melody over the harmony",
                        context.chordsOverClip ? "Notes picked from the chord under each step." : "Notes picked from the project scale."});
    // Rhythms need no harmony at all.
    list.push_back({PatternKind::euclidean, "Euclidean rhythm: 3 over 8", "An uneven pulse that fits most styles.", BassStyle::quarterNotes, 6, 0});
    list.push_back({PatternKind::euclidean, "Euclidean rhythm: 5 over 16", "A sparse syncopated line.", BassStyle::quarterNotes, 5, 0});
    return list;
}

} // namespace alien::music

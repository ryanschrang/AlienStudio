// REQ-45: chords under a selected melody.
#include "PianoRollHarmonize.h"
#include <cstdio>

using namespace alien;

static int failures = 0;
static void require(bool ok, const char* what) { if (!ok) { std::printf("FAIL: %s\n", what); ++failures; } }

int main() {
    ProjectMusicalScale c;
    c.defined = true; c.rootPitchClass = 0; c.type = ScaleType::major;
    PianoRollPattern pattern;
    PianoRollSelection selected;
    for (const int pitch : {72, 76, 79}) selected.add(pattern.add(pitch, (pitch - 72) / 2.0, 1.0, 0.8f));   // bar 1: C E G
    for (const int pitch : {74, 77, 81}) selected.add(pattern.add(pitch, 16.0 + (pitch - 74) / 2.0, 1.0, 0.8f));   // bar 2: D F A
    const auto before = pattern.notes.size();
    const auto result = harmonizeSelection(pattern, selected, c);
    require(result.changed(), "chords are written");
    require(pattern.notes.size() == before + result.selection.count && result.selection.count >= 6, "the melody is kept");
    bool below = true, atBars = true;
    for (const auto& note : pattern.notes) {
        if (!result.selection.contains(note.id)) continue;
        below = below && note.pitch < 72;
        atBars = atBars && (note.startStep == 0.0 || note.startStep == 16.0) && note.lengthSteps == 16.0;
    }
    require(below, "under the melody");
    require(atBars, "one chord a bar");
    PianoRollSelection none;
    require(!harmonizeSelection(pattern, none, c).changed(), "nothing selected, nothing written");
    if (failures == 0) std::printf("PianoRollHarmonizeTests passed\n");
    return failures == 0 ? 0 : 1;
}

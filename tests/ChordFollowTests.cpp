#include "ChordFollow.h"
#include <cstdio>

// REQ-41: where a written note goes when its chord changes, and the note-off bookkeeping playback needs.
namespace {
using alien::ChordType;
using alien::timeline::SongChord;
int failures = 0;
void check(bool ok, const char* message) {
    if (ok) return;
    ++failures;
    std::printf("FAIL: %s\n", message);
}
SongChord chord(int root, ChordType quality, int bass = -1, std::int64_t start = 0, std::int64_t end = 100) {
    SongChord c{1, start, end, root, quality, {}};
    c.shape.bass = bass;
    return c;
}
} // namespace

int main() {
    using alien::chord_follow::followPitch;
    const auto c = chord(0, ChordType::major);

    check(followPitch(60, c, c) == 60 && followPitch(61, c, c) == 61, "an unchanged chord leaves every note as written");
    const auto g = chord(7, ChordType::major);
    check(followPitch(60, c, g) == 55 && followPitch(64, c, g) == 59 && followPitch(67, c, g) == 62, "C to G moves root, third and fifth down to G, B and D");
    const auto am = chord(9, ChordType::minor);
    check(followPitch(60, c, am) == 57 && followPitch(64, c, am) == 60 && followPitch(67, c, am) == 64, "C to Am keeps each note's place in the chord");
    const auto cm = chord(0, ChordType::minor);
    check(followPitch(64, c, cm) == 63 && followPitch(60, c, cm) == 60 && followPitch(62, c, cm) == 62, "a change of quality moves only what changes");
    check(followPitch(62, c, g) == 57, "a passing note moves as far as the root does");

    const auto c7 = chord(0, ChordType::dominant7);
    check(followPitch(70, c7, c) == 72 || followPitch(70, c7, c) == 67, "a seventh over a triad lands on a chord tone");
    check(followPitch(70, c7, chord(0, ChordType::major7)) == 71, "a seventh follows the new seventh");
    check(followPitch(74, chord(0, ChordType::major9), chord(0, ChordType::dominant7flat9)) == 73, "a ninth follows the new ninth");
    check(followPitch(67, chord(0, ChordType::dominant11), chord(5, ChordType::dominant11)) == 72, "a chord with no third still keeps its fifth");

    const auto cOverE = chord(0, ChordType::major, 4);
    check(followPitch(40, cOverE, g) == 31, "the written slash bass plays the new root");
    check(followPitch(36, c, chord(0, ChordType::major, 4)) == 36, "a new slash bass does not move the written root");
    check(followPitch(40, cOverE, chord(7, ChordType::major, 11)) == 35, "a slash bass follows the new slash bass");

    check(followPitch(127, c, chord(6, ChordType::major)) <= 127 && followPitch(0, c, g) >= 0, "results stay in MIDI range");

    {
        const std::vector<SongChord> chords{chord(0, ChordType::major, -1, 0, 100), chord(7, ChordType::major, -1, 200, 300)};
        using alien::chord_follow::chordAt;
        check(chordAt(chords, 0) == &chords[0] && chordAt(chords, 99) == &chords[0] && chordAt(chords, 100) == nullptr
                  && chordAt(chords, 250) == &chords[1] && chordAt(chords, 300) == nullptr,
              "the chord at a tick, and none in a gap");
    }
    {
        alien::chord_follow::Sounding s;
        check(s.press(0, 60, 55) == 55, "a press plays the mapped pitch");
        const auto off = s.release(0, 60);
        check(off.pitch == 55 && off.last, "its release finds that pitch");
        check(s.press(0, 60, 55) == 55 && s.press(0, 64, 55) == 55, "two written notes may meet on one pitch");
        check(!s.release(0, 60).last, "the first release keeps the pitch sounding");
        const auto second = s.release(0, 64);
        check(second.pitch == 55 && second.last, "the last release ends it");
        s.press(2, 60, 62);
        check(s.press(2, 60, 63) == 62, "a written note already sounding keeps its pitch");
        check(s.release(2, 60).pitch == 62 && s.release(2, 60).pitch == 62, "and both releases find it");
        const auto unknown = s.release(0, 70);
        check(unknown.pitch == 70 && unknown.last, "a release with no press passes through");
        s.press(0, 60, 55);
        s.clear();
        check(s.release(0, 60).pitch == 60, "clear forgets everything");
    }

    if (failures == 0) std::printf("ChordFollowTests passed\n");
    return failures == 0 ? 0 : 1;
}

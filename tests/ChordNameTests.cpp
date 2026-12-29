// REQ-46: chord names and Roman numerals for played or selected notes.
#include "ChordName.h"
#include <cstdio>
#include <initializer_list>
#include <string>

using namespace alien;
using namespace alien::music;

static int failures = 0;
static void expect(std::initializer_list<int> pitches, const ProjectMusicalScale& scale, const std::string& wanted) {
    ChordNotes notes;
    for (const int p : pitches) notes.add(p);
    const auto got = notes.reading(scale);
    if (got != wanted) { std::printf("FAIL: wanted '%s', got '%s'\n", wanted.c_str(), got.c_str()); ++failures; }
}

int main() {
    ProjectMusicalScale none;
    ProjectMusicalScale major;
    major.defined = true; major.rootPitchClass = 0; major.type = ScaleType::major;
    expect({60, 64, 67}, major, "C (I)");
    expect({64, 67, 72}, major, "C/E (I)");
    expect({62, 65, 69}, major, "Dm (ii)");
    expect({55, 59, 62, 65}, major, "G7 (V7)");
    expect({60, 64, 67, 69}, major, "C6 (I)");
    expect({57, 60, 64, 67}, major, "Am7 (vi7)");
    expect({64, 67, 69, 72}, major, "Am7/E (vi7)");
    expect({60, 64, 67, 72, 76}, none, "C");
    expect({62, 66, 69}, major, "D");           // outside the key: no numeral
    expect({60, 67}, major, "");                // two notes are not a chord
    expect({60, 61, 62}, major, "");            // no type the app knows
    expect({}, major, "");
    if (failures == 0) std::printf("ChordNameTests passed\n");
    return failures == 0 ? 0 : 1;
}

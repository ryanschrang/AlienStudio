// MIDI-09: project tunings, the Scala parser and the built-in synth's pitch. No JUCE: runs in a moment.
#include "Tuning.h"
#include "SynthEngine.h"
#include <cmath>
#include <cstdio>
#include <string>

using namespace alien;

static int failures = 0;
static void check(bool ok, const std::string& message) {
    if (!ok) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message.c_str()); }
}
static void near(double actual, double expected, double tolerance, const std::string& message) {
    if (!(std::abs(actual - expected) <= tolerance)) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s (got %.6f, expected %.6f +/- %.6f)\n", message.c_str(), actual, expected, tolerance);
    }
}

static void frequencies() {
    const ProjectTuning standard;
    check(standard.standard() && standard.valid(), "the default tuning is the standard one");
    near(standard.frequency(69), 440.0, 1e-9, "A4 is 440 Hz");
    near(standard.frequency(60), ProjectTuning::rootHz, 1e-9, "middle C is 261.63 Hz");
    near(standard.frequency(81), 880.0, 1e-9, "an octave above A is 880 Hz");
    const auto edo19 = tuning::equalDivisions(19, "19");
    check(edo19.valid() && edo19.cents.size() == 19u, "19-tone equal has 19 degrees");
    near(edo19.frequency(60), ProjectTuning::rootHz, 1e-9, "middle C keeps its pitch");
    near(edo19.frequency(79), 2 * ProjectTuning::rootHz, 1e-9, "19 keys up is an octave");
    near(edo19.frequency(41), ProjectTuning::rootHz / 2, 1e-9, "19 keys down is an octave");
    near(edo19.frequency(61), ProjectTuning::rootHz * std::exp2(1.0 / 19), 1e-9, "one key up is one 19th of an octave");
    near(edo19.frequency(59), ProjectTuning::rootHz * std::exp2(-1.0 / 19), 1e-9, "one key down too");
    const auto& builtIns = tuning::builtIns();
    check(!builtIns.empty(), "there are built-in tunings");
    for (const auto& t : builtIns) check(t.valid() && !t.standard() && !t.name.empty(), "built-in tuning " + t.name + " is valid");
    const auto& just = builtIns.front();
    near(just.frequency(67), ProjectTuning::rootHz * 1.5, 1e-9, "just G is a pure fifth above C");
    near(just.frequency(64), ProjectTuning::rootHz * 1.25, 1e-9, "just E is a pure major third");
    near(just.frequency(72), ProjectTuning::rootHz * 2, 1e-9, "and it repeats at the octave");
    near(just.frequency(55), ProjectTuning::rootHz * 0.75, 1e-9, "a fifth below middle C's octave");
    for (int n = 0; n < 127; ++n) check(just.frequency(n + 1) > just.frequency(n), "pitches rise with the keys");
    ProjectTuning bad; bad.name = "bad"; bad.cents = {100, 100, 1200};
    check(!bad.valid(), "degrees must rise");
    bad.cents = {-5, 1200}; check(!bad.valid(), "the first degree is above the root");
    bad.cents = {100, 9700}; check(!bad.valid(), "a period is at most eight octaves");
    bad.cents.assign(129, 0); for (int i = 0; i < 129; ++i) bad.cents[static_cast<std::size_t>(i)] = i + 1; check(!bad.valid(), "at most 128 degrees");
    ProjectTuning named; named.name = "x"; check(!named.valid(), "the standard tuning has no name");
}

static void scala() {
    const std::string text =
        "! meantone.scl\r\n"
        "!\r\n"
        "Quarter-comma meantone (test)\r\n"
        " 4\r\n"
        "!\r\n"
        " 76.04900  first\r\n"
        " 5/4\r\n"
        "  3/2 the fifth\r\n"
        " 2\r\n";
    ProjectTuning t; std::string error;
    check(tuning::parseScala(text, t, error), "a Scala file with comments, cents, ratios and a whole number parses: " + error);
    check(t.name == "Quarter-comma meantone (test)" && t.cents.size() == 4u, "it keeps the description and four degrees");
    near(t.cents[0], 76.049, 1e-9, "cents are read as written");
    near(t.cents[1], 1200 * std::log2(1.25), 1e-9, "ratios become cents");
    near(t.cents[3], 1200.0, 1e-9, "2 is the octave");
    near(t.frequency(64), ProjectTuning::rootHz * 2, 1e-9, "four keys up is the period");
    auto refuses = [](const std::string& file, const std::string& why) {
        ProjectTuning out; out.name = "kept"; std::string error;
        check(!tuning::parseScala(file, out, error) && !error.empty() && out.name == "kept", "refused: " + why);
    };
    refuses("", "an empty file");
    refuses("name\n", "no count");
    refuses("name\n3\n100.0\n200.0\n", "fewer degrees than counted");
    refuses("name\n2\n200.0\n100.0\n", "degrees that fall");
    refuses("name\n1\nabc\n", "a pitch that is not a number");
    refuses("name\n1\n-3/2\n", "a negative ratio");
    refuses("name\n0\n", "no degrees");
    refuses("name\n200\n", "too many degrees");
    refuses("name\nx\n", "a count that is not a number");
    refuses("name\n1\n10000.0\n", "a period past eight octaves");
    check(tuning::parseScala("\n1\n1200.0\n", t, error) && t.name == "Scala tuning", "a blank description gets a name");
}

// MIDI-09 part 3: Scala keyboard mappings move the first degree and the reference pitch, and can lay a scale on
// some keys only.
static void mappings() {
    check(KeyboardMapping{}.isDefault() && ProjectTuning{}.mapping.isDefault(), "a tuning starts with the default mapping");
    auto twelve = tuning::equalDivisions(12, "12");
    twelve.mapping.reference = 69; twelve.mapping.referenceHz = 432.0; twelve.mapping.name = "A432";
    check(twelve.valid(), "a linear mapping with A = 432 Hz is valid");
    near(twelve.frequency(69), 432.0, 1e-9, "the reference key plays the reference frequency");
    near(twelve.frequency(81), 864.0, 1e-9, "an octave above it doubles");
    near(twelve.frequency(60), 432.0 * std::exp2(-9.0 / 12), 1e-9, "middle C follows from A");
    auto moved = tuning::equalDivisions(19, "19");
    moved.mapping.middle = 62; moved.mapping.reference = 62; moved.mapping.referenceHz = 300.0;
    near(moved.frequency(62), 300.0, 1e-9, "the middle note plays the first degree at the reference pitch");
    near(moved.frequency(81), 600.0, 1e-9, "and 19 keys up is its octave");
    near(moved.frequency(61), 300.0 * std::exp2(-1.0 / 19), 1e-9, "one key below is one degree below");
    // A seven-note just major scale on the white keys only, an octave every 12 keys.
    auto white = tuning::fromRatios({{9, 8}, {5, 4}, {4, 3}, {3, 2}, {5, 3}, {15, 8}, {2, 1}}, "Just major");
    white.mapping = {"white keys", 12, 0, 127, 60, 60, ProjectTuning::rootHz, 7, {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6}};
    check(white.valid(), "a white-key mapping is valid: " + std::string(white.problem()));
    near(white.frequency(60), ProjectTuning::rootHz, 1e-9, "C plays the first degree");
    near(white.frequency(62), ProjectTuning::rootHz * 9 / 8, 1e-9, "D plays the second");
    near(white.frequency(65), ProjectTuning::rootHz * 4 / 3, 1e-9, "F plays the fourth");
    near(white.frequency(71), ProjectTuning::rootHz * 15 / 8, 1e-9, "B plays the seventh");
    near(white.frequency(74), ProjectTuning::rootHz * 9 / 4, 1e-9, "the next D is an octave (seven degrees) up");
    near(white.frequency(57), ProjectTuning::rootHz * 5 / 6, 1e-9, "A below middle C is the sixth an octave down");
    check(white.frequency(61) == 0.0 && white.frequency(70) == 0.0 && white.frequency(49) == 0.0, "black keys play nothing");
    auto ranged = twelve; ranged.mapping.first = 48; ranged.mapping.last = 84;
    check(ranged.frequency(47) == 0.0 && ranged.frequency(85) == 0.0 && ranged.frequency(48) > 0.0 && ranged.frequency(84) > 0.0,
          "keys outside the first and last play nothing");
    auto bad = white; bad.mapping.reference = 61;
    check(!bad.valid() && std::string(bad.problem()).find("reference") != std::string::npos, "a silent reference key is refused, saying why");
    bad = white; bad.mapping.keys[0] = -2; check(!bad.valid(), "a degree below -1 is refused");
    bad = white; bad.mapping.referenceHz = 0.5; check(!bad.valid(), "a reference under 1 Hz is refused");
    bad = white; bad.mapping.first = 90; bad.mapping.last = 80; check(!bad.valid(), "the first key cannot be above the last");
    bad = white; bad.mapping.size = 2; check(!bad.valid(), "more keys than the map size are refused");
    ProjectTuning noScale; noScale.mapping = white.mapping;
    check(!noScale.valid() && noScale.frequency(69) == 440.0, "a mapping needs a tuning; without one the standard pitches play");

    const std::string text =
        "! white.kbm\r\n"
        "! Size of map:\r\n"
        "12\r\n0\r\n127\r\n60\r\n69   ! A is the reference\r\n440.0\r\n7\r\n"
        "! Mapping.\r\n"
        "0\r\nx\r\n1\r\nx\r\n2\r\n3\r\nx\r\n4\r\nx\r\n5\r\nx\r\n";   // the last key left out: silent
    KeyboardMapping m; std::string error;
    check(tuning::parseKeyboardMapping(text, m, error), "a .kbm file with comments and x parses: " + error);
    check(m.size == 12 && m.first == 0 && m.last == 127 && m.middle == 60 && m.reference == 69 && m.referenceHz == 440.0 && m.octaveDegree == 7
          && m.keys.size() == 11u && m.keys[1] == -1 && m.keys[9] == 5, "its settings and keys are read, x as -1");
    white.mapping = m;
    check(white.valid(), "it fits the seven-note scale");
    near(white.frequency(69), 440.0, 1e-9, "A plays 440 Hz");
    near(white.frequency(60), 440.0 * 3 / 5, 1e-9, "and C a just major sixth below it");
    check(white.frequency(71) == 0.0, "a key left out at the end plays nothing");
    check(tuning::parseKeyboardMapping("0\n0\n127\n60\n69\n432\n0\n", m, error) && m.size == 0 && m.keys.empty() && m.referenceHz == 432.0,
          "a linear mapping has no keys");
    auto refuses = [](const std::string& file, const std::string& why) {
        KeyboardMapping out; out.name = "kept"; std::string error;
        check(!tuning::parseKeyboardMapping(file, out, error) && !error.empty() && out.name == "kept", "mapping refused: " + why);
    };
    refuses("", "an empty file");
    refuses("12\n0\n127\n60\n69\n440\n", "a missing octave degree");
    refuses("twelve\n0\n127\n60\n69\n440\n12\n", "a size that is not a number");
    refuses("12\n0\n127\n60\n69\nfast\n12\n", "a frequency that is not a number");
    refuses("200\n0\n127\n60\n69\n440\n12\n", "too large a map");
    refuses("2\n0\n127\n60\n69\n440\n12\n0\ny\n", "a key that is not a degree or x");
}

// The built-in synth plays the table's pitch: count a sine voice's rising zero crossings over one second.
static int cyclesPerSecond(const TuningTable* table, int note) {
    SynthEngine synth; synth.prepare(48000); synth.setPatch(presets[3]);   // Sub Bass: a sine that holds
    synth.setTuning(table);
    synth.noteOn(note, 1.0f);
    for (int i = 0; i < 4800; ++i) synth.nextSample();                 // past the attack
    int crossings = 0; float previous = synth.nextSample();
    for (int i = 0; i < 48000; ++i) { const float x = synth.nextSample(); if (previous < 0 && x >= 0) ++crossings; previous = x; }
    return crossings;
}
static void synthPitch() {
    check(std::abs(cyclesPerSecond(nullptr, 69) - 440) <= 1, "with no table the synth plays A at 440 Hz");
    TuningTable table;
    check(std::abs(cyclesPerSecond(&table, 69) - 440) <= 1, "a fresh table is the standard tuning");
    const auto edo19 = tuning::equalDivisions(19, "19");
    table.set(edo19);
    near(table.frequency(69), edo19.frequency(69), 1e-9, "the table holds the tuning's pitches");
    const int expected = static_cast<int>(std::lround(edo19.frequency(69)));
    check(std::abs(cyclesPerSecond(&table, 69) - expected) <= 1, "in 19-tone equal the A key plays " + std::to_string(expected) + " Hz ("
          + std::to_string(cyclesPerSecond(&table, 69)) + ")");
    table.set(ProjectTuning{});
    check(std::abs(cyclesPerSecond(&table, 69) - 440) <= 1, "and back to 440 Hz");
    auto a432 = tuning::equalDivisions(12, "12"); a432.mapping.reference = 69; a432.mapping.referenceHz = 432.0; a432.mapping.name = "A432";
    table.set(a432);
    check(std::abs(cyclesPerSecond(&table, 69) - 432) <= 1, "with an A = 432 Hz mapping the synth plays A at 432 Hz");
    auto white = tuning::fromRatios({{9, 8}, {5, 4}, {4, 3}, {3, 2}, {5, 3}, {15, 8}, {2, 1}}, "Just major");
    white.mapping = {"white keys", 12, 0, 127, 60, 60, ProjectTuning::rootHz, 7, {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6}};
    table.set(white);
    SynthEngine synth; synth.prepare(48000); synth.setPatch(presets[3]); synth.setTuning(&table);
    synth.noteOn(61, 1.0f);
    check(synth.silent(), "a key the mapping leaves silent starts no voice");
    synth.noteOn(62, 1.0f);
    check(!synth.silent(), "a mapped key plays");
}

int main() {
    frequencies();
    scala();
    mappings();
    synthPitch();
    if (failures == 0) std::puts("PASS: tunings");
    return failures == 0 ? 0 : 1;
}

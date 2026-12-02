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
}

int main() {
    frequencies();
    scala();
    synthPitch();
    if (failures == 0) std::puts("PASS: tunings");
    return failures == 0 ? 0 : 1;
}

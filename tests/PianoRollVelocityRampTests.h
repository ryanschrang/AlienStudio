#pragma once
// MIDI-05 Velocity ramp: selected notes' velocities move in a straight line from the first selected start to the last.
static void velocityRampTests() {
    using namespace alien;
    const auto level = [](const PianoRollPattern& p, std::uint32_t id) { return static_cast<int>(std::lround(p.find(id)->velocity * 127.0f)); };
    PianoRollPattern pattern;
    const auto a = pattern.add(60, 0, 4), b = pattern.add(62, 4, 4), c = pattern.add(64, 8, 4), d = pattern.add(65, 12, 4),
               chord = pattern.add(67, 4, 2), lone = pattern.add(48, 6, 1, 0.5f);
    PianoRollSelection selection;
    for (const auto id : {a, b, c, d, chord}) selection.add(id);
    auto edited = pattern;
    auto result = processVelocityRamp(edited, selection, {40, 120});
    require(result.changed() && result.selection.count == 5, "the ramp changes the notes and keeps them selected");
    require(level(edited, a) == 40 && level(edited, b) == 67 && level(edited, c) == 93 && level(edited, d) == 120,
            "velocities rise in a straight line from From at the first start to To at the last");
    require(level(edited, chord) == level(edited, b), "notes sharing a start get the same velocity");
    require(edited.find(lone)->velocity == 0.5f, "unselected notes keep their velocity");
    require(edited.find(b)->startStep == 4 && edited.find(b)->lengthSteps == 4 && edited.find(b)->pitch == 62
            && edited.notes.size() == pattern.notes.size(), "timing, pitch and the note count are kept");
    // A falling ramp works the same way down.
    edited = pattern;
    require(processVelocityRamp(edited, selection, {127, 1}).changed() && level(edited, a) == 127 && level(edited, d) == 1
            && level(edited, c) == 43, "a falling ramp fades out");
    // Applying the same ramp twice changes nothing the second time.
    edited = pattern; processVelocityRamp(edited, selection, {40, 120});
    const auto once = edited;
    require(processVelocityRamp(edited, selection, {40, 120}).status == ProcessingStatus::unchanged
            && samePianoRollPattern(edited, once), "a repeated ramp is a no-op");
    // Refusals and no-ops change nothing.
    edited = pattern;
    PianoRollSelection together; together.add(b); together.add(chord);
    require(processVelocityRamp(edited, together, {40, 120}).status == ProcessingStatus::unchanged, "notes starting together have no ramp");
    require(processVelocityRamp(edited, PianoRollSelection{}, {40, 120}).status == ProcessingStatus::unchanged, "no selection changes nothing");
    require(processVelocityRamp(edited, selection, {0, 120}).status == ProcessingStatus::invalidInput
            && processVelocityRamp(edited, selection, {40, 128}).status == ProcessingStatus::invalidInput
            && samePianoRollPattern(edited, pattern), "velocities outside 1..127 are refused");
    std::cout << "PASS: velocity ramp" << std::endl;
}

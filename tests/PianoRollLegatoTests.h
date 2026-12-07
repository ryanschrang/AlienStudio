#pragma once
// MIDI-05 Legato: selected notes run on to the next selected start, less a gap.
static void legatoTests() {
    using namespace alien;
    PianoRollPattern pattern;
    const auto a = pattern.add(60, 0, 1), b = pattern.add(64, 0, 0.5), c = pattern.add(67, 4, 1),
               d = pattern.add(72, 6, 8), e = pattern.add(48, 2, 0.25), lone = pattern.add(50, 10, 1);
    PianoRollSelection selection;
    for (const auto id : {a, b, c, d, e}) selection.add(id);
    auto edited = pattern;
    auto result = processLegato(edited, selection);
    require(result.changed() && result.selection.count == 5, "legato changes the selection and keeps it selected");
    require(edited.find(a)->lengthSteps == 2 && edited.find(b)->lengthSteps == 2, "a chord runs on to the next selected start");
    require(edited.find(e)->lengthSteps == 2 && edited.find(c)->lengthSteps == 2, "each note ends where the next selected one starts");
    require(edited.find(d)->lengthSteps == 8, "notes at the last selected start keep their length");
    require(edited.find(lone)->lengthSteps == 1, "unselected notes are neither changed nor used as the next start");
    require(edited.find(a)->startStep == 0 && edited.find(c)->pitch == 67 && edited.notes.size() == pattern.notes.size(), "only lengths change");
    // A gap shortens each note before the next start; a gap as long as the distance leaves one tick.
    edited = pattern;
    require(processLegato(edited, selection, {0.5}).changed() && edited.find(a)->lengthSteps == 1.5
            && edited.find(c)->lengthSteps == 1.5, "a half-step gap ends each note half a step early");
    edited = pattern;
    require(processLegato(edited, selection, {4}).changed()
            && edited.find(a)->lengthSteps == PianoRollPattern::minLength, "a gap past the next start leaves the shortest note");
    // Overlapping notes are shortened to the next start too.
    PianoRollPattern overlap; const auto long1 = overlap.add(60, 0, 8), next = overlap.add(62, 3, 1);
    PianoRollSelection both; both.add(long1); both.add(next);
    require(processLegato(overlap, both).changed() && overlap.find(long1)->lengthSteps == 3, "an overlapping note is cut at the next start");
    require(processLegato(overlap, both).status == ProcessingStatus::unchanged, "legato twice changes nothing more");
    PianoRollSelection one; one.add(next);
    auto unchanged = overlap;
    require(processLegato(unchanged, one).status == ProcessingStatus::unchanged && samePianoRollPattern(unchanged, overlap),
            "one selected note has no next start and stays as it is");
    for (const double gap : {-0.25, 4.25, std::numeric_limits<double>::quiet_NaN()}) {
        auto refused = pattern;
        require(processLegato(refused, selection, {gap}).status == ProcessingStatus::invalidInput && samePianoRollPattern(refused, pattern),
                "a gap outside 0 to 4 steps is refused without changes");
    }
    std::cout << "PASS: legato" << std::endl;
}

#include "PianoRollProcessing.h"
#include "PianoRollGroove.h"
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>

using namespace alien;

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}
static bool near(double a, double b) { return std::abs(a - b) < 1.0e-8; }
static bool sameNote(const PianoRollNote& a, const PianoRollNote& b) {
    return a.id == b.id && a.pitch == b.pitch && a.startStep == b.startStep
        && a.lengthSteps == b.lengthSteps && a.velocity == b.velocity && a.probability == b.probability;
}

static void selectionTests() {
    PianoRollPattern pattern;
    const auto a = pattern.add(60, 0, 1), b = pattern.add(64, 0, 1);
    PianoRollSelection selection;
    require(selection.valid() && !selection.contains(0) && !selection.add(0), "selection rejects zero IDs");
    require(selection.add(a) && selection.add(a) && selection.count == 1, "selection does not duplicate IDs");
    require(selection.toggle(b) && selection.count == 2 && !selection.toggle(a) && selection.count == 1,
            "selection toggles stable IDs");
    selection.add(123456);
    selection.retain(pattern);
    require(selection.count == 1 && selection.contains(b), "stale selection IDs are pruned");
    selection.selectAll(pattern);
    require(selection.count == 2 && selection.contains(a) && selection.contains(b), "select all includes each note");
    pattern.erase(a); selection.retain(pattern);
    require(selection.count == 1 && selection.contains(b), "deletion cannot transfer selection to another index");
    selection.clear(); require(selection.count == 0 && selection.valid(), "selection clears");
    for (std::size_t i = 0; i < PianoRollPattern::maxNotes; ++i)
        require(selection.add(static_cast<std::uint32_t>(i + 1)), "full selection fits");
    require(!selection.add(9999) && selection.valid(), "selection bounds cannot overflow");
    selection.count = PianoRollPattern::maxNotes + 1;
    require(!selection.valid() && !selection.remove(1) && !selection.add(9999), "malformed selection is safely rejected");
}

static void strumTests() {
    PianoRollPattern pattern;
    // Deliberately add a chord in a different order than its pitches.
    const auto high = pattern.add(67, 4, 8, .7f);
    const auto low = pattern.add(60, 4, 8, .7f);
    const auto mid = pattern.add(64, 4, 8, .7f);
    const auto solo = pattern.add(72, 12, 2, .7f);
    const auto other = pattern.add(55, 4, 8, .7f);
    const auto untouched = *pattern.find(other);
    PianoRollSelection selected;
    selected.add(high); selected.add(low); selected.add(mid); selected.add(solo);
    const auto original = pattern;
    StrumSettings settings; settings.delaySteps = .125; settings.velocityVariation = 0;
    auto result = processStrum(pattern, selected, settings);
    require(result.changed() && pattern.valid(), "ascending strum produces a valid edit");
    require(near(pattern.find(low)->startStep, 4) && near(pattern.find(mid)->startStep, 4.125)
        && near(pattern.find(high)->startStep, 4.25), "strum orders each chord by ascending pitch");
    require(near(pattern.find(solo)->startStep, 12), "strum resets delay for a new onset");
    require(sameNote(*pattern.find(other), untouched), "strum leaves unselected notes unchanged");
    require(pattern.find(high)->lengthSteps == 8 && pattern.find(mid)->lengthSteps == 8,
            "strum preserves duration");
    pattern = original; settings.descending = true;
    require(processStrum(pattern, selected, settings).changed()
        && near(pattern.find(high)->startStep, 4) && near(pattern.find(low)->startStep, 4.25),
        "descending strum reverses pitch direction");
    pattern = original; settings.delaySteps = 0;
    require(!processStrum(pattern, selected, settings).changed() && samePianoRollPattern(pattern, original),
            "zero strum amounts do not alter notes or IDs");
    settings.velocityVariation = .2f; settings.seed = 123;
    auto repeat = pattern;
    require(processStrum(pattern, selected, settings).changed()
        && processStrum(repeat, selected, settings).changed() && samePianoRollPattern(pattern, repeat),
        "strum velocities repeat exactly from a seed");
    for (std::size_t i = 0; i < pattern.notes.size(); ++i)
        require(std::abs(pattern.notes[i].velocity - original.notes[i].velocity) <= .200001f,
                "strum velocity variation respects amount");

    PianoRollPattern edge;
    const auto edgeLow = edge.add(60, 63, 1), edgeHigh = edge.add(67, 63, 1);
    selected.selectAll(edge); settings.delaySteps = 4; settings.velocityVariation = 0;
    require(!processStrum(edge, selected, settings).changed() && edge.valid()
        && edge.find(edgeLow)->startStep == 63 && edge.find(edgeHigh)->startStep == 63,
        "strum at the final clip edge preserves duration without invalid times");
}

static void chopExpressionTests() {
    for (float velocity : {.001f,.005f,1.0f/127.0f}) for (float probability : {0.0f,.4f,1.0f}) {
        PianoRollPattern pattern;
        const auto original=pattern.add(60,1.25,1.25,.8f,probability);
        pattern.find(original)->velocity=velocity;
        const auto other=pattern.add(72,0,4);
        const auto untouched=*pattern.find(other);
        require(pattern.valid(),"external low velocity is a valid Chop input");
        PianoRollSelection selected; selected.add(original);
        ChopSettings settings; settings.divisionSteps=.5; settings.gate=.5;
        const auto result=processChop(pattern,selected,settings);
        require(result.changed() && result.selection.count==3 && pattern.notes.size()==4 && pattern.valid()
            && sameNote(*pattern.find(other),untouched),"Chop retains selection, unique IDs and unselected content");
        int fragment=0;
        for (std::size_t i=0;i<pattern.notes.size();++i) if (result.selection.contains(pattern.notes[i].id)) {
            const auto& note=pattern.notes[i];
            require(note.velocity==velocity && note.probability==probability && note.pitch==60,
                "all Chop fragments preserve exact source expression");
            require(note.startStep==1.25+fragment*.5 && note.lengthSteps==(fragment==2?.125:.25),"gate and partial tail keep exact timing");
            ++fragment;
        }
        require(pattern.find(original)->startStep==1.25,"first Chop fragment keeps original identity");
    }
}

static void chopTests() {
    PianoRollPattern pattern;
    const auto id = pattern.add(60, 2, 2.5, .6f);
    const auto other = pattern.add(70, 2, 4, .5f);
    const auto untouched = *pattern.find(other);
    PianoRollSelection selected; selected.add(id);
    ChopSettings settings; settings.divisionSteps = 1; settings.gate = 1;
    auto result = processChop(pattern, selected, settings);
    require(result.changed() && result.selection.count == 3 && pattern.notes.size() == 4 && pattern.valid(),
            "chop selects all fragments and preserves valid unique IDs");
    require(pattern.find(id) && pattern.find(id)->startStep == 2 && pattern.find(id)->lengthSteps == 1,
            "chop keeps the first fragment's original ID");
    require(pattern.notes[2].startStep == 3 && pattern.notes[2].lengthSteps == 1
        && pattern.notes[3].startStep == 4 && pattern.notes[3].lengthSteps == .5,
        "chop includes the partial final fragment without extending its end");
    require(pattern.notes[3].startStep + pattern.notes[3].lengthSteps == 4.5,
            "full gate preserves original final extent");
    require(sameNote(*pattern.find(other), untouched), "chop preserves unselected notes exactly");
    require(pattern.notes[2].velocity == .6f && pattern.notes[3].pitch == 60,
            "fragments preserve original pitch and velocity");

    PianoRollPattern gated;
    const auto gateId = gated.add(60, 0, 1.25);
    selected.clear(); selected.add(gateId); settings.divisionSteps = .5; settings.gate = .5;
    require(processChop(gated, selected, settings).changed() && gated.notes.size() == 3
        && near(gated.notes[0].lengthSteps, .25) && near(gated.notes[1].startStep, .5)
        && near(gated.notes[2].startStep, 1) && near(gated.notes[2].lengthSteps, .125),
        "gate shortens each slice, including the tail, while keeping its onset");
    PianoRollPattern tiny;
    tiny.add(60, 0, 2 * tiny.timeQuantum); selected.selectAll(tiny);
    settings.divisionSteps = tiny.timeQuantum; settings.gate = .05;
    require(processChop(tiny, selected, settings).changed() && tiny.notes.size() == 2
        && tiny.notes[0].lengthSteps == tiny.timeQuantum && tiny.notes[1].lengthSteps == tiny.timeQuantum,
        "small gated fragments retain the one-tick minimum");

    PianoRollPattern full;
    for (std::size_t i = 0; i < full.maxNotes; ++i) full.add(static_cast<int>(i), 0, 2);
    selected.clear(); selected.add(full.notes[0].id);
    const auto before = full;
    settings.divisionSteps = 1; settings.gate = .5;
    require(processChop(full, selected, settings).status == ProcessingStatus::capacityExceeded
        && samePianoRollPattern(full, before), "capacity failure leaves every note unchanged, including gate");
    // Failure must not advance the private ID allocator either.
    auto expected = before;
    full.erase(full.notes.back().id); expected.erase(expected.notes.back().id);
    require(full.add(80, 4, 1) == expected.add(80, 4, 1), "failed chop does not consume future note IDs");

    PianoRollPattern huge;
    huge.add(60, 0, 64); selected.selectAll(huge);
    const auto hugeBefore = huge; settings.divisionSteps = huge.timeQuantum;
    require(processChop(huge, selected, settings).status == ProcessingStatus::capacityExceeded
        && samePianoRollPattern(huge, hugeBefore), "tiny subdivision is rejected before partial expansion");
    settings.divisionSteps = 256; settings.gate = 1;
    require(!processChop(huge, selected, settings).changed() && samePianoRollPattern(huge, hugeBefore),
            "division longer than note with full gate is a no-op");
}

static void randomizeTests() {
    PianoRollPattern pattern;
    const auto a = pattern.add(60, 8, 3, .5f);
    const auto b = pattern.add(65, 12, 2, .5f);
    const auto other = pattern.add(70, 16, 4, .5f);
    PianoRollSelection selected; selected.add(a); selected.add(b);
    const auto original = pattern;
    RandomizeSettings settings; settings.timingSteps = .5; settings.velocityVariation = .2f;
    settings.pitchSemitones = 5; settings.seed = 12345;
    auto repeated = pattern;
    require(processRandomize(pattern, selected, settings).changed()
        && processRandomize(repeated, selected, settings).changed() && samePianoRollPattern(pattern, repeated),
        "randomizer is exactly repeatable from the same input and seed");
    require(sameNote(*pattern.find(other), *original.find(other)), "randomizer only alters selected notes");
    require(pattern.find(a)->pitch == 62 && pattern.find(b)->pitch == 68,
            "portable seeded pitch sequence is stable");
    auto inKey = original;
    require(processRandomize(inKey, selected, settings, {true, 0, ScaleType::major}).changed() &&
            inKey.find(a)->pitch == 62 && inKey.find(b)->pitch == 67,
            "project scale keeps a legal proposal and resolves an equally close pitch downward");
    for (const auto id : {a, b}) {
        require(inKey.find(id)->startStep == pattern.find(id)->startStep &&
                inKey.find(id)->velocity == pattern.find(id)->velocity,
                "project scale does not change seeded timing or velocity");
    }
    require(sameNote(*inKey.find(other), *original.find(other)), "project scale leaves unselected notes alone");
    // INTEL-01: per-step chord tones (a C major chord from step 8 to step 11): a keeps to the chord, b (no chord) is free.
    {
        auto onChords = original;
        std::vector<std::uint16_t> classes(static_cast<std::size_t>(original.loopSteps), 0);
        for (int step = 8; step < 12; ++step) classes[static_cast<std::size_t>(step)] = static_cast<std::uint16_t>((1u << 0) | (1u << 4) | (1u << 7));
        require(processRandomize(onChords, selected, settings, {}, &classes).changed() && onChords.find(a)->pitch == 60 && onChords.find(b)->pitch == 68,
                "a note under a Song chord lands on its nearest tone (ties down); one under none keeps its free proposal");
        auto both = original;
        require(processRandomize(both, selected, settings, {true, 0, ScaleType::major}, &classes).changed() && both.find(a)->pitch == 60 && both.find(b)->pitch == 67,
                "with the scale too, a note under no chord keeps to the scale");
    }
    PianoRollPattern low;
    const auto lowId = low.add(0, 1, 1);
    PianoRollSelection lowSelection; lowSelection.add(lowId);
    RandomizeSettings tight{0, 0, 1, 1};
    require(!processRandomize(low, lowSelection, tight, {true, 2, ScaleType::majorPentatonic}).changed() &&
            low.find(lowId)->pitch == 0, "an empty legal pitch range keeps the original note");
    for (const auto id : {a, b}) {
        const auto& note = *pattern.find(id); const auto& old = *original.find(id);
        require(std::abs(note.startStep - old.startStep) <= .5 && note.lengthSteps == old.lengthSteps
            && std::abs(note.velocity - old.velocity) <= .200001f && std::abs(note.pitch - old.pitch) <= 5,
            "random dimensions stay within requested ranges and preserve duration");
    }
    auto anotherSeed = original; ++settings.seed;
    require(processRandomize(anotherSeed, selected, settings).changed() && !samePianoRollPattern(pattern, anotherSeed),
            "different seed changes generated notes");
    pattern = original; settings.timingSteps = 0; settings.velocityVariation = 0; settings.pitchSemitones = 0;
    require(!processRandomize(pattern, selected, settings).changed() && samePianoRollPattern(pattern, original),
            "zero randomizer ranges are a true no-op");

    PianoRollPattern edge;
    edge.add(0, 0, 64, 1.0f / 127.0f); edge.add(127, 63, 1, 1);
    selected.selectAll(edge); settings.timingSteps = 4; settings.velocityVariation = 1; settings.pitchSemitones = 24;
    for (std::uint32_t seed = 0; seed < 100; ++seed) {
        auto changed = edge; settings.seed = seed;
        processRandomize(changed, selected, settings);
        require(changed.valid() && changed.notes[0].startStep == 0 && changed.notes[0].lengthSteps == 64,
                "randomize clamps pitch, velocity and timing at all clip limits");
    }
}

static void quantizeTests() {
    PianoRollPattern pattern;
    const auto a = pattern.add(60, 1.4, 2), b = pattern.add(64, 3.5, 2);
    const auto other = pattern.add(70, 5.4, 2);
    PianoRollSelection selected; selected.add(a); selected.add(b);
    const auto original = pattern;
    QuantizeSettings settings; settings.gridSteps = 1;
    require(processQuantize(pattern, selected, settings).changed() && pattern.find(a)->startStep == 1
        && pattern.find(b)->startStep == 3 && sameNote(*pattern.find(other), *original.find(other)),
        "straight quantize selects nearest grid with earlier tie and leaves other notes alone");
    require(pattern.find(a)->lengthSteps == 2 && pattern.find(a)->pitch == 60
        && pattern.find(a)->velocity == original.find(a)->velocity, "quantize preserves duration, pitch and velocity");
    require(!processQuantize(pattern, selected, settings).changed(), "already quantized notes do not create a change");
    pattern = original; settings.strength = .5;
    require(processQuantize(pattern, selected, settings).changed() && near(pattern.find(a)->startStep, 1.2)
        && near(pattern.find(b)->startStep, 3.25), "partial strength blends toward grid on stored ticks");
    pattern = original; settings.strength = 0; settings.swing = .5;
    require(!processQuantize(pattern, selected, settings).changed() && samePianoRollPattern(pattern, original),
            "zero quantize strength is a true no-op even with swing");

    PianoRollPattern swung;
    const auto early = swung.add(60, .6, 1), late = swung.add(64, 1.4, 1), even = swung.add(67, 1.9, 1);
    selected.selectAll(swung); settings.strength = 1; settings.swing = .75;
    require(processQuantize(swung, selected, settings).changed()
        && swung.find(early)->startStep == 0 && swung.find(late)->startStep == 1.75
        && swung.find(even)->startStep == 2, "quantize finds nearest actual swung point, including earlier neighbor");

    PianoRollPattern edge;
    const auto end = edge.add(60, 62.5, 1.5);
    const auto longId = edge.add(64, 0, 64);
    selected.selectAll(edge); settings.swing = .75; settings.gridSteps = 4;
    require(edge.valid() && processQuantize(edge, selected, settings).status != ProcessingStatus::invalidInput
        && edge.valid() && edge.find(end)->lengthSteps == 1.5 && edge.find(longId)->startStep == 0,
        "swung targets at clip end preserve duration and remain inside clip");
    PianoRollPattern nearEdge;
    const auto nearEnd = nearEdge.add(60, 60.5, 3.5);
    selected.selectAll(nearEdge); settings.swing = 0;
    require(processQuantize(nearEdge, selected, settings).changed()
        && nearEdge.find(nearEnd)->startStep == 60 && nearEdge.find(nearEnd)->lengthSteps == 3.5,
        "quantize chooses a real grid point before the final duration clamp");
}

static void invalidAndEmptyTests() {
    PianoRollPattern pattern; const auto id = pattern.add(60, 1, 4);
    const auto before = pattern; PianoRollSelection selected; selected.add(id);
    StrumSettings strum; strum.delaySteps = std::numeric_limits<double>::quiet_NaN();
    ChopSettings chop; chop.gate = 0;
    RandomizeSettings random; random.pitchSemitones = 25;
    QuantizeSettings quantize; quantize.gridSteps = 0;
    require(processStrum(pattern, selected, strum).status == ProcessingStatus::invalidInput
        && processChop(pattern, selected, chop).status == ProcessingStatus::invalidInput
        && processRandomize(pattern, selected, random).status == ProcessingStatus::invalidInput
        && processQuantize(pattern, selected, quantize).status == ProcessingStatus::invalidInput
        && samePianoRollPattern(pattern, before), "invalid processing options are rejected without edits");
    strum = {}; strum.velocityVariation = std::numeric_limits<float>::infinity();
    chop = {}; chop.divisionSteps = pattern.timeQuantum / 2;
    random = {}; random.timingSteps = -1;
    quantize = {}; quantize.swing = .751;
    require(processStrum(pattern, selected, strum).status == ProcessingStatus::invalidInput
        && processChop(pattern, selected, chop).status == ProcessingStatus::invalidInput
        && processRandomize(pattern, selected, random).status == ProcessingStatus::invalidInput
        && processQuantize(pattern, selected, quantize).status == ProcessingStatus::invalidInput,
        "out-of-range and non-finite dimensions are rejected");
    PianoRollSelection empty;
    require(!processStrum(pattern, empty).changed() && !processChop(pattern, empty).changed()
        && !processRandomize(pattern, empty).changed() && !processQuantize(pattern, empty).changed()
        && samePianoRollPattern(pattern, before), "empty selection never processes all notes implicitly");
    empty.add(99999);
    require(processChop(pattern, empty).selection.count == 0 && samePianoRollPattern(pattern, before),
            "stale-only selections are harmless and pruned");
    selected.ids[1] = selected.ids[0]; selected.count = 2;
    require(processChop(pattern, selected).status == ProcessingStatus::invalidInput
        && samePianoRollPattern(pattern, before), "duplicate selection IDs cannot process notes twice");
    auto invalid = before; invalid.notes.resize(invalid.maxNotes + 1);
    require(processRandomize(invalid, empty).status == ProcessingStatus::invalidInput,
            "malformed patterns are rejected without reading past storage");
}

static void performanceTransformTests() {
    PianoRollPattern chord;
    const auto c = chord.add(60, 4, 4, .8f, .5f);
    const auto e = chord.add(64, 4, 4, .7f, .6f);
    const auto g = chord.add(67, 4, 4, .6f, .7f);
    const auto later = chord.add(72, 12, 2, .5f, .8f);
    PianoRollSelection selected; selected.add(c); selected.add(e); selected.add(g);
    require(processInvertChord(chord, selected, false).changed() && chord.find(c)->pitch == 72
        && chord.find(e)->pitch == 64 && chord.find(g)->pitch == 67,
        "invert up raises only the lowest selected chord tone");
    require(processInvertChord(chord, selected, true).changed() && chord.find(c)->pitch == 60,
        "invert down lowers only the highest selected chord tone");
    selected.add(later);
    require(processReverse(chord, selected).changed() && chord.find(later)->startStep == 4
        && chord.find(c)->startStep == 10 && chord.find(c)->probability == .5f,
        "reverse mirrors selected note extents while preserving probability and IDs");
    chord = {}; selected.clear();
    const auto low = chord.add(60, 4, 4, .8f, .4f);
    const auto mid = chord.add(64, 4, 4, .7f, .5f);
    const auto high = chord.add(67, 4, 4, .6f, .6f);
    selected.add(low); selected.add(mid); selected.add(high);
    ArpeggiateSettings arp; arp.rateSteps = .5; arp.gate = .5;
    require(processArpeggiate(chord, selected, arp).changed()
        && chord.find(low)->startStep == 4 && chord.find(mid)->startStep == 4.5
        && chord.find(high)->startStep == 5 && chord.find(low)->lengthSteps == .25
        && chord.find(mid)->probability == .5f, "arpeggiate sequences pitch order and preserves note expression");
}

static void transposeTests() {
    PianoRollPattern pattern;
    const auto a = pattern.add(60, 1.25, 2.5, .7f, .4f);
    const auto b = pattern.add(67, 1.25, 3, .5f, .9f);
    const auto other = pattern.add(40, 8, 1);
    const auto before = pattern;
    PianoRollSelection selected; selected.add(a); selected.add(b);
    auto result = processTranspose(pattern, selected, 12);
    require(result.changed() && result.selection.contains(a) && result.selection.contains(b)
        && pattern.find(a)->pitch == 72 && pattern.find(b)->pitch == 79,
        "octave transpose preserves chord intervals and selection IDs");
    auto expected = before; expected.find(a)->pitch += 12; expected.find(b)->pitch += 12;
    require(samePianoRollPattern(pattern, expected) && sameNote(*pattern.find(other), *before.find(other)),
        "transpose changes only selected pitches, preserving timing and expression");
    require(processTranspose(pattern, selected, -12).changed() && samePianoRollPattern(pattern, before),
        "transpose down reverses transpose up exactly");
    require(processTranspose(pattern, selected, 1).changed() && pattern.find(a)->pitch == 61
        && processTranspose(pattern, selected, -1).changed() && samePianoRollPattern(pattern, before),
        "semitone transposition works in both directions");
    for (const int offset : {0, 61, -61, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()}) {
        result = processTranspose(pattern, selected, offset);
        require(!result.changed() && samePianoRollPattern(pattern, before),
            "zero, boundary crossing and extreme arguments never make partial edits");
    }
    PianoRollSelection empty;
    require(!processTranspose(pattern, empty, 12).changed(), "empty selection never transposes all notes");
    empty.add(999999);
    require(processTranspose(pattern, empty, 12).selection.count == 0, "stale selection IDs are pruned");
    selected.ids[1] = a;
    require(processTranspose(pattern, selected, 12).status == ProcessingStatus::invalidInput
        && samePianoRollPattern(pattern, before), "malformed selection leaves pitches unchanged");
    pattern = {}; const auto bottom = pattern.add(0, 0, 1), top = pattern.add(127, 1, 1);
    selected.clear(); selected.add(bottom);
    require(processTranspose(pattern, selected, 127).changed() && pattern.find(bottom)->pitch == 127,
        "exact upper MIDI boundary is valid");
    selected.clear(); selected.add(top);
    require(processTranspose(pattern, selected, -127).changed() && pattern.find(top)->pitch == 0,
        "exact lower MIDI boundary is valid");
}

static void splitTests() {
    PianoRollPattern pattern;
    const auto a = pattern.add(60, 1.25, 3.5, .7f, .4f);
    const auto b = pattern.add(67, 2, 3, .5f, .9f);
    const auto untouched = pattern.add(72, 0, 8);
    const auto endsHere = pattern.add(40, 0, 2.5);
    const auto startsHere = pattern.add(41, 2.5, 1);
    pattern.find(a)->velocity=.001f;
    pattern.find(b)->velocity=.005f;
    require(pattern.valid(),"split accepts valid external velocities below the note-creation minimum");
    const auto before = pattern;
    PianoRollSelection selected;
    for (const auto id : {a, b, endsHere, startsHere}) selected.add(id);
    const auto result = processSplit(pattern, selected, 2.5);
    require(result.changed() && pattern.notes.size() == before.notes.size() + 2 && result.selection.count == selected.count + 2
        && pattern.valid(), "split only notes that strictly cross the cursor and select both halves");
    require(pattern.find(a)->lengthSteps == 1.25 && pattern.find(b)->lengthSteps == .5
        && sameNote(*pattern.find(untouched), *before.find(untouched))
        && sameNote(*pattern.find(endsHere), *before.find(endsHere))
        && sameNote(*pattern.find(startsHere), *before.find(startsHere)),
        "left halves keep IDs, boundaries are no-ops and unselected crossing notes stay unchanged");
    for (std::size_t i = before.notes.size(); i < pattern.notes.size(); ++i) {
        const auto& right = pattern.notes[i];
        const auto& original = right.pitch == 60 ? *before.find(a) : *before.find(b);
        const auto* left = pattern.find(original.id);
        require(before.find(right.id) == nullptr && result.selection.contains(right.id)
            && result.selection.contains(left->id) && left->startStep + left->lengthSteps == right.startStep
            && right.startStep == 2.5 && right.startStep + right.lengthSteps == original.startStep + original.lengthSteps
            && left->velocity == original.velocity && right.velocity == original.velocity
            && left->probability == original.probability && right.probability == original.probability,
            "fresh right IDs, exact adjoining extents and preserved velocity/probability on both halves");
    }
    const auto split = pattern;
    require(!processSplit(pattern, result.selection, 2.5).changed() && samePianoRollPattern(pattern, split),
        "repeating a split at the same boundary does nothing");
    for (const double cursor : {0.0, static_cast<double>(pattern.loopSteps), -1.0,
                               static_cast<double>(pattern.loopSteps) + 1, std::numeric_limits<double>::infinity(),
                               std::numeric_limits<double>::quiet_NaN()})
        require(!processSplit(pattern, result.selection, cursor).changed() && samePianoRollPattern(pattern, split),
            "loop endpoints, outside cursors and non-finite cursors cannot alter notes");
    PianoRollSelection empty;
    require(!processSplit(pattern, empty, 3).changed(), "empty selection does not implicitly split all notes");
    empty.add(999999);
    require(processSplit(pattern, empty, 3).selection.count == 0, "stale selection IDs are pruned");
    auto invalidSelection = selected; invalidSelection.ids[1] = invalidSelection.ids[0];
    require(processSplit(pattern, invalidSelection, 3).status == ProcessingStatus::invalidInput
        && samePianoRollPattern(pattern, split), "duplicate IDs cannot split a note twice");
    auto invalid = pattern; invalid.notes.resize(pattern.maxNotes + 1);
    require(processSplit(invalid, selected, 3).status == ProcessingStatus::invalidInput,
        "invalid patterns are refused before walking storage");

    PianoRollPattern tiny;
    const auto id = tiny.add(60, 0, tiny.fromTicks(2));
    selected.clear(); selected.add(id);
    require(processSplit(tiny, selected, tiny.timeQuantum).changed() && tiny.notes.size() == 2
        && tiny.notes[0].lengthSteps == tiny.timeQuantum && tiny.notes[1].lengthSteps == tiny.timeQuantum,
        "a two-tick note can split into two minimum-length notes");

    PianoRollPattern full;
    for (std::size_t i = 0; i + 1 < full.maxNotes; ++i) full.add(60, 0, 2);
    selected.clear(); selected.add(full.notes[0].id); selected.add(full.notes[1].id);
    const auto almostFull = full;
    require(processSplit(full, selected, 1).status == ProcessingStatus::capacityExceeded
        && samePianoRollPattern(full, almostFull), "insufficient room for every split leaves the whole pattern unchanged");
    selected.remove(full.notes[1].id);
    require(processSplit(full, selected, 1).changed() && full.notes.size() == full.maxNotes && full.valid(),
        "exactly enough room permits the entire split");

    // Exercise the actual scheduler on generated halves: at this rate one tick
    // is one sample, making the split boundary and final release exact.
    PianoRollPattern playback;
    const auto original = playback.add(60, 0, 1);
    selected.clear(); selected.add(original);
    require(processSplit(playback, selected, .5).changed(), "prepare split playback");
    PianoRollMailbox mailbox; mailbox.publish(playback);
    PianoRollScheduler scheduler;
    struct Event { int sample; bool on; };
    std::array<Event, 8> events{};
    std::size_t count = 0; int sample = 0;
    auto send = [&](int pitch, float, bool on) {
        require(pitch == 60 && count < events.size(), "bounded split-note event stream");
        events[count++] = {sample, on};
    };
    scheduler.beginBlock(mailbox, true, 1920, 120, send);
    for (sample = 0; sample <= 240; ++sample) scheduler.nextSample(send);
    require(count == 4 && events[0].sample == 0 && events[0].on
        && events[1].sample == 120 && !events[1].on && events[2].sample == 120 && events[2].on
        && events[3].sample == 240 && !events[3].on,
        "split playback releases before retrigger at the cut and releases the final half on time");
    scheduler.beginBlock(false, 1920, 120, send);
    require(count == 4, "transport stop after the final release leaves no held split note");
    count = 0;
    scheduler.beginBlock(true, 1920, 120, send);
    for (sample = 0; sample <= 150; ++sample) scheduler.nextSample(send);
    scheduler.beginBlock(false, 1920, 120, send);
    require(count == 4 && events[3].sample == 151 && !events[3].on,
        "transport stop releases a split note while its second half is sounding");
    scheduler.beginBlock(false, 1920, 120, send);
    require(count == 4, "repeated stop does not leave another split-note release pending");
}

#include "PianoRollEuclideanTests.h"
#include "PianoRollSeedMelodyTests.h"
#include "PianoRollBassLineTests.h"
#include "PianoRollLegatoTests.h"
#include "PianoRollFlamTests.h"
#include "PianoRollRecombineTests.h"
#include "PianoRollShapeMelodyTests.h"
#include "PianoRollConnectTests.h"
#include "PianoRollTimeWarpTests.h"
#include "PianoRollVelocityRampTests.h"
#include "PianoRollPitchMirrorTests.h"
#include "PianoRollDoubleTests.h"
#include "PianoRollStretchTests.h"
#include "PianoRollInKeyTests.h"
#include "PianoRollScaleStepTests.h"
// MIDI-08 part 2: Clear MPE expression on the selected notes only.
static void clearExpressionTests() {
    PianoRollPattern pattern;
    const auto a = pattern.add(60, 0, 2), b = pattern.add(62, 2, 2), c = pattern.add(64, 4, 2);
    NoteExpression e; e.present = true; e.pressure.fill(100);
    pattern.setExpression(a, e); pattern.setExpression(b, e);
    PianoRollSelection selected; selected.add(a); selected.add(c);
    require(anyExpression(pattern, selected), "the selection holds a shaped note");
    const auto result = processClearExpression(pattern, selected);
    require(result.changed() && !pattern.find(a)->expression.present && pattern.find(b)->expression == e,
            "only the selected notes lose their shape");
    require(!anyExpression(pattern, selected) && processClearExpression(pattern, selected).status == ProcessingStatus::unchanged,
            "clearing again changes nothing");
}

// MIDI-08 part 4: ready-made MPE shapes drawn onto the selected notes.
static void expressionShapeTests() {
    PianoRollPattern pattern;
    const auto a = pattern.add(60, 0, 4), b = pattern.add(62, 4, 4), c = pattern.add(64, 8, 4);
    PianoRollSelection selected; selected.add(a); selected.add(b);
    require(processShapeExpression(pattern, selected, ExpressionShape::swell).changed() && pattern.valid(), "a swell is drawn");
    const auto& swell = pattern.find(a)->expression;
    require(swell.present && swell.pressure.front() == 24 && swell.pressure.back() == 127 && swell.bendCents == NoteExpression{}.bendCents
            && swell.slide == NoteExpression{}.slide, "a swell raises pressure only");
    for (int k = 1; k < NoteExpression::points; ++k)
        require(swell.pressure[static_cast<std::size_t>(k)] > swell.pressure[static_cast<std::size_t>(k - 1)], "the swell rises all the way");
    require(!pattern.find(c)->expression.present, "notes outside the selection keep no expression");
    require(processShapeExpression(pattern, selected, ExpressionShape::brighten).changed(), "a brighten is drawn");
    const auto& both = pattern.find(b)->expression;
    require(both.pressure.back() == 127 && both.pressure.front() == 24 && both.slide.front() == 64 && both.slide.back() == 127,
            "shapes combine: the swell stays while the slide rises");
    require(processShapeExpression(pattern, selected, ExpressionShape::brighten).status == ProcessingStatus::unchanged,
            "drawing the same shape again changes nothing");
    // A plain note gets a neutral expression first, so it keeps its ordinary level: full pressure, no bend.
    PianoRollSelection third; third.add(c);
    require(processShapeExpression(pattern, third, ExpressionShape::scoop).changed(), "a scoop is drawn");
    const auto& scoop = pattern.find(c)->expression;
    require(scoop.pressure.front() == 127 && scoop.pressure.back() == 127 && scoop.bendCents.front() == -100 && scoop.bendCents[3] == 0
            && scoop.bendCents.back() == 0, "a scoop starts a semitone low on a plain note at full pressure");
    const auto fall = shapedExpression({}, ExpressionShape::fall), up = shapedExpression({}, ExpressionShape::bendUp);
    const auto fade = shapedExpression({}, ExpressionShape::fade), dark = shapedExpression({}, ExpressionShape::darken);
    require(fall.bendCents.front() == 0 && fall.bendCents.back() == -1200 && up.bendCents[3] == 0 && up.bendCents.back() == 200,
            "a fall drops an octave at the end; a bend up reaches a whole step");
    require(fade.pressure.front() == 127 && fade.pressure.back() == 24 && dark.slide.front() == 64 && dark.slide.back() == 0,
            "a fade and a darken fall");
    for (int i = 0; i < expressionShapeCount; ++i) {
        require(shapedExpression({}, static_cast<ExpressionShape>(i)).valid(), "every shape is a valid expression");
        require(std::strlen(expressionShapeName(static_cast<ExpressionShape>(i))) > 0, "every shape has a name");
    }
    PianoRollSelection none;
    require(processShapeExpression(pattern, none, ExpressionShape::swell).status == ProcessingStatus::unchanged, "no selection, no change");
}

// MIDI-08 part 5: drawing expression by hand, point by point, in the Piano Roll's lane.
static void drawExpressionTests() {
    PianoRollPattern pattern;
    const auto a = pattern.add(60, 0, 4), b = pattern.add(62, 4, 4), c = pattern.add(64, 8, 4);
    PianoRollSelection none, onlyA; onlyA.add(a);
    // A click draws the nearest point of the note under it; the rest of a plain note starts neutral.
    require(processDrawExpression(pattern, none, ExpressionLane::pressure, 2.0, 0.0, 2.0, 0.0).changed(), "a click draws");
    const auto& clicked = pattern.find(a)->expression;
    require(clicked.present && clicked.pressure[4] == 0 && clicked.pressure[3] == 127 && clicked.pressure.front() == 127
            && clicked.bendCents == NoteExpression{}.bendCents && clicked.slide == NoteExpression{}.slide, "only the nearest pressure point moves");
    require(!pattern.find(b)->expression.present && !pattern.find(c)->expression.present, "notes away from the click are untouched");
    // A line sets every point it passes over to the line's value there; only selected notes change when some are.
    require(processDrawExpression(pattern, onlyA, ExpressionLane::pressure, 0.0, 0.0, 4.0, 1.0).changed(), "a line draws");
    for (int k = 0; k < NoteExpression::points; ++k)
        require(pattern.find(a)->expression.pressure[static_cast<std::size_t>(k)] == std::lround(127.0 * k / 7.0), "a rising line through every point");
    require(!pattern.find(b)->expression.present, "an unselected note under the line's end is left alone");
    require(processDrawExpression(pattern, onlyA, ExpressionLane::pressure, 4.0, 1.0, 0.0, 0.0).status == ProcessingStatus::unchanged,
            "the same line drawn backwards changes nothing");
    // Bend: the lane's middle is no bend, its top an octave up, its bottom an octave down.
    require(processDrawExpression(pattern, none, ExpressionLane::bend, 4.0, 0.5, 8.0, 1.0).changed(), "a bend line draws");
    const auto& bent = pattern.find(b)->expression;
    require(bent.bendCents.front() == 0 && bent.bendCents.back() == expressionLaneBendCents && bent.pressure.front() == 127,
            "the bend rises from none to an octave over the note, at full pressure");
    require(pattern.find(a)->expression.bendCents.back() == 0, "the note ending where the line starts gets no bend there");
    require(processDrawExpression(pattern, none, ExpressionLane::bend, 8.0, 0.0, 8.0, 0.0).changed()
            && pattern.find(c)->expression.bendCents.front() == -expressionLaneBendCents, "the lane's bottom is an octave down");
    require(expressionLaneValue(pattern.find(c)->expression, ExpressionLane::bend, 0) == 0.0
            && expressionLaneValue(NoteExpression{}, ExpressionLane::bend, 3) == 0.5
            && expressionLaneValue(NoteExpression{}, ExpressionLane::pressure, 3) == 1.0, "lane values read back; no expression reads neutral");
    // Slide, across several notes at once when none are selected.
    require(processDrawExpression(pattern, none, ExpressionLane::slide, 0.0, 0.25, 12.0, 0.25).changed(), "a slide line draws");
    for (const auto id : {a, b, c})
        for (const auto v : pattern.find(id)->expression.slide) require(v == 32, "a flat slide line across every note");
    require(processDrawExpression(pattern, onlyA, ExpressionLane::bend, 0.75, 0.2, 1.25, 0.8).changed(),
            "a short fine bend gesture draws");
    const auto& detailed = pattern.find(a)->expression;
    require(detailed.curveCount > NoteExpression::points
            && std::abs(detailed.at(0.25).bendSemitones) < 0.05
            && detailed.at(0.1875).bendSemitones < -5.0 && detailed.at(0.3125).bendSemitones > 5.0,
            "fine gestures add arbitrary-time breakpoints and play their bend between old eight-point positions");
    require(pattern.valid(), "drawn expression stays valid");
    // Bad input changes nothing.
    const auto before = pattern;
    require(processDrawExpression(pattern, none, ExpressionLane::slide, std::numeric_limits<double>::quiet_NaN(), 0.5, 2.0, 0.5).status
            == ProcessingStatus::invalidInput, "a NaN position is refused");
    require(processDrawExpression(pattern, none, static_cast<ExpressionLane>(7), 0.0, 0.5, 2.0, 0.5).status == ProcessingStatus::invalidInput,
            "an unknown lane is refused");
    require(processDrawExpression(pattern, none, ExpressionLane::pressure, 20.0, 0.5, 30.0, 0.5).status == ProcessingStatus::unchanged,
            "a line past every note changes nothing");
    require(samePianoRollPattern(pattern, before), "refused lines leave the pattern alone");
    require(withExpressionLaneValue({}, ExpressionLane::pressure, 99, 5.0).pressure.back() == 127, "points and values are clamped");
}

static void grooveTests() {
    PianoRollPattern source;
    require(!groove::extract(source), "an empty clip has no groove");
    source.add(60, 0, 0.5, 0.4f);
    source.add(64, 1.125, 0.5, 0.8f);
    source.add(67, 1.25, 0.5, 0.8f);
    const auto extracted = groove::extract(source);
    require(extracted && extracted->grid[1].timingTicks == 45, "extraction averages timing within a cell");
    PianoRollPattern target;
    target.add(48, 17, 0.5, 0.5f);
    target.add(49, 18, 0.5, 0.5f);
    const auto original = target;
    const auto adjusted = groove::apply(target, *extracted, {});
    require(adjusted && adjusted->valid() && samePianoRollPattern(target, original),
            "groove application returns a valid copy and leaves the clip untouched");
    require(PianoRollPattern::toTicks(adjusted->notes[0].startStep) == 17 * 240 + 45
            && adjusted->notes[0].velocity > 0.6f && adjusted->notes[1].velocity == 0.5f,
            "the template repeats across bars and leaves unoccupied cells alone");
    const auto bypass = groove::apply(target, *extracted, {100, 100, 100, 0});
    require(bypass && samePianoRollPattern(*bypass, target), "zero global amount bypasses all offsets");
    const groove::Settings random{0, 0, 100, 100, 99};
    const auto first = groove::apply(target, *extracted, random);
    const auto again = groove::apply(target, *extracted, random);
    require(first && again && samePianoRollPattern(*first, *again) && !samePianoRollPattern(*first, target),
            "seeded humanization is repeatable and independent of extraction strengths");
    const auto half = groove::apply(target, *extracted, {100, 0, 0, 50});
    require(half && PianoRollPattern::toTicks(half->notes[0].startStep) == 17 * 240 + 23
            && half->notes[0].velocity == target.notes[0].velocity, "global strength scales timing and velocities can be bypassed");
    require(!groove::apply(target, *extracted, {101, 100, 0, 100}), "invalid strengths are rejected");
    PianoRollPattern atEnd;
    atEnd.setLoopSteps(2);
    atEnd.add(48, 1, 1);
    const auto bounded = groove::apply(atEnd, *extracted, {});
    require(bounded && bounded->valid() && bounded->notes[0].startStep == 1 && bounded->notes[0].lengthSteps == 1,
            "late groove offsets preserve duration inside the loop");
}

int main() {
    grooveTests();
    drawExpressionTests();
    expressionShapeTests();
    clearExpressionTests();
    connectTests();
    timeWarpTests();
    velocityRampTests();
    pitchMirrorTests();
    doubleTests();
    stretchTests();
    inKeyDoubleMirrorTests();
    scaleStepTransposeTests();
    shapeMelodyTests();
    recombineTests();
    flamTests();
    legatoTests();
    euclideanTests();
    seedMelodyTests();
    bassLineTests();
    splitTests();
    transposeTests();
    selectionTests(); strumTests(); chopTests(); chopExpressionTests(); randomizeTests(); quantizeTests();
    performanceTransformTests(); invalidAndEmptyTests();
    std::cout << "Piano-roll selected-note processing tests passed\n";
}

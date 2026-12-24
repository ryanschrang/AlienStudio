#pragma once
// INTEL-01 Bass line: a bass part written from the Song's chord track, into a Piano Roll clip at the cursor as one
// undoable edit, keeping the notes already there.
//
// One cell per sixteenth. Each style plays the chord's root (and, for Root and fifth, its fifth) low in the register:
// the root goes in the first octave at or above `lowest`. A note lasts up to the next note of the style, less a short
// gap, and ends where the chord changes. A cell with no chord is a rest. Notes on a beat are accented. Deterministic:
// no clock, no random state.
#include "PianoRollProcessing.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace alien {

enum class BassStyle { quarterNotes, rootAndFifth, eighthNotes, walking };
struct BassLineSettings {
    int steps{16}, lowest{36}, velocity{100};
    BassStyle style{BassStyle::quarterNotes};
    bool fills{false};   // the last beat before a chord change becomes two eighth notes leading into it
};
enum class BassLineStatus { generated, unchanged, invalidInput, capacityExceeded, outOfBounds, noChords };
struct BassLineResult {
    BassLineStatus status{BassLineStatus::invalidInput};
    PianoRollSelection selection;
    bool changed() const noexcept { return status == BassLineStatus::generated; }
};

inline constexpr int bassLineHighestLowest = 100;   // so a root and its fifth always fit under MIDI note 127

// The lowest pitch of pitch class `root` (0 = C) at or above `lowest`.
inline int bassRootPitch(int root, int lowest) noexcept {
    return lowest + ((root - lowest % 12) % 12 + 12) % 12;
}

// `rootsByStep` holds the Song chord's root pitch class (0 to 11) at each whole step of the loop, -1 where there is none.
inline BassLineResult insertBassLine(PianoRollPattern& pattern, double start, const BassLineSettings& settings,
                                     const std::vector<int>* rootsByStep) noexcept {
    BassLineResult result;
    if (!pattern.valid() || !std::isfinite(start) || start < 0 || start > pattern.loopSteps || settings.steps < 1
        || settings.steps > 64 || settings.lowest < 0 || settings.lowest > bassLineHighestLowest
        || settings.velocity < 1 || settings.velocity > 127) return result;
    const int firstTick = PianoRollPattern::toTicks(start);
    if (firstTick + settings.steps * PianoRollPattern::ticksPerStep > pattern.loopSteps * PianoRollPattern::ticksPerStep) {
        result.status = BassLineStatus::outOfBounds; return result;
    }
    const auto rootAt = [&](int cell) noexcept {
        if (rootsByStep == nullptr) return -1;
        const auto step = static_cast<std::size_t>((firstTick + cell * PianoRollPattern::ticksPerStep) / PianoRollPattern::ticksPerStep);
        const int root = step < rootsByStep->size() ? (*rootsByStep)[step] : -1;
        return root >= 0 && root < 12 ? root : -1;
    };
    bool anyChord = false;
    for (int cell = 0; cell < settings.steps && !anyChord; ++cell) anyChord = rootAt(cell) >= 0;
    if (!anyChord) { result.status = BassLineStatus::noChords; return result; }

    struct Planned { int cell, pitch, cells; };
    // The note a semitone below the next chord's root, or above it where that would leave the register.
    const auto approach = [&](int next) noexcept {
        const int target = bassRootPitch(next, settings.lowest);
        return target - 1 >= settings.lowest ? target - 1 : target + 1;
    };
    std::vector<Planned> planned;
    int chordBeat = 0, chordRoot = -1;   // walking: how many beats the chord has had
    for (int cell = 0; cell < settings.steps; ++cell) {
        const int root = rootAt(cell);
        if (root < 0) { chordRoot = -1; continue; }
        const int beatStart = cell - cell % 4;
        const int next = rootAt(beatStart + 4);   // may lie past the written steps, so a part leads on to what follows
        const bool leading = next >= 0 && next != root && rootAt(beatStart) == root;
        if (settings.fills && leading) {
            if (cell % 2 != 0) continue;
            planned.push_back({cell, cell % 4 == 0 ? bassRootPitch(root, settings.lowest) + 7 : approach(next),
                               cell + 1 < settings.steps && rootAt(cell + 1) == root ? 2 : 1});
            continue;
        }
        if (settings.style == BassStyle::walking) {
            if (cell % 4 != 0) continue;
            chordBeat = root == chordRoot ? chordBeat + 1 : 0;
            chordRoot = root;
            constexpr int tones[]{0, 7, 12, 7};   // root, fifth, octave, fifth: sound over any chord quality
            const int pitch = leading && chordBeat > 0 ? approach(next) : bassRootPitch(root, settings.lowest) + tones[chordBeat % 4];
            int cells = 4;
            for (int c = 1; c < 4; ++c)
                if (cell + c >= settings.steps || rootAt(cell + c) != root) { cells = c; break; }
            planned.push_back({cell, pitch, cells});
            continue;
        }
        int every = 4, offset = 0, fifth = 0;   // a note every `every` cells, a fifth above where `fifth` is 7
        switch (settings.style) {
        case BassStyle::quarterNotes: break;
        case BassStyle::eighthNotes: every = 2; break;
        case BassStyle::rootAndFifth: every = 4; if (cell % 8 == 4) fifth = 7; break;
        case BassStyle::walking: break;
        }
        if (cell % every != offset) continue;
        int cells = every;   // up to the next note of the style, ending early where the chord changes or the steps end
        for (int c = 1; c < every; ++c)
            if (cell + c >= settings.steps || rootAt(cell + c) != root) { cells = c; break; }
        planned.push_back({cell, bassRootPitch(root, settings.lowest) + fifth, cells});
    }
    if (planned.empty()) { result.status = BassLineStatus::unchanged; return result; }
    if (pattern.notes.size() + planned.size() > PianoRollPattern::maxNotes) { result.status = BassLineStatus::capacityExceeded; return result; }
    auto candidate = pattern;
    for (const auto& note : planned) {
        const int tick = firstTick + note.cell * PianoRollPattern::ticksPerStep;
        const int velocity = std::clamp(note.cell % 4 == 0 ? settings.velocity : settings.velocity - 12, 1, 127);
        const auto id = candidate.add(note.pitch, PianoRollPattern::fromTicks(tick), note.cells - 0.1, static_cast<float>(velocity) / 127.0f);
        if (!id || !result.selection.add(id)) return {};
    }
    if (!candidate.valid()) return {};
    pattern = candidate; result.status = BassLineStatus::generated;
    return result;
}

} // namespace alien

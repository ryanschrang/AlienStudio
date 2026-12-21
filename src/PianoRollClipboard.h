#pragma once
#include "PianoRollProcessing.h"
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace alien {

enum class ClipboardStatus {
    copied, pasted, emptySelection, emptyClipboard, capacityExceeded, outOfBounds, invalidInput, tooManyPoints
};

struct ClipboardResult {
    ClipboardStatus status{ClipboardStatus::emptySelection};
    PianoRollSelection selection{};
    double startStep{}, endStep{};
    // Only successful paste/duplicate operations edit the pattern or history.
    bool changed() const noexcept { return status == ClipboardStatus::pasted; }
};

class PianoRollClipboard;

// What an edit did beyond the notes themselves, for an owner that keeps controller lanes the editor does not hold
// (multi-clip editing).
struct PianoRollEditDetails {
    bool scaleTimes{};                          // Stretch and Time warp: points scale with their notes
    const PianoRollClipboard* pasted{};         // Paste and Duplicate: the block that went in...
    double pasteStep{};                         // ...and where
};

// An editor-owned, session-only clipboard. This fixed snapshot is independent
// of the source notes and the operating-system clipboard. Copying never edits
// the clip; empty/stale selections leave the previous snapshot available.
class PianoRollClipboard {
public:
    bool empty() const noexcept { return notes.empty(); }
    std::size_t size() const noexcept { return notes.size(); }
    double lengthSteps() const noexcept { return PianoRollPattern::fromTicks(extentTicks); }
    void clear() noexcept { notes.clear(); controls.clear(); extentTicks = 0; }

    // `points` are the selected notes' controller points, for an owner that keeps the lanes outside `pattern`
    // (multi-clip editing); without it they are taken from the pattern's own lanes.
    ClipboardResult copy(const PianoRollPattern& pattern, const PianoRollSelection& selection,
                         const std::vector<MidiControllerPoint>* points = nullptr) noexcept {
        if (!pattern.valid() || !selection.valid()) return {ClipboardStatus::invalidInput};
        PianoRollSelection retained = selection;
        retained.retain(pattern);
        if (retained.count == 0) return {ClipboardStatus::emptySelection};

        int first = std::numeric_limits<int>::max();
        for (std::size_t i = 0; i < pattern.notes.size(); ++i)
            if (retained.contains(pattern.notes[i].id))
                first = std::min(first, pattern.toTicks(pattern.notes[i].startStep));
        PianoRollClipboard replacement;
        for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (retained.contains(pattern.notes[i].id)) {
            const auto& note = pattern.notes[i];
            const int offset = pattern.toTicks(note.startStep) - first;
            const int length = pattern.toTicks(note.lengthSteps);
            replacement.notes.push_back({note.pitch, offset, length, note.velocity, note.probability, note.expression, note.performance});
            replacement.extentTicks = std::max(replacement.extentTicks, offset + length);
        }
        // PARITY-06: the block's controller points, its end included. A point only an unselected note owns stays.
        std::vector<std::size_t> owners;
        for (const auto& point : points != nullptr ? *points : pattern.controllers) {
            const int offset = point.tick - first;
            if (offset < 0 || offset > replacement.extentTicks) continue;
            if (points == nullptr) controllerOwners(pattern.notes, point.tick, owners);
            if (points != nullptr
                || std::any_of(owners.begin(), owners.end(), [&](auto i) { return retained.contains(pattern.notes[i].id); }))
                replacement.controls.push_back({offset, point.controller, point.value});
        }
        *this = std::move(replacement);
        return {ClipboardStatus::copied, retained, pattern.fromTicks(first),
                pattern.fromTicks(first + extentTicks)};
    }

    // insertionStep is an explicit absolute position on the stored tick grid.
    // All notes must fit unchanged. Capacity and end-boundary failures leave
    // the pattern, selection and private future-ID allocator untouched.
    // `withControllers` is false where the editor shows no controller lanes. Pasted lanes replace the points inside
    // the pasted block that no existing note covers.
    ClipboardResult paste(PianoRollPattern& pattern, double insertionStep, bool withControllers = true) const noexcept {
        if (!pattern.valid() || !std::isfinite(insertionStep)) return {ClipboardStatus::invalidInput};
        if (insertionStep < 0 || insertionStep > pattern.loopSteps) return {ClipboardStatus::outOfBounds};
        const int insertion = pattern.toTicks(insertionStep);
        if (std::abs(insertionStep * pattern.ticksPerStep - insertion) > 1e-7)
            return {ClipboardStatus::invalidInput};
        if (empty()) return {ClipboardStatus::emptyClipboard};
        if (notes.size() > pattern.maxNotes - pattern.notes.size()) return {ClipboardStatus::capacityExceeded};
        if (extentTicks > pattern.loopSteps * pattern.ticksPerStep - insertion)
            return {ClipboardStatus::outOfBounds};

        auto edited = pattern;
        PianoRollSelection pasted;
        for (const auto& note : notes) {
            const auto id = edited.add(note.pitch, pattern.fromTicks(insertion + note.offsetTicks),
                                       pattern.fromTicks(note.lengthTicks), note.velocity, note.probability);
            if (id == 0 || !pasted.add(id)) return {ClipboardStatus::invalidInput};
            // The model accepts every positive finite velocity. add() applies
            // the editor's usual minimum; a clipboard preserves the source
            // value exactly, including valid externally supplied lower values.
            edited.find(id)->velocity = note.velocity;
            edited.find(id)->performance = note.performance;
            edited.find(id)->expression = note.expression;   // MIDI-08 part 2
        }
        if (withControllers && !controls.empty() && !pasteControllers(edited, pattern, insertion))
            return {ClipboardStatus::tooManyPoints};
        if (!edited.valid()) return {ClipboardStatus::invalidInput};
        pattern = edited;
        return {ClipboardStatus::pasted, pasted, pattern.fromTicks(insertion),
                pattern.fromTicks(insertion + extentTicks)};
    }

    // The controller half of a paste, at `insertion` ticks. `existing` is the pattern before the paste: points its
    // notes cover are kept. False when the points do not fit.
    bool pasteControllers(PianoRollPattern& edited, const PianoRollPattern& existing, int insertion) const noexcept {
        std::erase_if(edited.controllers, [&](const MidiControllerPoint& point) {
            if (point.tick <= insertion || point.tick >= insertion + extentTicks
                || std::none_of(controls.begin(), controls.end(), [&](const Control& c) { return c.controller == point.controller; }))
                return false;
            return std::none_of(existing.notes.begin(), existing.notes.end(), [&](const PianoRollNote& note) {
                const int start = PianoRollPattern::toTicks(note.startStep);
                return start <= point.tick && point.tick < start + PianoRollPattern::toTicks(note.lengthSteps);
            });
        });
        const int last = edited.loopSteps * PianoRollPattern::ticksPerStep - 1;
        for (const auto& control : controls) {
            const MidiControllerPoint point{std::min(insertion + control.offsetTicks, last), control.controller, control.value};
            const auto at = std::lower_bound(edited.controllers.begin(), edited.controllers.end(), point.key(),
                [](const auto& p, const auto& key) { return p.key() < key; });
            const bool taken = at != edited.controllers.end() && at->key() == point.key();
            // The point on the block's end never overwrites a value already there.
            if (taken && control.offsetTicks == extentTicks) continue;
            if (!taken && edited.controllers.size() >= PianoRollPattern::maxControllerPoints) return false;
            edited.setControllerPoint(point);
        }
        return true;
    }
private:
    struct Note { int pitch{}, offsetTicks{}, lengthTicks{}; float velocity{}, probability{1.0f}; NoteExpression expression{}; NotePerformance performance{}; };
    struct Control { int offsetTicks{}, controller{}, value{}; };
    // On the heap: up to maxNotes of these is about half a megabyte, and Duplicate holds two clipboards.
    std::vector<Note> notes;
    std::vector<Control> controls;
    int extentTicks{};
};

// Duplicate starts the selected block at the first snap boundary at or after
// its latest end. Relative offsets and lengths stay exact, including sub-step
// timing. A temporary clipboard leaves the editor's copied material intact.
inline ClipboardResult duplicatePianoRollSelection(PianoRollPattern& pattern,
                                                   const PianoRollSelection& selection,
                                                   double gridSteps = 1.0, bool withControllers = true,
                                                   const std::vector<MidiControllerPoint>* points = nullptr,
                                                   PianoRollClipboard* used = nullptr) noexcept {
    if (!std::isfinite(gridSteps) || gridSteps < pattern.timeQuantum || gridSteps > pattern.maxLoopSteps)
        return {ClipboardStatus::invalidInput};
    const int grid = pattern.toTicks(gridSteps);
    if (std::abs(gridSteps * pattern.ticksPerStep - grid) > 1e-7)
        return {ClipboardStatus::invalidInput};
    PianoRollClipboard temporary;
    const auto copied = temporary.copy(pattern, selection, points);
    if (copied.status != ClipboardStatus::copied) return copied;
    const int end = pattern.toTicks(copied.endStep);
    const int insertion = ((end + grid - 1) / grid) * grid;
    if (used != nullptr) *used = temporary;   // the block that goes in, for an owner that keeps the lanes
    return temporary.paste(pattern, pattern.fromTicks(insertion), withControllers);
}
}

#pragma once
#include <vector>
#include "PianoRollSequence.h"
#include "PianoRollScale.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace alien {

// GUI-side selection uses stable note IDs, so changing pitches or chopping one
// note cannot silently select a different note at the same array position.
struct PianoRollSelection {
    std::array<std::uint32_t, PianoRollPattern::maxNotes> ids{};
    std::size_t count{};

    bool contains(std::uint32_t id) const noexcept {
        if (id == 0) return false;
        for (std::size_t i = 0; i < std::min(count, ids.size()); ++i)
            if (ids[i] == id) return true;
        return false;
    }
    bool add(std::uint32_t id) noexcept {
        if (id == 0 || count > ids.size()) return false;
        if (contains(id)) return true;
        if (count == ids.size()) return false;
        ids[count++] = id;
        return true;
    }
    bool remove(std::uint32_t id) noexcept {
        if (count > ids.size()) return false;
        for (std::size_t i = 0; i < std::min(count, ids.size()); ++i) if (ids[i] == id) {
            for (std::size_t j = i + 1; j < std::min(count, ids.size()); ++j) ids[j - 1] = ids[j];
            ids[--count] = 0;
            return true;
        }
        return false;
    }
    bool toggle(std::uint32_t id) noexcept {
        if (contains(id)) { remove(id); return false; }
        return add(id);
    }
    void clear() noexcept { ids = {}; count = 0; }
    void retain(const PianoRollPattern& pattern) noexcept {
        std::size_t destination = 0;
        for (std::size_t i = 0; i < std::min(count, ids.size()); ++i)
            if (pattern.find(ids[i])) ids[destination++] = ids[i];
        for (std::size_t i = destination; i < ids.size(); ++i) ids[i] = 0;
        count = destination;
    }
    void selectAll(const PianoRollPattern& pattern) noexcept {
        clear();
        for (std::size_t i = 0; i < std::min(pattern.notes.size(), pattern.maxNotes); ++i) add(pattern.notes[i].id);
    }
    bool valid() const noexcept {
        if (count > ids.size()) return false;
        for (std::size_t i = 0; i < count; ++i) {
            if (ids[i] == 0) return false;
            for (std::size_t j = 0; j < i; ++j) if (ids[i] == ids[j]) return false;
        }
        return true;
    }
};

inline bool samePianoRollPattern(const PianoRollPattern& a, const PianoRollPattern& b) noexcept {
    if (a.velocityEnvelope != b.velocityEnvelope || a.ccEnvelope != b.ccEnvelope || a.ccController != b.ccController || a.controllers != b.controllers || a.notes.size() != b.notes.size() || a.loopSteps != b.loopSteps || !(a.groove == b.groove) || a.notes.size() > a.maxNotes) return false;
    for (std::size_t i = 0; i < a.notes.size(); ++i) {
        const auto& x = a.notes[i];
        const auto& y = b.notes[i];
        if (x.id != y.id || x.pitch != y.pitch || x.startStep != y.startStep
            || x.lengthSteps != y.lengthSteps || x.velocity != y.velocity
            || x.probability != y.probability || x.performance != y.performance || !(x.expression == y.expression)) return false;
    }
    return true;
}

enum class ProcessingStatus { unchanged, changed, capacityExceeded, invalidInput };
struct ProcessingResult {
    ProcessingStatus status{ProcessingStatus::unchanged};
    PianoRollSelection selection;
    bool changed() const noexcept { return status == ProcessingStatus::changed; }
};

// Times use sixteenth-note steps. One beat is four steps; the editor stores
// 240 ticks per step. Values outside these documented limits are rejected.
struct StrumSettings {
    double delaySteps{0.125};            // 0..4 per note within each chord
    float velocityVariation{0.08f};      // 0..1, additive +/- velocity
    bool descending{};
    std::uint32_t seed{1};
};
struct ChopSettings {
    double divisionSteps{0.25};          // 1/240..256, including a partial tail
    double gate{1.0};                    // 0.05..1 of each fragment's duration
};
struct RandomizeSettings {
    double timingSteps{0.125};           // 0..4, independent +/- note offset
    float velocityVariation{0.08f};      // 0..1, additive +/- velocity
    int pitchSemitones{};               // 0..24, independent +/- semitones
    std::uint32_t seed{1};
};
struct QuantizeSettings {
    double gridSteps{1.0};               // 1/240..256
    double strength{1.0};                // 0..1; zero leaves timing unchanged
    double swing{};                     // 0..0.75, delays odd grid points
};
struct ArpeggiateSettings {
    double rateSteps{1.0};
    double gate{0.8};
    bool descending{};
};
// MIDI-05 Legato: each selected note runs on to the next selected start, less `gapSteps` (0..4).
struct LegatoSettings {
    double gapSteps{};
};
// MIDI-05 Flam: a grace note `beforeSteps` (1 tick..2 steps) ahead of each selected note, `semitones` (-12..12) away,
// at `velocity` (0.05..1) of the note's velocity.
struct FlamSettings {
    double beforeSteps{0.125};
    double velocity{0.6};
    int semitones{};
};
// MIDI-05 Recombine: the selected notes keep their timing and lengths while their pitches (or velocities) are
// shuffled by a seed or rotated `rotate` (1..63) places along the notes in time order.
// MIDI-05 Connect: passing notes every `rateSteps` (1 tick..4 steps) in the gaps between selected notes, at
// `velocity` (0.1..1) of the note before.
struct ConnectSettings {
    double rateSteps{1.0};
    double velocity{0.85};
};
// MIDI-05 Time warp: the selected notes' starts and ends move along a curve between the first selected start and the
// last selected end. `amount` (-1..1) above zero slows down (notes bunch at the start and spread out); below zero speeds up.
struct TimeWarpSettings {
    double amount{0.5};
};
// MIDI-05 Velocity ramp: the selected notes' velocities move in a straight line over time, from `from` at the first
// selected start to `to` at the last (MIDI velocities 1..127). Notes sharing a start get the same velocity.
// MIDI-05 Double: a copy of each selected note `semitones` (-24..24, not 0) away, at `velocity` (0.05..1) of its own.
// MIDI-05 Stretch: selected notes' starts and lengths scale by `factor` (0.25..4) from the first selected start.
struct StretchSettings {
    double factor{2.0};
};
struct DoubleSettings {
    int semitones{12};
    double velocity{0.8};
};
struct VelocityRampSettings {
    int from{40}, to{120};
};
enum class RecombineMode { shufflePitches, rotatePitches, shuffleVelocities };
struct RecombineSettings {
    RecombineMode mode{RecombineMode::shufflePitches};
    int rotate{1};
    std::uint32_t seed{1};
};

namespace piano_roll_processing_detail {
inline bool within(double value, double low, double high) noexcept {
    return std::isfinite(value) && value >= low && value <= high;
}
inline bool validInputs(const PianoRollPattern& pattern, const PianoRollSelection& selection) noexcept {
    return pattern.valid() && selection.valid();
}
inline ProcessingResult result(ProcessingStatus status, const PianoRollPattern& pattern,
                               const PianoRollSelection& selection) noexcept {
    auto retained = selection;
    if (retained.valid()) retained.retain(pattern); else retained.clear();
    return {status, retained};
}
inline ProcessingResult commit(PianoRollPattern& pattern, PianoRollPattern& edited,
                               const PianoRollSelection& selection, bool scaleTimes = false) noexcept {
    followNotes(pattern, edited, scaleTimes);   // PARITY-06: controller lane points go with their notes
    if (!edited.valid()) return result(ProcessingStatus::invalidInput, pattern, selection);
    if (samePianoRollPattern(pattern, edited)) return result(ProcessingStatus::unchanged, pattern, selection);
    pattern = edited;
    return result(ProcessingStatus::changed, pattern, selection);
}
inline int latestStartTicks(const PianoRollPattern& pattern, const PianoRollNote& note) noexcept {
    return pattern.loopSteps * pattern.ticksPerStep - pattern.toTicks(note.lengthSteps);
}
inline void setStart(PianoRollNote& note, int ticks, const PianoRollPattern& pattern) noexcept {
    note.startStep = pattern.fromTicks(std::clamp(ticks, 0, latestStartTicks(pattern, note)));
}
// MIDI-06: scale-step arithmetic in a defined project scale. A pitch's degree is the number of scale tones below it
// (from MIDI 0). A pitch outside the scale is measured from the nearest scale tone (down on a tie) and keeps its
// chromatic offset, so a passing note moves with its neighbour. -1 means past the MIDI range.
inline bool usesScale(const ProjectMusicalScale& context) noexcept {
    return context.defined && context.valid() && context.type != ScaleType::chromatic && scaleMask(context.type) != 0;
}
inline bool inScale(int pitch, const ProjectMusicalScale& context) noexcept {
    return (scaleMask(context.type) >> ((pitch - context.rootPitchClass + 120) % 12)) & 1u;
}
inline int scaleDegree(int tone, const ProjectMusicalScale& context) noexcept {
    int degree = 0;
    for (int p = 0; p < tone; ++p) degree += inScale(p, context) ? 1 : 0;
    return degree;
}
inline int pitchAtDegree(int degree, const ProjectMusicalScale& context) noexcept {
    if (degree < 0) return -1;
    for (int p = 0; p <= 127; ++p) if (inScale(p, context) && degree-- == 0) return p;
    return -1;
}
inline int nearestScaleTone(int pitch, const ProjectMusicalScale& context) noexcept {
    return snapPitchToScale(pitch, ScaleSettings{context.rootPitchClass, context.type});
}
// `pitch` moved by `steps` scale degrees, or -1 past the MIDI range.
inline int shiftInScale(int pitch, int steps, const ProjectMusicalScale& context) noexcept {
    const int tone = nearestScaleTone(pitch, context);
    const int moved = pitchAtDegree(scaleDegree(tone, context) + steps, context);
    const int shifted = moved < 0 ? -1 : moved + (pitch - tone);
    return shifted < 0 || shifted > 127 ? -1 : shifted;
}
inline float velocity(float original, double offset) noexcept {
    return static_cast<float>(std::clamp(static_cast<double>(original) + offset, 1.0 / 127.0, 1.0));
}

// Specified integer operations give the same seed identical results on Windows
// and Linux, independent of standard-library random-distribution algorithms.
class Random {
public:
    explicit Random(std::uint32_t seed) noexcept : state(seed == 0 ? 0x9e3779b9u : seed) {}
    std::uint32_t next() noexcept {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }
    double signedUnit() noexcept { return static_cast<double>(next() >> 8) * (2.0 / 16777215.0) - 1.0; }
    int pitchOffset(int amount) noexcept {
        const auto range = static_cast<std::uint32_t>(2 * amount + 1);
        return static_cast<int>((static_cast<std::uint64_t>(next()) * range) >> 32) - amount;
    }
private:
    std::uint32_t state;
};
}

// Refuse the whole operation at the MIDI boundaries so chord intervals survive.
// Bound the argument before adding it to a pitch, including INT_MIN/INT_MAX.
inline ProcessingResult processTranspose(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                         int semitones) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || semitones < -127 || semitones > 127)
        return result(ProcessingStatus::invalidInput, pattern, selection);
    auto edited = pattern;
    for (std::size_t i = 0; i < edited.notes.size(); ++i) {
        auto& note = edited.notes[i];
        if (!selection.contains(note.id)) continue;
        const int pitch = note.pitch + semitones;
        if (pitch < 0 || pitch > 127) return result(ProcessingStatus::invalidInput, pattern, selection);
        note.pitch = pitch;
    }
    return commit(pattern, edited, selection);
}

// MIDI-08 part 2: the selected notes lose their recorded MPE expression and play as ordinary notes.
inline ProcessingResult processClearExpression(PianoRollPattern& pattern, const PianoRollSelection& selection) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection)) return result(ProcessingStatus::invalidInput, pattern, selection);
    auto edited = pattern;
    for (std::size_t i = 0; i < edited.notes.size(); ++i)
        if (selection.contains(edited.notes[i].id)) edited.notes[i].expression = {};
    return commit(pattern, edited, selection);
}
// MIDI-08 part 4: ready-made MPE shapes drawn onto the selected notes by hand. Each changes one part of a note's
// expression and keeps the rest, so they combine (a swell that also brightens). A note without expression starts
// from a neutral one: full pressure (its ordinary level), no bend, slide in the middle, so it sounds as before.
enum class ExpressionShape { swell, fade, scoop, fall, bendUp, brighten, darken };
inline constexpr int expressionShapeCount = 7;
inline const char* expressionShapeName(ExpressionShape shape) noexcept {
    switch (shape) {
    case ExpressionShape::swell: return "Swell (pressure rises)";
    case ExpressionShape::fade: return "Fade (pressure falls)";
    case ExpressionShape::scoop: return "Scoop up into the note";
    case ExpressionShape::fall: return "Fall off the end";
    case ExpressionShape::bendUp: return "Bend up a whole step";
    case ExpressionShape::brighten: return "Brighten (slide rises)";
    case ExpressionShape::darken: return "Darken (slide falls)";
    }
    return "";
}
inline NoteExpression neutralExpression() noexcept {
    NoteExpression e;
    e.present = true;
    e.pressure.fill(127);
    return e;
}
// `shape` applied to `e` (or to a neutral expression when `e` has none).
inline NoteExpression shapedExpression(NoteExpression e, ExpressionShape shape) noexcept {
    if (!e.present) e = neutralExpression();
    if (e.curveCount != 0) {
        for (int k = 0; k < NoteExpression::points; ++k) {
            const auto value = e.at(static_cast<double>(k) / (NoteExpression::points - 1));
            const auto i = static_cast<std::size_t>(k);
            e.bendCents[i] = static_cast<std::int16_t>(std::lround(value.bendSemitones * 100.0));
            e.pressure[i] = static_cast<std::uint8_t>(std::lround(value.pressure * 127.0));
            e.slide[i] = static_cast<std::uint8_t>(std::lround((value.slide + 1.0) * 63.5));
        }
        e.curveCount = 0;
    }
    constexpr int last = NoteExpression::points - 1;
    for (int k = 0; k <= last; ++k) {
        const auto i = static_cast<std::size_t>(k);
        const double t = static_cast<double>(k) / last;   // 0 at the note's start, 1 at its end
        switch (shape) {
        case ExpressionShape::swell: e.pressure[i] = static_cast<std::uint8_t>(std::lround(24 + 103 * t)); break;
        case ExpressionShape::fade: e.pressure[i] = static_cast<std::uint8_t>(std::lround(127 - 103 * t)); break;
        // A semitone below, reaching the note by a third of the way in.
        case ExpressionShape::scoop: e.bendCents[i] = static_cast<std::int16_t>(k < 3 ? -100 + 50 * k : 0); break;
        // Holds, then drops an octave over the last third.
        case ExpressionShape::fall: e.bendCents[i] = static_cast<std::int16_t>(k < 5 ? 0 : -400 * (k - 4)); break;
        // Holds for the first half, then glides up two semitones (reached three quarters of the way in).
        case ExpressionShape::bendUp: e.bendCents[i] = static_cast<std::int16_t>(k < 4 ? 0 : std::min(200, 67 * (k - 3))); break;
        case ExpressionShape::brighten: e.slide[i] = static_cast<std::uint8_t>(std::lround(64 + 63 * t)); break;
        case ExpressionShape::darken: e.slide[i] = static_cast<std::uint8_t>(std::lround(64 - 64 * t)); break;
        }
    }
    return e;
}
inline ProcessingResult processShapeExpression(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                               ExpressionShape shape) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || static_cast<int>(shape) < 0 || static_cast<int>(shape) >= expressionShapeCount)
        return result(ProcessingStatus::invalidInput, pattern, selection);
    auto edited = pattern;
    for (std::size_t i = 0; i < edited.notes.size(); ++i)
        if (selection.contains(edited.notes[i].id)) edited.notes[i].expression = shapedExpression(edited.notes[i].expression, shape);
    return commit(pattern, edited, selection);
}
// MIDI-08 part 5: draw timestamped MPE expression breakpoints in the Piano Roll's lane.
// A lane value runs from 0 (the lane's bottom) to 1 (its top): pressure 0 - 127, slide 0 - 127, and bend from an
// octave down to an octave up with no bend in the middle. A note without expression starts from the neutral one.
enum class ExpressionLane { pressure, bend, slide };
inline constexpr int expressionLaneBendCents = 1200;
inline double expressionLaneValue(const NoteExpression& expression, ExpressionLane lane, int point) noexcept {
    const auto e = expression.present ? expression : neutralExpression();
    const auto i = static_cast<std::size_t>(std::clamp(point, 0, NoteExpression::points - 1));
    switch (lane) {
    case ExpressionLane::pressure: return e.pressure[i] / 127.0;
    case ExpressionLane::slide: return e.slide[i] / 127.0;
    case ExpressionLane::bend: return std::clamp(0.5 + e.bendCents[i] / (2.0 * expressionLaneBendCents), 0.0, 1.0);
    }
    return 0.0;
}
inline double expressionLaneAt(const NoteExpression& expression, ExpressionLane lane, double fraction) noexcept {
    const auto value = expression.present ? expression.at(fraction) : NoteExpression::Value{0.0, 1.0, 0.0};
    switch (lane) {
    case ExpressionLane::pressure: return value.pressure;
    case ExpressionLane::slide: return (value.slide + 1.0) * 0.5;
    case ExpressionLane::bend: return std::clamp(0.5 + value.bendSemitones / 24.0, 0.0, 1.0);
    }
    return 0.0;
}
inline NoteExpression withExpressionLaneValue(NoteExpression e, ExpressionLane lane, int point, double value) noexcept {
    if (!e.present) e = neutralExpression();
    const auto i = static_cast<std::size_t>(std::clamp(point, 0, NoteExpression::points - 1));
    const double v = std::clamp(std::isfinite(value) ? value : 0.5, 0.0, 1.0);
    switch (lane) {
    case ExpressionLane::pressure: e.pressure[i] = static_cast<std::uint8_t>(std::lround(v * 127.0)); break;
    case ExpressionLane::slide: e.slide[i] = static_cast<std::uint8_t>(std::lround(v * 127.0)); break;
    case ExpressionLane::bend: e.bendCents[i] = static_cast<std::int16_t>(std::lround((v - 0.5) * 2.0 * expressionLaneBendCents)); break;
    }
    return e;
}
inline NoteExpression::CurvePoint expressionCurvePoint(const NoteExpression& e, double fraction) noexcept {
    const auto t = static_cast<std::uint16_t>(std::lround(std::clamp(std::isfinite(fraction) ? fraction : 0.0, 0.0, 1.0) * 65535.0));
    const auto value = e.at(static_cast<double>(t) / 65535.0);
    return {t, static_cast<std::int16_t>(std::lround(value.bendSemitones * 100.0)),
            static_cast<std::uint8_t>(std::lround(value.pressure * 127.0)),
            static_cast<std::uint8_t>(std::lround((value.slide + 1.0) * 63.5))};
}
inline void setExpressionCurveLane(NoteExpression& e, ExpressionLane lane, double fraction, double value) noexcept {
    if (!e.present) e = neutralExpression();
    if (e.curveCount == 0) {
        for (int k = 0; k < NoteExpression::points; ++k)
            e.curve[static_cast<std::size_t>(k)] = expressionCurvePoint(e, static_cast<double>(k) / (NoteExpression::points - 1));
        e.curveCount = NoteExpression::points;
    }
    const auto position = static_cast<std::uint16_t>(std::lround(std::clamp(fraction, 0.0, 1.0) * 65535.0));
    auto replacement = expressionCurvePoint(e, fraction);
    std::size_t at = 0;
    while (at < e.curveCount && e.curve[at].position < position) ++at;
    if (at == e.curveCount || e.curve[at].position != position) {
        if (e.curveCount == NoteExpression::maxCurvePoints) {
            const auto nearest = static_cast<std::size_t>(std::min_element(e.curve.begin(), e.curve.begin() + e.curveCount,
                [position](const auto& a, const auto& b) { return std::abs(int(a.position) - int(position)) < std::abs(int(b.position) - int(position)); }) - e.curve.begin());
            at = nearest;
            replacement.position = e.curve[at].position;
        } else {
            for (std::size_t i = e.curveCount; i > at; --i) e.curve[i] = e.curve[i - 1];
            e.curve[at] = replacement;
            ++e.curveCount;
        }
    }
    auto& p = e.curve[at];
    p.position = replacement.position;
    const double v = std::clamp(std::isfinite(value) ? value : 0.5, 0.0, 1.0);
    switch (lane) {
    case ExpressionLane::pressure: p.pressure = static_cast<std::uint8_t>(std::lround(v * 127.0)); break;
    case ExpressionLane::slide: p.slide = static_cast<std::uint8_t>(std::lround(v * 127.0)); break;
    case ExpressionLane::bend: p.bendCents = static_cast<std::int16_t>(std::lround((v - 0.5) * 2.0 * expressionLaneBendCents)); break;
    }
}
// Draws a straight line from (fromStep, fromValue) to (toStep, toValue) onto the selected notes (every note when
// nothing is selected): each point of theirs the line passes over takes the line's value there, and a note under
// either end has its nearest point set to that end's value, so a click on a note always draws.
inline ProcessingResult processDrawExpression(PianoRollPattern& pattern, const PianoRollSelection& selection, ExpressionLane lane,
                                              double fromStep, double fromValue, double toStep, double toValue) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || static_cast<int>(lane) < 0 || static_cast<int>(lane) > 2
        || !std::isfinite(fromStep) || !std::isfinite(toStep) || !std::isfinite(fromValue) || !std::isfinite(toValue))
        return result(ProcessingStatus::invalidInput, pattern, selection);
    if (fromStep > toStep) { std::swap(fromStep, toStep); std::swap(fromValue, toValue); }
    constexpr int last = NoteExpression::points - 1;
    auto edited = pattern;
    for (std::size_t n = 0; n < edited.notes.size(); ++n) {
        auto& note = edited.notes[n];
        if (selection.count != 0 && !selection.contains(note.id)) continue;
        const double start = note.startStep, length = note.lengthSteps, end = start + length;
        const auto pointAt = [&](int k) { return start + length * k / last; };
        const auto nearest = [&](double step) { return static_cast<int>(std::lround(std::clamp((step - start) / length, 0.0, 1.0) * last)); };
        auto expression = note.expression;
        for (int k = 0; k <= last; ++k) {
            const double at = pointAt(k);
            if (at < fromStep || at > toStep) continue;
            const double t = toStep > fromStep ? (at - fromStep) / (toStep - fromStep) : 1.0;
            expression = withExpressionLaneValue(expression, lane, k, fromValue + (toValue - fromValue) * t);
        }
        if (fromStep >= start && fromStep <= end) expression = withExpressionLaneValue(expression, lane, nearest(fromStep), fromValue);
        if (toStep >= start && toStep <= end) expression = withExpressionLaneValue(expression, lane, nearest(toStep), toValue);
        const double clippedFrom = std::clamp(fromStep, start, end);
        const double clippedTo = std::clamp(toStep, start, end);
        if (clippedFrom <= clippedTo && toStep >= start && fromStep <= end) {
            const auto lineValue = [&](double step) {
                const double t = toStep > fromStep ? (step - fromStep) / (toStep - fromStep) : 1.0;
                return fromValue + (toValue - fromValue) * t;
            };
            setExpressionCurveLane(expression, lane, (clippedFrom - start) / length, lineValue(clippedFrom));
            setExpressionCurveLane(expression, lane, (clippedTo - start) / length, lineValue(clippedTo));
            for (std::size_t k = 0; k < expression.curveCount; ++k) {
                auto& point = expression.curve[k];
                const double at = start + length * point.position / 65535.0;
                if (at < fromStep || at > toStep) continue;
                const double v = std::clamp(lineValue(at), 0.0, 1.0);
                switch (lane) {
                case ExpressionLane::pressure: point.pressure = static_cast<std::uint8_t>(std::lround(v * 127.0)); break;
                case ExpressionLane::slide: point.slide = static_cast<std::uint8_t>(std::lround(v * 127.0)); break;
                case ExpressionLane::bend: point.bendCents = static_cast<std::int16_t>(std::lround((v - 0.5) * 2.0 * expressionLaneBendCents)); break;
                }
            }
        }
        note.expression = expression;
    }
    return commit(pattern, edited, selection);
}
inline bool anyExpression(const PianoRollPattern& pattern, const PianoRollSelection& selection) noexcept {
    for (std::size_t i = 0; i < std::min(pattern.notes.size(), PianoRollPattern::maxNotes); ++i)
        if (pattern.notes[i].expression.present && selection.contains(pattern.notes[i].id)) return true;
    return false;
}

// MIDI-06: move selected notes by whole scale degrees, so a melody stays in key. A note outside the scale keeps its
// chromatic offset from the nearest scale tone below it. Refuse the whole move at the MIDI boundaries, and refuse a
// chromatic or undefined scale (use processTranspose for semitone moves).
inline ProcessingResult processTransposeInScale(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                                int steps, const ProjectMusicalScale& context) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || !usesScale(context) || steps < -127 || steps > 127)
        return result(ProcessingStatus::invalidInput, pattern, selection);
    auto edited = pattern;
    for (std::size_t i = 0; i < edited.notes.size(); ++i) {
        auto& note = edited.notes[i];
        if (!selection.contains(note.id)) continue;
        const int pitch = shiftInScale(note.pitch, steps, context);
        if (pitch < 0) return result(ProcessingStatus::invalidInput, pattern, selection);
        note.pitch = pitch;
    }
    return commit(pattern, edited, selection);
}

// Split only selected notes that strictly cross the cursor. Keep the original
// id on the left, allocate a fresh id on the right, and select both halves.
inline ProcessingResult processSplit(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                    double cursorStep) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || !within(cursorStep, 0, pattern.loopSteps))
        return result(ProcessingStatus::invalidInput, pattern, selection);
    const int cursor = pattern.toTicks(cursorStep);
    const auto crosses = [&](const PianoRollNote& note) {
        const int start = pattern.toTicks(note.startStep);
        return selection.contains(note.id) && start < cursor
            && cursor < start + pattern.toTicks(note.lengthSteps);
    };
    std::size_t required = 0;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) required += crosses(pattern.notes[i]) ? 1 : 0;
    if (required > pattern.maxNotes - pattern.notes.size())
        return result(ProcessingStatus::capacityExceeded, pattern, selection);
    if (required == 0) return result(ProcessingStatus::unchanged, pattern, selection);
    auto edited = pattern;
    auto selected = selection;
    selected.retain(pattern);
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) {
        const auto& note = pattern.notes[i];
        if (!crosses(note)) continue;
        const int start = pattern.toTicks(note.startStep);
        const int end = start + pattern.toTicks(note.lengthSteps);
        edited.find(note.id)->lengthSteps = pattern.fromTicks(cursor - start);
        const auto id = edited.add(note.pitch, pattern.fromTicks(cursor), pattern.fromTicks(end - cursor),
                                   note.velocity, note.probability);
        if (id == 0 || !selected.add(id)) return result(ProcessingStatus::capacityExceeded, pattern, selection);
        // Splitting changes time, not expression. add() applies the editor's
        // creation minimum, but valid saved/external velocities may be lower.
        edited.find(id)->velocity = note.velocity;
        edited.find(id)->performance = note.performance;
    }
    return commit(pattern, edited, selected);
}

inline ProcessingResult processStrum(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                    const StrumSettings& settings = {}) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || !within(settings.delaySteps, 0, 4)
        || !within(settings.velocityVariation, 0, 1))
        return result(ProcessingStatus::invalidInput, pattern, selection);
    if (settings.delaySteps == 0 && settings.velocityVariation == 0)
        return result(ProcessingStatus::unchanged, pattern, selection);
    auto edited = pattern;
    std::array<std::size_t, PianoRollPattern::maxNotes> indices{};
    std::size_t count = 0;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i)
        if (selection.contains(pattern.notes[i].id)) indices[count++] = i;
    std::sort(indices.begin(), indices.begin() + static_cast<std::ptrdiff_t>(count),
        [&](std::size_t a, std::size_t b) {
            const auto& x = pattern.notes[a]; const auto& y = pattern.notes[b];
            if (x.startStep != y.startStep) return x.startStep < y.startStep;
            if (x.pitch != y.pitch) return settings.descending ? x.pitch > y.pitch : x.pitch < y.pitch;
            return x.id < y.id;
        });
    Random random(settings.seed);
    const int delay = pattern.toTicks(settings.delaySteps);
    int chordStart = -1, rank = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto index = indices[i];
        const auto& original = pattern.notes[index];
        const int onset = pattern.toTicks(original.startStep);
        if (onset != chordStart) { chordStart = onset; rank = 0; }
        auto& note = edited.notes[index];
        if (delay > 0) setStart(note, onset + rank * delay, edited);
        ++rank;
        if (settings.velocityVariation > 0)
            note.velocity = velocity(original.velocity, random.signedUnit() * settings.velocityVariation);
    }
    return commit(pattern, edited, selection);
}

inline ProcessingResult processChop(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                   const ChopSettings& settings = {}) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || !within(settings.divisionSteps, pattern.timeQuantum, 256)
        || !within(settings.gate, 0.05, 1))
        return result(ProcessingStatus::invalidInput, pattern, selection);
    const int division = pattern.toTicks(settings.divisionSteps);
    std::size_t required = pattern.notes.size();
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const int length = pattern.toTicks(pattern.notes[i].lengthSteps);
        const auto fragments = static_cast<std::size_t>((length + division - 1) / division);
        if (fragments - 1 > pattern.maxNotes - required)
            return result(ProcessingStatus::capacityExceeded, pattern, selection);
        required += fragments - 1;
    }
    auto edited = pattern;
    auto selected = selection;
    selected.retain(pattern);
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const auto& original = pattern.notes[i];
        const int length = pattern.toTicks(original.lengthSteps);
        const int onset = pattern.toTicks(original.startStep);
        for (int offset = 0; offset < length; offset += division) {
            const int extent = std::min(division, length - offset);
            const int gated = std::clamp(static_cast<int>(std::lround(extent * settings.gate)), 1, extent);
            if (offset == 0) {
                edited.find(original.id)->lengthSteps = pattern.fromTicks(gated);
            } else {
                const auto id = edited.add(original.pitch, pattern.fromTicks(onset + offset),
                                           pattern.fromTicks(gated), original.velocity, original.probability);
                if (id == 0 || !selected.add(id))
                    return result(ProcessingStatus::capacityExceeded, pattern, selection);
                // Chop changes timing/gate, not the source note's expression.
                // Preserve valid velocities below add()'s creation minimum.
                edited.find(id)->velocity = original.velocity;
                edited.find(id)->performance = original.performance;
            }
        }
    }
    return commit(pattern, edited, selected);
}

// `stepClasses`, when given, holds for each whole step of the loop the pitch classes a note starting there must keep to
// (INTEL-01: the Song chord there); a step with none (0) falls back to `scale`.
inline ProcessingResult processRandomize(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                        const RandomizeSettings& settings = {}, ProjectMusicalScale scale = {},
                                        const std::vector<std::uint16_t>* stepClasses = nullptr) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || !within(settings.timingSteps, 0, 4)
        || !within(settings.velocityVariation, 0, 1) || settings.pitchSemitones < 0 || settings.pitchSemitones > 24
        || (scale.defined && !scale.valid()))
        return result(ProcessingStatus::invalidInput, pattern, selection);
    if (settings.timingSteps == 0 && settings.velocityVariation == 0 && settings.pitchSemitones == 0)
        return result(ProcessingStatus::unchanged, pattern, selection);
    auto edited = pattern;
    Random random(settings.seed);
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const auto& original = pattern.notes[i];
        auto& note = edited.notes[i];
        const double timing = random.signedUnit() * settings.timingSteps * pattern.ticksPerStep;
        const double variation = random.signedUnit() * settings.velocityVariation;
        const int pitch = random.pitchOffset(settings.pitchSemitones);
        if (settings.timingSteps > 0)
            setStart(note, pattern.toTicks(original.startStep) + static_cast<int>(std::lround(timing)), edited);
        if (settings.velocityVariation > 0) note.velocity = velocity(original.velocity, variation);
        if (settings.pitchSemitones == 0) continue;
        const int proposed = std::clamp(original.pitch + pitch, 0, 127);
        const auto stepIndex = static_cast<std::size_t>(std::max(0.0, std::floor(original.startStep)));
        const std::uint16_t classes = stepClasses != nullptr && stepIndex < stepClasses->size() ? (*stepClasses)[stepIndex] : 0;
        if (!scale.defined && classes == 0) {
            note.pitch = proposed;
            continue;
        }
        const ScaleSettings key{scale.rootPitchClass, scale.type};
        const auto allowed = [&](int candidate) { return classes != 0 ? ((classes >> (candidate % 12)) & 1u) != 0 : isPitchInScale(candidate, key); };
        const int low = std::max(0, original.pitch - settings.pitchSemitones);
        const int high = std::min(127, original.pitch + settings.pitchSemitones);
        int closest = high - low + 1;
        for (int candidate = low; candidate <= high; ++candidate) {
            const int distance = std::abs(candidate - proposed);
            if (distance < closest && allowed(candidate)) {
                note.pitch = candidate;
                closest = distance;
            }
        }
    }
    return commit(pattern, edited, selection);
}

inline ProcessingResult processQuantize(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                       const QuantizeSettings& settings = {}) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || !within(settings.gridSteps, pattern.timeQuantum, 256)
        || !within(settings.strength, 0, 1) || !within(settings.swing, 0, 0.75))
        return result(ProcessingStatus::invalidInput, pattern, selection);
    if (settings.strength == 0) return result(ProcessingStatus::unchanged, pattern, selection);
    auto edited = pattern;
    const int grid = pattern.toTicks(settings.gridSteps);
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const auto& original = pattern.notes[i];
        const int onset = pattern.toTicks(original.startStep);
        const int nearestStraight = onset / grid;
        int closest = 0;
        int distance = std::numeric_limits<int>::max();
        for (int point = std::max(0, nearestStraight - 2); point <= nearestStraight + 2; ++point) {
            const double swung = point * grid + ((point % 2) != 0 ? grid * settings.swing : 0.0);
            // Pick the nearest real grid point before the final duration-safe
            // clamp. Clamping every candidate would invent an off-grid point
            // at the note's current/latest legal start and prevent snapping.
            const int target = static_cast<int>(std::lround(swung));
            const int candidateDistance = std::abs(target - onset);
            if (candidateDistance < distance || (candidateDistance == distance && target < closest)) {
                closest = target;
                distance = candidateDistance;
            }
        }
        const int blended = onset + static_cast<int>(std::lround((closest - onset) * settings.strength));
        setStart(edited.notes[i], blended, edited);
    }
    return commit(pattern, edited, selection);
}

inline ProcessingResult processInvertChord(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                           bool downward) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection)) return result(ProcessingStatus::invalidInput, pattern, selection);
    auto edited = pattern;
    std::array<int, PianoRollPattern::maxNotes> onsets{};
    std::size_t onsetCount = 0;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const int onset = pattern.toTicks(pattern.notes[i].startStep);
        if (std::find(onsets.begin(), onsets.begin() + static_cast<std::ptrdiff_t>(onsetCount), onset)
            == onsets.begin() + static_cast<std::ptrdiff_t>(onsetCount)) onsets[onsetCount++] = onset;
    }
    for (std::size_t onsetIndex = 0; onsetIndex < onsetCount; ++onsetIndex) {
        std::size_t chosen = pattern.maxNotes, members = 0;
        for (std::size_t i = 0; i < pattern.notes.size(); ++i)
            if (selection.contains(pattern.notes[i].id)
                && pattern.toTicks(pattern.notes[i].startStep) == onsets[onsetIndex]) {
                ++members;
                if (chosen == pattern.maxNotes || (downward ? pattern.notes[i].pitch > pattern.notes[chosen].pitch
                                                             : pattern.notes[i].pitch < pattern.notes[chosen].pitch))
                    chosen = i;
            }
        if (members < 2) continue;
        const int pitch = pattern.notes[chosen].pitch + (downward ? -12 : 12);
        if (pitch >= 0 && pitch <= 127) edited.notes[chosen].pitch = pitch;
    }
    return commit(pattern, edited, selection);
}

inline ProcessingResult processReverse(PianoRollPattern& pattern, const PianoRollSelection& selection) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection)) return result(ProcessingStatus::invalidInput, pattern, selection);
    int first = pattern.loopSteps * pattern.ticksPerStep, last = 0;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const auto& note = pattern.notes[i];
        const int start = pattern.toTicks(note.startStep);
        first = std::min(first, start);
        last = std::max(last, start + pattern.toTicks(note.lengthSteps));
    }
    auto edited = pattern;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const auto& note = pattern.notes[i];
        const int reversed = first + last - pattern.toTicks(note.startStep) - pattern.toTicks(note.lengthSteps);
        setStart(edited.notes[i], reversed, edited);
    }
    return commit(pattern, edited, selection);
}

inline ProcessingResult processArpeggiate(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                          const ArpeggiateSettings& settings = {}) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || !within(settings.rateSteps, pattern.timeQuantum, 16)
        || !within(settings.gate, 0.05, 1)) return result(ProcessingStatus::invalidInput, pattern, selection);
    auto edited = pattern;
    std::array<std::size_t, PianoRollPattern::maxNotes> indices{};
    std::size_t count = 0;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i)
        if (selection.contains(pattern.notes[i].id)) indices[count++] = i;
    std::sort(indices.begin(), indices.begin() + static_cast<std::ptrdiff_t>(count),
        [&](std::size_t a, std::size_t b) {
            const auto& x = pattern.notes[a]; const auto& y = pattern.notes[b];
            if (x.startStep != y.startStep) return x.startStep < y.startStep;
            if (x.pitch != y.pitch) return settings.descending ? x.pitch > y.pitch : x.pitch < y.pitch;
            return x.id < y.id;
        });
    const int rate = pattern.toTicks(settings.rateSteps);
    const int length = std::max(1, static_cast<int>(std::lround(rate * settings.gate)));
    for (std::size_t first = 0; first < count;) {
        const int groupStart = pattern.toTicks(pattern.notes[indices[first]].startStep);
        std::size_t end = first + 1;
        while (end < count && pattern.toTicks(pattern.notes[indices[end]].startStep) == groupStart) ++end;
        if (end - first >= 2) for (std::size_t item = first; item < end; ++item) {
            const auto index = indices[item];
            const int target = std::min(groupStart + static_cast<int>(item - first) * rate,
                                        pattern.loopSteps * pattern.ticksPerStep - 1);
            auto& note = edited.notes[index];
            note.lengthSteps = pattern.fromTicks(std::min(length,
                pattern.loopSteps * pattern.ticksPerStep - target));
            setStart(note, target, edited);
        }
        first = end;
    }
    return commit(pattern, edited, selection);
}

// MIDI-05 Legato: each selected note is lengthened or shortened to end `gapSteps` before the next later start among
// the selected notes (notes sharing a start, a chord, all run on to the same next start). Notes at the last selected
// start keep their length. A gap as long as the distance leaves the shortest note (one tick) rather than none.
inline ProcessingResult processLegato(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                      const LegatoSettings& settings = {}) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || !within(settings.gapSteps, 0, 4))
        return result(ProcessingStatus::invalidInput, pattern, selection);
    std::array<int, PianoRollPattern::maxNotes> starts{};
    std::size_t count = 0;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i)
        if (selection.contains(pattern.notes[i].id)) starts[count++] = pattern.toTicks(pattern.notes[i].startStep);
    std::sort(starts.begin(), starts.begin() + static_cast<std::ptrdiff_t>(count));
    const int gap = pattern.toTicks(settings.gapSteps);
    auto edited = pattern;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const int start = pattern.toTicks(pattern.notes[i].startStep);
        const auto later = std::upper_bound(starts.begin(), starts.begin() + static_cast<std::ptrdiff_t>(count), start);
        if (later == starts.begin() + static_cast<std::ptrdiff_t>(count)) continue;
        edited.notes[i].lengthSteps = pattern.fromTicks(std::max(1, *later - start - gap));
    }
    return commit(pattern, edited, selection);
}


// MIDI-05 Flam: adds a grace note just before each selected note, ending where the note starts. Selected notes too
// close to the clip start for one are skipped. A grace pitch outside MIDI range refuses the whole operation, and the
// clip note limit refuses it before anything changes. The selection stays on the original notes.
inline ProcessingResult processFlam(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                    const FlamSettings& settings = {}) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || !within(settings.beforeSteps, pattern.timeQuantum, 2)
        || !within(settings.velocity, 0.05, 1) || settings.semitones < -12 || settings.semitones > 12)
        return result(ProcessingStatus::invalidInput, pattern, selection);
    const int before = pattern.toTicks(settings.beforeSteps);
    std::size_t added = 0;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const auto& note = pattern.notes[i];
        if (pattern.toTicks(note.startStep) < before) continue;
        const int pitch = note.pitch + settings.semitones;
        if (pitch < 0 || pitch > 127) return result(ProcessingStatus::invalidInput, pattern, selection);
        ++added;
    }
    if (added == 0) return result(ProcessingStatus::unchanged, pattern, selection);
    if (added > pattern.maxNotes - pattern.notes.size()) return result(ProcessingStatus::capacityExceeded, pattern, selection);
    auto edited = pattern;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const auto& note = pattern.notes[i];
        const int onset = pattern.toTicks(note.startStep);
        if (onset < before) continue;
        const auto id = edited.add(note.pitch + settings.semitones, pattern.fromTicks(onset - before),
                                   pattern.fromTicks(before), note.velocity, note.probability);
        if (id == 0) return result(ProcessingStatus::capacityExceeded, pattern, selection);
        edited.find(id)->velocity = velocity(static_cast<float>(note.velocity * settings.velocity), 0);
    }
    return commit(pattern, edited, selection);
}


// MIDI-05 Recombine: the selected notes, in time order (then pitch, then ID), trade pitches or velocities among
// themselves. Shuffle is a seeded Fisher-Yates permutation (the same seed and notes give the same result); Rotate
// moves each pitch `rotate` notes later, the last ones wrapping to the start. Timing, lengths and chance are kept.
inline ProcessingResult processRecombine(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                         const RecombineSettings& settings = {}) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || settings.rotate < 1 || settings.rotate > 63
        || static_cast<int>(settings.mode) < 0 || static_cast<int>(settings.mode) > 2)
        return result(ProcessingStatus::invalidInput, pattern, selection);
    std::array<std::size_t, PianoRollPattern::maxNotes> indices{};
    std::size_t count = 0;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i)
        if (selection.contains(pattern.notes[i].id)) indices[count++] = i;
    if (count < 2) return result(ProcessingStatus::unchanged, pattern, selection);
    std::sort(indices.begin(), indices.begin() + static_cast<std::ptrdiff_t>(count),
        [&](std::size_t a, std::size_t b) {
            const auto& x = pattern.notes[a]; const auto& y = pattern.notes[b];
            if (x.startStep != y.startStep) return x.startStep < y.startStep;
            if (x.pitch != y.pitch) return x.pitch < y.pitch;
            return x.id < y.id;
        });
    std::array<std::size_t, PianoRollPattern::maxNotes> source{};   // note i takes its value from note source[i]
    for (std::size_t i = 0; i < count; ++i) source[i] = i;
    if (settings.mode == RecombineMode::rotatePitches) {
        const auto shift = static_cast<std::size_t>(settings.rotate) % count;
        for (std::size_t i = 0; i < count; ++i) source[i] = (i + count - shift) % count;
    } else {
        Random random(settings.seed);
        for (std::size_t i = count - 1; i > 0; --i)
            std::swap(source[i], source[static_cast<std::size_t>((static_cast<std::uint64_t>(random.next()) * (i + 1)) >> 32)]);
    }
    auto edited = pattern;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& from = pattern.notes[indices[source[i]]];
        auto& note = edited.notes[indices[i]];
        if (settings.mode == RecombineMode::shuffleVelocities) note.velocity = from.velocity;
        else note.pitch = from.pitch;
    }
    return commit(pattern, edited, selection);
}


// MIDI-05 Connect: fills each gap between one selected start and the next with passing notes, one every `rateSteps`
// from where the earlier notes end, stepping in even pitch steps from the earlier (top) note toward the later (top)
// note. With a project scale given, each passing pitch moves to the nearest pitch of the scale (the lower on a tie).
// Each lasts 90% of the rate (at least one tick) and plays at `velocity` of the note before it. A gap shorter than the
// rate is left as it is. The new notes join the selection; the clip note limit refuses everything before any change.
inline ProcessingResult processConnect(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                       const ConnectSettings& settings = {}, const ProjectMusicalScale& context = {}) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || !within(settings.rateSteps, pattern.timeQuantum, 4)
        || !within(settings.velocity, 0.1, 1)) return result(ProcessingStatus::invalidInput, pattern, selection);
    struct Group { int start{}, end{}, pitch{-1}; float velocity{}; };
    std::array<Group, PianoRollPattern::maxNotes> groups{};
    std::size_t count = 0;
    std::array<std::size_t, PianoRollPattern::maxNotes> indices{};
    std::size_t selected = 0;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) indices[selected++] = i;
    std::sort(indices.begin(), indices.begin() + static_cast<std::ptrdiff_t>(selected), [&](std::size_t a, std::size_t b) {
        return pattern.toTicks(pattern.notes[a].startStep) < pattern.toTicks(pattern.notes[b].startStep);
    });
    for (std::size_t k = 0; k < selected; ++k) {
        const auto& note = pattern.notes[indices[k]];
        const int start = pattern.toTicks(note.startStep), end = start + pattern.toTicks(note.lengthSteps);
        if (count == 0 || groups[count - 1].start != start) groups[count++] = {start, end, note.pitch, note.velocity};
        auto& group = groups[count - 1];
        group.end = std::max(group.end, end);
        if (note.pitch > group.pitch) { group.pitch = note.pitch; group.velocity = note.velocity; }
    }
    std::uint16_t scale = 0;
    if (context.defined && context.valid()) {
        const auto mask = scaleMask(context.type);
        for (int interval = 0; interval < 12; ++interval)
            if (mask & (1u << interval)) scale = static_cast<std::uint16_t>(scale | (1u << ((context.rootPitchClass + interval) % 12)));
    }
    const int rate = pattern.toTicks(settings.rateSteps);
    const int length = std::max(1, static_cast<int>(std::lround(rate * 0.9)));
    std::size_t added = 0;
    for (std::size_t g = 0; g + 1 < count; ++g)
        if (groups[g + 1].start > groups[g].end) added += static_cast<std::size_t>((groups[g + 1].start - groups[g].end) / rate);
    if (added == 0) return result(ProcessingStatus::unchanged, pattern, selection);
    if (added > pattern.maxNotes - pattern.notes.size()) return result(ProcessingStatus::capacityExceeded, pattern, selection);
    auto edited = pattern;
    auto grown = selection;
    grown.retain(pattern);
    for (std::size_t g = 0; g + 1 < count; ++g) {
        const auto& from = groups[g]; const auto& to = groups[g + 1];
        if (to.start <= from.end) continue;
        const int notes = (to.start - from.end) / rate;
        for (int j = 0; j < notes; ++j) {
            int pitch = static_cast<int>(std::lround(from.pitch + (to.pitch - from.pitch) * static_cast<double>(j + 1) / (notes + 1)));
            if (scale != 0) {
                int best = -1;
                for (int p = std::max(0, pitch - 6); p <= std::min(127, pitch + 6); ++p)
                    if (((scale >> (p % 12)) & 1u) != 0 && (best < 0 || std::abs(p - pitch) < std::abs(best - pitch))) best = p;
                if (best >= 0) pitch = best;
            }
            const auto id = edited.add(std::clamp(pitch, 0, 127), pattern.fromTicks(from.end + j * rate), pattern.fromTicks(length), from.velocity);
            if (id == 0 || !grown.add(id)) return result(ProcessingStatus::capacityExceeded, pattern, selection);
            edited.find(id)->velocity = velocity(static_cast<float>(from.velocity * settings.velocity), 0);
        }
    }
    if (!edited.valid()) return result(ProcessingStatus::invalidInput, pattern, selection);
    pattern = edited;
    return {ProcessingStatus::changed, grown};
}

// MIDI-05 Time warp: each selected note's start and end, as a fraction x of the span from the first selected start to
// the last selected end, move to x^(4^amount) of it, so the first start and the last end stay put and the order of
// notes is kept. Notes keep at least one tick. Unselected notes are untouched; amount zero changes nothing.
inline ProcessingResult processTimeWarp(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                        const TimeWarpSettings& settings = {}) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || !within(settings.amount, -1, 1))
        return result(ProcessingStatus::invalidInput, pattern, selection);
    int first = 0, last = 0; bool any = false;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const int start = pattern.toTicks(pattern.notes[i].startStep);
        const int end = start + pattern.toTicks(pattern.notes[i].lengthSteps);
        first = any ? std::min(first, start) : start; last = any ? std::max(last, end) : end; any = true;
    }
    if (!any || last <= first || settings.amount == 0) return result(ProcessingStatus::unchanged, pattern, selection);
    const double exponent = std::pow(4.0, settings.amount), span = last - first;
    const auto warp = [&](int ticks) {
        return first + static_cast<int>(std::lround(span * std::pow((ticks - first) / span, exponent)));
    };
    auto edited = pattern;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const int start = pattern.toTicks(pattern.notes[i].startStep);
        const int end = start + pattern.toTicks(pattern.notes[i].lengthSteps);
        const int warpedStart = warp(start);
        auto& note = edited.notes[i];
        note.lengthSteps = pattern.fromTicks(std::max(1, warp(end) - warpedStart));
        setStart(note, warpedStart, pattern);
    }
    return commit(pattern, edited, selection, true);
}


// MIDI-05 Velocity ramp: each selected note's velocity is `from` + (`to` - `from`) times how far its start lies between
// the first and the last selected start. Timing, pitch and unselected notes are untouched. Selected notes that all
// start together have no ramp to follow and are left unchanged.
inline ProcessingResult processVelocityRamp(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                            const VelocityRampSettings& settings = {}) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || settings.from < 1 || settings.from > 127 || settings.to < 1 || settings.to > 127)
        return result(ProcessingStatus::invalidInput, pattern, selection);
    int first = 0, last = 0; bool any = false;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const int start = pattern.toTicks(pattern.notes[i].startStep);
        first = any ? std::min(first, start) : start; last = any ? std::max(last, start) : start; any = true;
    }
    if (!any || last <= first) return result(ProcessingStatus::unchanged, pattern, selection);
    auto edited = pattern;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const double fraction = static_cast<double>(pattern.toTicks(pattern.notes[i].startStep) - first) / (last - first);
        const long level = std::lround(settings.from + (settings.to - settings.from) * fraction);
        edited.notes[i].velocity = static_cast<float>(std::clamp(level, 1L, 127L)) / 127.0f;
    }
    return commit(pattern, edited, selection);
}

// MIDI-05 Pitch mirror: the selected notes flip upside down around the middle of their own pitch range, so the highest
// and the lowest selected pitches swap and every interval turns the other way. Timing, velocity and unselected notes
// are untouched; the result always stays within the selection's range, so it never leaves 0..127. A selection at one
// pitch has nothing to flip.
//
// MIDI-06: with a defined project `context`, the flip counts scale steps instead of semitones, so notes in the key stay
// in the key. A note outside the scale flips with its nearest scale tone, and its chromatic offset turns the other way.
inline ProcessingResult processPitchMirror(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                           const ProjectMusicalScale& context = {}) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection)) return result(ProcessingStatus::invalidInput, pattern, selection);
    int low = 127, high = 0;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        low = std::min(low, pattern.notes[i].pitch); high = std::max(high, pattern.notes[i].pitch);
    }
    if (high <= low) return result(ProcessingStatus::unchanged, pattern, selection);
    auto edited = pattern;
    const bool scaled = usesScale(context);
    const int degrees = scaled ? scaleDegree(nearestScaleTone(low, context), context) + scaleDegree(nearestScaleTone(high, context), context) : 0;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const int pitch = pattern.notes[i].pitch;
        if (!scaled) { edited.notes[i].pitch = low + high - pitch; continue; }
        const int tone = nearestScaleTone(pitch, context);
        const int mirrored = pitchAtDegree(degrees - scaleDegree(tone, context), context);
        const int flipped = mirrored < 0 ? -1 : mirrored - (pitch - tone);
        if (flipped < 0 || flipped > 127) return result(ProcessingStatus::invalidInput, pattern, selection);
        edited.notes[i].pitch = flipped;
    }
    return commit(pattern, edited, selection);
}

// MIDI-05 Double: each selected note gains a copy `semitones` away, with the same start, length and chance and a
// share of its velocity. A copy that would land on a note already there (same pitch and start) is skipped, so doubling
// twice adds nothing. Copies outside the MIDI pitch range refuse the whole edit. The selection stays on the originals.
//
// MIDI-06: with a defined project `context`, `semitones` counts scale steps instead (2 is a third, 5 a sixth, 7 an
// octave in a seven-note scale), so each copy is the harmony the key gives that note: a diatonic harmonizer.
inline ProcessingResult processDouble(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                      const DoubleSettings& settings = {}, const ProjectMusicalScale& context = {}) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || settings.semitones == 0 || settings.semitones < -24 || settings.semitones > 24
        || !within(settings.velocity, 0.05, 1))
        return result(ProcessingStatus::invalidInput, pattern, selection);
    const auto occupied = [](const PianoRollPattern& p, int pitch, int start) noexcept {
        for (std::size_t j = 0; j < p.notes.size(); ++j)
            if (p.notes[j].pitch == pitch && p.toTicks(p.notes[j].startStep) == start) return true;
        return false;
    };
    auto edited = pattern;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const auto note = pattern.notes[i];
        const int pitch = usesScale(context) ? shiftInScale(note.pitch, settings.semitones, context) : note.pitch + settings.semitones;
        if (pitch < 0 || pitch > 127) return result(ProcessingStatus::invalidInput, pattern, selection);
        if (occupied(edited, pitch, pattern.toTicks(note.startStep))) continue;
        if (edited.notes.size() >= edited.maxNotes) return result(ProcessingStatus::capacityExceeded, pattern, selection);
        const auto id = edited.add(pitch, note.startStep, note.lengthSteps, note.velocity, note.probability);
        if (id == 0) return result(ProcessingStatus::capacityExceeded, pattern, selection);
        edited.find(id)->velocity = velocity(static_cast<float>(note.velocity * settings.velocity), 0);
        edited.find(id)->performance = note.performance;
    }
    return commit(pattern, edited, selection);
}

// MIDI-05 Stretch: each selected note's distance from the first selected start and its length are multiplied by
// `factor`, so 2 plays the passage at half time and 0.5 at double time. Notes keep at least one tick. Pitch, velocity
// and unselected notes are untouched. A note that would end past the clip refuses the whole edit as invalid input
// (nothing is cut).
inline ProcessingResult processStretch(PianoRollPattern& pattern, const PianoRollSelection& selection,
                                       const StretchSettings& settings = {}) noexcept {
    using namespace piano_roll_processing_detail;
    if (!validInputs(pattern, selection) || !within(settings.factor, 0.25, 4))
        return result(ProcessingStatus::invalidInput, pattern, selection);
    int first = 0; bool any = false;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const int start = pattern.toTicks(pattern.notes[i].startStep);
        first = any ? std::min(first, start) : start; any = true;
    }
    if (!any || settings.factor == 1) return result(ProcessingStatus::unchanged, pattern, selection);
    const int clipEnd = pattern.loopSteps * pattern.ticksPerStep;
    auto edited = pattern;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) if (selection.contains(pattern.notes[i].id)) {
        const int start = pattern.toTicks(pattern.notes[i].startStep);
        const int length = pattern.toTicks(pattern.notes[i].lengthSteps);
        const int stretchedStart = first + static_cast<int>(std::lround((start - first) * settings.factor));
        const int stretchedLength = std::max(1, static_cast<int>(std::lround(length * settings.factor)));
        if (stretchedStart + stretchedLength > clipEnd) return result(ProcessingStatus::invalidInput, pattern, selection);
        auto& note = edited.notes[i];
        note.startStep = pattern.fromTicks(stretchedStart);
        note.lengthSteps = pattern.fromTicks(stretchedLength);
    }
    return commit(pattern, edited, selection, true);
}
}

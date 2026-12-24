#pragma once
#include "ClipEnvelope.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <charconv>
#include <optional>
#include <string_view>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

namespace alien {
// MIDI-08 part 2: a note's recorded MPE expression. Legacy projects use `points` evenly spaced values;
// detailed curves add up to maxCurvePoints timestamped breakpoints. Bend is in cents (up to 48 semitones either way), pressure 0..127
// and slide (CC 74) 0..127 with 64 in the middle. `present` false means the note carries none (an ordinary note).
// Trivially copyable and fixed in size, so a clip carrying it is still copied to the audio thread as before.
struct NoteExpression {
    static constexpr int points = 8, maxBendCents = 4800;
    static constexpr std::size_t maxCurvePoints = 32;
    struct CurvePoint {
        std::uint16_t position{}; // normalized 0..65535 note fraction
        std::int16_t bendCents{};
        std::uint8_t pressure{}, slide{64};
        bool operator==(const CurvePoint&) const = default;
    };
    std::array<std::int16_t, points> bendCents{};
    std::array<std::uint8_t, points> pressure{};
    std::array<std::uint8_t, points> slide{64, 64, 64, 64, 64, 64, 64, 64};
    std::array<CurvePoint, maxCurvePoints> curve{};
    std::uint16_t curveCount{};
    bool present{};

    struct Value { double bendSemitones{}, pressure{}, slide{}; };   // pressure 0..1, slide -1..1
    bool valid() const noexcept {
        if (curveCount > maxCurvePoints || (curveCount != 0 && curveCount < 2)) return false;
        for (std::size_t i = 0; i < curveCount; ++i) {
            const auto& p = curve[i];
            if (p.bendCents < -maxBendCents || p.bendCents > maxBendCents || p.pressure > 127 || p.slide > 127
                || (i != 0 && curve[i - 1].position >= p.position)) return false;
        }
        for (int i = 0; i < points; ++i) {
            const auto k = static_cast<std::size_t>(i);
            if (bendCents[k] < -maxBendCents || bendCents[k] > maxBendCents || pressure[k] > 127 || slide[k] > 127) return false;
        }
        return true;
    }
    // The value `fraction` (0 = the note's start, 1 = its end) of the way through the note, joining points with
    // straight lines. Allocation-free; safe on the audio thread.
    Value at(double fraction) const noexcept {
        if (curveCount >= 2) {
            const double x = std::clamp(std::isfinite(fraction) ? fraction : 0.0, 0.0, 1.0) * 65535.0;
            std::size_t hi = 1;
            while (hi + 1 < curveCount && curve[hi].position < x) ++hi;
            const auto& a = curve[hi - 1];
            const auto& b = curve[hi];
            const double t = b.position == a.position ? 0.0 : std::clamp((x - a.position) / (b.position - a.position), 0.0, 1.0);
            auto mix = [t](double p, double q) { return p + (q - p) * t; };
            return {mix(a.bendCents, b.bendCents) / 100.0, mix(a.pressure, b.pressure) / 127.0,
                    std::clamp((mix(a.slide, b.slide) - 64.0) / 63.0, -1.0, 1.0)};
        }
        const double x = std::clamp(std::isfinite(fraction) ? fraction : 0.0, 0.0, 1.0) * (points - 1);
        const int i = std::min(static_cast<int>(x), points - 2);
        const double t = x - i;
        const auto a = static_cast<std::size_t>(i), b = a + 1;
        auto mix = [t](double p, double q) { return p + (q - p) * t; };
        return {mix(bendCents[a], bendCents[b]) / 100.0, mix(pressure[a], pressure[b]) / 127.0,
                std::clamp((mix(slide[a], slide[b]) - 64.0) / 63.0, -1.0, 1.0)};
    }
    bool operator==(const NoteExpression&) const = default;
};

struct NotePerformance {
    int channel{}; // 0: existing track route; 1..16: explicit MIDI channel / colour
    int velocityDeviation{}; // +/- MIDI velocity units
    bool portamento{};
    std::int8_t keySwitch{-1}; // REQ-10: articulation; -1 sends none. One byte, in the padding: the engine holds many notes

    bool valid() const noexcept {
        return channel >= 0 && channel <= 16 && velocityDeviation >= 0 && velocityDeviation <= 127
            && keySwitch >= -1 && keySwitch <= 127;
    }
    bool operator==(const NotePerformance&) const = default;
};

inline std::uint32_t noteRandom(std::uint32_t id, std::uint32_t cycle, std::uint32_t salt) noexcept {
    std::uint32_t value = id ^ (cycle * 0x9e3779b9u + salt);
    value ^= value >> 16; value *= 0x7feb352du;
    value ^= value >> 15; value *= 0x846ca68bu;
    return value ^ (value >> 16);
}

struct PianoRollNote {
    std::uint32_t id{};
    int pitch{60};
    double startStep{}, lengthSteps{1.0};
    float velocity{0.8f};
    float probability{1.0f};
    NoteExpression expression{};   // MIDI-08 part 2
    NotePerformance performance{};

    float playbackVelocity(std::uint32_t cycle) const noexcept {
        const int range = performance.velocityDeviation;
        if (range == 0) return velocity;
        const int offset = static_cast<int>(noteRandom(id, cycle, 0x2127599bu) % (2 * range + 1)) - range;
        return std::clamp(velocity + offset / 127.0f, 1.0f / 127.0f, 1.0f);
    }
};

// PARITY-29 part 2: a groove a clip carries and plays live. It is the Groove Pool's template (a 16-sixteenth repeating
// grid of timing and velocity offsets, from PianoRollGroove.h) plus the Commit dialog's percentages; the notes stay as
// written, and the player shapes them once when it loads the clip. `shape` is the one function both playback and the
// Groove Pool's Commit use, so a committed groove is exactly what played. Allocation-free.
struct ClipGroove {
    static constexpr int cells = 16, ticksPerStep = 240;
    struct Cell {
        int timingTicks{};          // -120..120, the mean offset of the sixteenth's notes
        double velocityDelta{};     // -1..1, added to a note's velocity (0..1) at full strength
        bool operator==(const Cell&) const = default;
    };
    std::array<Cell, cells> grid{};
    int timing{100}, velocity{100}, random{}, amount{};   // percentages 0..100; amount 0 means no groove
    std::uint32_t seed{1};
    bool operator==(const ClipGroove&) const = default;
    bool on() const noexcept { return amount > 0 && (timing > 0 || velocity > 0 || random > 0); }
    bool valid() const noexcept {
        const auto percent = [](int v) { return v >= 0 && v <= 100; };
        if (!percent(timing) || !percent(velocity) || !percent(random) || !percent(amount)) return false;
        for (const auto& c : grid)
            if (c.timingTicks < -ticksPerStep / 2 || c.timingTicks > ticksPerStep / 2 || !std::isfinite(c.velocityDelta)
                || c.velocityDelta < -1.0 || c.velocityDelta > 1.0) return false;
        return true;
    }
    // The note as the groove shapes it: its start moved by its sixteenth's offset (and a fixed jitter), kept inside a
    // loop of `loopSteps` with its length unchanged; its velocity accented. The jitter is seeded by the note's id, so
    // every pass, every sort and every Commit give the same result.
    PianoRollNote shape(PianoRollNote note, int loopSteps) const noexcept {
        if (!on()) return note;
        const double scale = amount / 100.0;
        const double timingScale = scale * timing / 100.0, velocityScale = scale * velocity / 100.0, humanize = scale * random / 100.0;
        const int tick = static_cast<int>(std::llround(std::clamp(note.startStep, -256.0, 256.0) * ticksPerStep));
        const int step = (tick + ticksPerStep / 2) / ticksPerStep;
        const auto& cell = grid[static_cast<std::size_t>(((step % cells) + cells) % cells)];
        std::uint32_t state = (seed ^ (note.id * 0x9e3779b9u)) == 0 ? 0x9e3779b9u : (seed ^ (note.id * 0x9e3779b9u));
        const auto signedUnit = [&state] {
            state ^= state << 13; state ^= state >> 17; state ^= state << 5;
            return static_cast<double>(state >> 8) * (2.0 / 16777215.0) - 1.0;
        };
        const int timingOffset = static_cast<int>(std::lround(cell.timingTicks * timingScale + signedUnit() * 30.0 * humanize));
        const double velocityOffset = cell.velocityDelta * velocityScale + signedUnit() * (8.0 / 127.0) * humanize;
        const int latest = loopSteps * ticksPerStep - static_cast<int>(std::llround(std::clamp(note.lengthSteps, 0.0, 256.0) * ticksPerStep));
        note.startStep = static_cast<double>(std::clamp(tick + timingOffset, 0, std::max(0, latest))) / ticksPerStep;
        if (velocityOffset != 0.0)
            note.velocity = static_cast<float>(std::clamp(note.velocity + velocityOffset, 1.0 / 127.0, 1.0));
        return note;
    }
};

// MIDI-05: a track's groove reaches the audio thread through three buffers, as a MIDI FX chain does (one writer, one
// reader, the newest wins, nothing allocates or waits).
class GrooveMailbox {
public:
    bool publish(const ClipGroove& groove) noexcept {
        if (!groove.valid()) return false;
        buffers[back] = groove;
        back = middle.exchange(back | dirty, std::memory_order_acq_rel) & indexMask;
        return true;
    }
    // Audio thread: the newest groove, or null when nothing changed since the last call.
    const ClipGroove* consume() noexcept {
        if ((middle.load(std::memory_order_acquire) & dirty) == 0) return nullptr;
        front = middle.exchange(front, std::memory_order_acq_rel) & indexMask;
        return &buffers[front];
    }
private:
    static constexpr unsigned dirty = 4, indexMask = 3;
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    std::array<ClipGroove, 3> buffers{};
    std::atomic<unsigned> middle{1};
    unsigned front{}, back{2};
};

// A clip controller lane's value, sent to a scheduler's send overload as it plays. `channels` is the set of MIDI
// channels the clip's notes name: bit 0 for notes with none, bits 1-16 for that channel.
struct ClipControl {
    int controller{}; // as MidiControllerPoint::controller
    int value{};
    std::uint32_t channels{1};
};

// Message-thread model. One time unit is a sixteenth note, divided into 240
// integer ticks (960 PPQ). Notes end at the clip boundary, never across it.
// Public times remain doubles for editor geometry and processing operations.
// The notes live on the heap, so an empty clip is a few bytes rather than a
// fixed-size note array; maxNotes is a limit that valid() and add() enforce. Copying a
// pattern allocates, so the audio thread never holds one by value: it reads a
// snapshot through a pointer (PianoRollMailbox, SharedPianoRoll) and the
// scheduler copies the notes into storage of its own.
struct MidiControllerPoint {
    static constexpr int pitchBend = 128, channelPressure = 129, programChange = 130;   // beyond the CC numbers
    // PARITY-41: polyphonic aftertouch (key pressure) is one controller number per key, polyPressureFirst + key, so a
    // point stays (tick, controller, value) and the points of different keys keep their own place in the order.
    static constexpr int polyPressureFirst = 131, polyPressureLast = polyPressureFirst + 127;
    static constexpr int polyPressure(int key) noexcept { return polyPressureFirst + key; }
    static constexpr bool isPolyPressure(int controller) noexcept { return controller >= polyPressureFirst && controller <= polyPressureLast; }
    static constexpr int polyKey(int controller) noexcept { return controller - polyPressureFirst; }
    int tick{};
    int controller{}; // CC 0..127, channel pitch bend, channel pressure, program change or one key's pressure
    int value{};
    static constexpr int maxValue(int controller) noexcept { return controller == pitchBend ? 16383 : 127; }
    auto key() const noexcept { return std::pair{tick, controller}; }
    bool operator==(const MidiControllerPoint&) const = default;
};

// A source MIDI clip owns its modulation, so linked Session cells and
// placements share the same edit. The clip's own loop is the default period.
struct MidiClipEnvelope {
    std::vector<timeline::EnvelopePoint> points;
    std::int64_t repeat{};
    bool operator==(const MidiClipEnvelope&) const = default;
    bool valid(timeline::ClipEnvelopeTarget target, std::int64_t length) const noexcept {
        return repeat >= 0 && repeat <= length && (!points.empty() || repeat == 0)
            && timeline::validEnvelopePoints(points, target, repeat > 0 ? repeat : length);
    }
    // The native Session editor accepts tick:value pairs separated by commas.
    // Strict parsing keeps malformed and out-of-range input out of the document.
    static std::optional<MidiClipEnvelope> parse(std::string_view text, std::string_view repeatText,
        timeline::ClipEnvelopeTarget target, std::int64_t length) {
        const auto trim = [](std::string_view value) {
            const auto first = value.find_first_not_of(" \t\r\n");
            if (first == std::string_view::npos) return std::string_view{};
            return value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
        };
        const auto number = [&trim](std::string_view value, auto& result) {
            value = trim(value);
            if (value.empty()) return false;
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), result);
            return error == std::errc{} && end == value.data() + value.size();
        };
        MidiClipEnvelope out;
        repeatText = trim(repeatText);
        if (!repeatText.empty() && !number(repeatText, out.repeat)) return std::nullopt;
        text = trim(text);
        while (!text.empty()) {
            if (out.points.size() >= timeline::maxEnvelopePoints) return std::nullopt;
            const auto comma = text.find(',');
            const auto pair = text.substr(0, comma);
            const auto colon = pair.find(':');
            timeline::EnvelopePoint point;
            if (colon == std::string_view::npos || !number(pair.substr(0, colon), point.tick)
                || !number(pair.substr(colon + 1), point.value)) return std::nullopt;
            out.points.push_back(point);
            if (comma == std::string_view::npos) break;
            text = trim(text.substr(comma + 1));
            if (text.empty()) return std::nullopt;
        }
        if (!out.valid(target, length)) return std::nullopt;
        return out;
    }
    void trim(std::int64_t length) noexcept {
        repeat = std::min(repeat, length);
        std::erase_if(points, [length](const auto& point) { return point.tick > length; });
        if (points.empty()) repeat = 0;
    }
};

struct PianoRollPattern {
    static constexpr std::size_t maxNotes = 4096;
    static constexpr int defaultLoopSteps = 64, maxLoopSteps = 256, ticksPerStep = 240;
    static constexpr double timeQuantum = 1.0 / ticksPerStep, minLength = timeQuantum;
    static int toTicks(double steps) noexcept {
        if (!std::isfinite(steps)) return 0;
        return static_cast<int>(std::llround(std::clamp(steps, -static_cast<double>(maxLoopSteps),
            static_cast<double>(maxLoopSteps)) * ticksPerStep));
    }
    static constexpr double fromTicks(int ticks) noexcept { return static_cast<double>(ticks) / ticksPerStep; }
    static constexpr std::size_t maxControllerPoints = 8192;
    std::vector<PianoRollNote> notes;
    std::vector<MidiControllerPoint> controllers;
    MidiClipEnvelope velocityEnvelope, ccEnvelope;
    int ccController{1};   // the controller ccEnvelope drives (format 140)
    bool empty() const noexcept { return notes.empty() && controllers.empty() && groove == ClipGroove{}
        && velocityEnvelope.points.empty() && ccEnvelope.points.empty(); }
    bool hasModulation() const noexcept { return !velocityEnvelope.points.empty() || !ccEnvelope.points.empty(); }
    bool validControllerPoint(MidiControllerPoint point) const noexcept {
        return point.tick >= 0 && point.tick < loopSteps * ticksPerStep
            && point.controller >= 0 && point.controller <= MidiControllerPoint::polyPressureLast
            && point.value >= 0 && point.value <= MidiControllerPoint::maxValue(point.controller);
    }
    bool setControllerPoint(MidiControllerPoint point) {
        if (!loopValid() || !validControllerPoint(point)) return false;
        const auto it = std::lower_bound(controllers.begin(), controllers.end(), point.key(),
            [](const auto& existing, const auto& key) { return existing.key() < key; });
        if (it != controllers.end() && it->key() == point.key()) {
            if (*it == point) return false;
            *it = point;
            return true;
        }
        if (controllers.size() >= maxControllerPoints) return false;
        controllers.insert(it, point);
        return true;
    }
    // PARITY-06 step drawing: one held value per grid cell between the two ends (0..1 of the
    // controller's range). The cells touched lose their other points of this controller.
    bool drawControllerSteps(int controller, int fromTick, double fromValue, int toTick, double toValue, int gridTicks) {
        if (gridTicks <= 0 || !loopValid()) return false;
        const int last = loopSteps * ticksPerStep - 1;
        const int fromCell = std::clamp(fromTick, 0, last) / gridTicks, toCell = std::clamp(toTick, 0, last) / gridTicks;
        bool edited = false;
        for (int cell = std::min(fromCell, toCell); cell <= std::max(fromCell, toCell); ++cell) {
            const int tick = cell * gridTicks;
            const double fraction = cell == toCell ? 1.0 : cell == fromCell ? 0.0
                : std::clamp(static_cast<double>(tick - fromTick) / (toTick - fromTick), 0.0, 1.0);
            const double value = std::clamp(fromValue + (toValue - fromValue) * fraction, 0.0, 1.0);
            const MidiControllerPoint point{tick, controller,
                static_cast<int>(value * MidiControllerPoint::maxValue(controller) + 0.5)};
            edited |= std::erase_if(controllers, [&](const MidiControllerPoint& p) {
                return p.controller == controller && p.tick > tick && p.tick < tick + gridTicks;
            }) != 0;
            edited |= setControllerPoint(point);
        }
        return edited;
    }
    bool eraseControllerPoint(MidiControllerPoint point) {
        const auto it = std::lower_bound(controllers.begin(), controllers.end(), point.key(),
            [](const auto& existing, const auto& key) { return existing.key() < key; });
        if (it == controllers.end() || it->key() != point.key()) return false;
        controllers.erase(it);
        return true;
    }
    int loopSteps{defaultLoopSteps};
    ClipGroove groove{};   // PARITY-29 part 2: shapes playback only; the notes are as written

    // The whole-pattern check: every note, and that IDs are unique. Allocation-free
    // (the ID sort uses a bounded stack array), so the audio thread may call it on a
    // snapshot it reads. Edits do not run it; they check only what they change.
    bool valid() const noexcept {
        const std::size_t count = notes.size();
        if (count > maxNotes || !loopValid() || !groove.valid() || controllers.size() > maxControllerPoints) return false;
        const auto length = static_cast<std::int64_t>(loopSteps) * ticksPerStep;
        if (!velocityEnvelope.valid(timeline::ClipEnvelopeTarget::velocity, length)
            || !ccEnvelope.valid(timeline::ClipEnvelopeTarget::cc, length)
            || !timeline::validEnvelopeController(ccController)) return false;
        for (std::size_t i = 0; i < controllers.size(); ++i) {
            if (!validControllerPoint(controllers[i]) || (i > 0 && controllers[i - 1].key() >= controllers[i].key()))
                return false;
        }
        for (const auto& n : notes) if (!noteValid(n)) return false;
        std::array<std::uint32_t, maxNotes> ids{};
        for (std::size_t i = 0; i < count; ++i) ids[i] = notes[i].id;
        std::sort(ids.begin(), ids.begin() + static_cast<std::ptrdiff_t>(count));
        return std::adjacent_find(ids.begin(), ids.begin() + static_cast<std::ptrdiff_t>(count)) == ids.begin() + static_cast<std::ptrdiff_t>(count);
    }
    // One note, against this pattern's loop length (ID uniqueness aside).
    bool noteValid(const PianoRollNote& n) const noexcept {
        if (n.id == 0 || n.pitch < 0 || n.pitch > 127 || !std::isfinite(n.startStep)
            || !std::isfinite(n.lengthSteps) || n.startStep < 0 || n.startStep >= loopSteps
            || n.lengthSteps < minLength || n.lengthSteps > loopSteps
            || !std::isfinite(n.velocity) || n.velocity <= 0 || n.velocity > 1
            || !std::isfinite(n.probability) || n.probability < 0 || n.probability > 1
            || !n.expression.valid() || !n.performance.valid()) return false;
        const int start = toTicks(n.startStep), length = toTicks(n.lengthSteps);
        return std::abs(n.startStep * ticksPerStep - start) <= 1e-7
            && std::abs(n.lengthSteps * ticksPerStep - length) <= 1e-7
            && length >= 1 && length <= loopSteps * ticksPerStep - start;
    }
    const PianoRollNote* find(std::uint32_t id) const noexcept {
        for (const auto& n : notes) if (n.id == id) return &n;
        return nullptr;
    }
    PianoRollNote* find(std::uint32_t id) noexcept {
        return const_cast<PianoRollNote*>(static_cast<const PianoRollPattern&>(*this).find(id));
    }
    // Adds a note, clamped into the loop, with a fresh ID. Returns 0 (and changes
    // nothing) when the pattern is full or an argument is not finite. Allocates.
    std::uint32_t add(int pitch, double start, double length, float velocity = 0.8f,
                      float probability = 1.0f) {
        if (notes.size() >= maxNotes || !loopValid() || !std::isfinite(velocity) || !std::isfinite(probability)
            || !std::isfinite(start) || !std::isfinite(length)) return 0;
        const EditCheck check{*this};
        // The bounded search also handles ID wrap without reusing a live ID.
        for (std::size_t tries = 0; tries <= maxNotes; ++tries) {
            if (++nextId == 0) ++nextId;
            if (!find(nextId)) break;
        }
        const int startTicks = std::clamp(toTicks(start), 0, loopSteps * ticksPerStep - 1);
        const int lengthTicks = std::clamp(toTicks(length), 1, loopSteps * ticksPerStep - startTicks);
        notes.push_back({nextId, std::clamp(pitch, 0, 127), fromTicks(startTicks),
                         fromTicks(lengthTicks), boundedVelocity(velocity), boundedProbability(probability)});
        return nextId;
    }
    // Moving and resizing check only the note they change: it must be valid before
    // the edit, and clamping keeps it valid after.
    bool move(std::uint32_t id, int pitch, double start) noexcept {
        if (!std::isfinite(start) || !loopValid()) return false;
        if (auto* note = find(id); note != nullptr && noteValid(*note)) {
            const EditCheck check{*this};
            note->pitch = std::clamp(pitch, 0, 127);
            // Moving preserves duration; resizing is a separate operation.
            note->startStep = fromTicks(std::clamp(toTicks(start), 0,
                loopSteps * ticksPerStep - toTicks(note->lengthSteps)));
            return true;
        }
        return false;
    }
    bool resize(std::uint32_t id, double length) noexcept {
        if (!std::isfinite(length) || !loopValid()) return false;
        if (auto* note = find(id); note != nullptr && noteValid(*note)) {
            const EditCheck check{*this};
            note->lengthSteps = fromTicks(std::clamp(toTicks(length), 1,
                loopSteps * ticksPerStep - toTicks(note->startStep)));
            return true;
        }
        return false;
    }
    bool setVelocity(std::uint32_t id, float velocity) noexcept {
        if (!std::isfinite(velocity)) return false;
        if (auto* note = find(id)) { note->velocity = boundedVelocity(velocity); return true; }
        return false;
    }
    bool setProbability(std::uint32_t id, float probability) noexcept {
        if (!std::isfinite(probability)) return false;
        if (auto* note = find(id)) { note->probability = boundedProbability(probability); return true; }
        return false;
    }
    // MIDI-08 part 2: gives the note this expression (or takes it away, with `present` false).
    bool setExpression(std::uint32_t id, const NoteExpression& expression) noexcept {
        if (!expression.valid()) return false;
        if (auto* note = find(id)) { note->expression = expression.present ? expression : NoteExpression{}; return true; }
        return false;
    }
    bool erase(std::uint32_t id) noexcept {
        const auto it = std::find_if(notes.begin(), notes.end(), [id](const PianoRollNote& n) { return n.id == id; });
        if (it == notes.end()) return false;
        notes.erase(it);   // keeps the other notes in order
        return true;
    }
    void clear() noexcept { notes.clear(); controllers.clear(); }
    void setLoopSteps(int length) noexcept {
        loopSteps = std::clamp(length, 1, maxLoopSteps);
        velocityEnvelope.trim(static_cast<std::int64_t>(loopSteps) * ticksPerStep);
        ccEnvelope.trim(static_cast<std::int64_t>(loopSteps) * ticksPerStep);
        std::erase_if(controllers, [this](auto point) { return point.tick >= loopSteps * ticksPerStep; });
        for (auto& n : notes) {
            const int start = std::min(toTicks(n.startStep), loopSteps * ticksPerStep - 1);
            n.startStep = fromTicks(start);
            n.lengthSteps = fromTicks(std::min(toTicks(n.lengthSteps), loopSteps * ticksPerStep - start));
        }
    }
private:
    bool loopValid() const noexcept { return loopSteps >= 1 && loopSteps <= maxLoopSteps; }
    // Debug builds: an edit of a valid pattern leaves it valid (the whole-pattern
    // check, before and after). Release builds check only what the edit touches.
    struct EditCheck {
#ifndef NDEBUG
        explicit EditCheck(const PianoRollPattern& p) noexcept : pattern(p), wasValid(p.valid()) {}
        ~EditCheck() { assert(!wasValid || pattern.valid()); }
        const PianoRollPattern& pattern;
        bool wasValid;
#else
        explicit EditCheck(const PianoRollPattern&) noexcept {}
#endif
    };
    static float boundedVelocity(float value) noexcept { return std::clamp(value, 1.0f / 127.0f, 1.0f); }
    static float boundedProbability(float value) noexcept { return std::clamp(value, 0.0f, 1.0f); }
    std::uint32_t nextId{};
};

// PARITY-06: the notes a controller lane point at `tick` belongs to: those it plays under, or, between notes, those
// that ended last before it (so a reset on a note's end goes with that note). Indexes into `notes`.
inline void controllerOwners(const std::vector<PianoRollNote>& notes, int tick, std::vector<std::size_t>& owners) {
    owners.clear();
    int latestEnd = -1;
    bool under = false;
    for (std::size_t i = 0; i < notes.size(); ++i) {
        const int start = PianoRollPattern::toTicks(notes[i].startStep);
        const int end = start + PianoRollPattern::toTicks(notes[i].lengthSteps);
        if (start <= tick && tick < end) {
            if (!under) owners.clear();
            under = true;
            owners.push_back(i);
        } else if (!under && end <= tick && end >= latestEnd) {
            if (end > latestEnd) owners.clear();
            latestEnd = end;
            owners.push_back(i);
        }
    }
}

// PARITY-06: moves `after`'s controller points along with the notes whose start differs from `before` (`after` holds
// the same points as `before`). Only points within the time span of those notes move, and a point that also belongs
// to a note that stays is left alone. At the destination, a moving lane replaces the points inside the note's new
// span that no staying note covers; a point from a note's end never overwrites a value already there. With
// `scaleTimes` (Stretch, Time warp) a point's distance from its note's start scales with the note's length.
// Allocates: message thread only.
inline void followNotes(const PianoRollPattern& before, PianoRollPattern& after, bool scaleTimes = false) {
    if (before.controllers.empty()) return;
    struct Move { int start{}, length{}, newStart{}, newLength{}; bool moving{}; };
    std::vector<Move> moves(before.notes.size());
    PianoRollPattern staying;   // the notes that stay, where they are now
    staying.loopSteps = after.loopSteps;
    int first = std::numeric_limits<int>::max(), last = -1;
    for (std::size_t i = 0; i < before.notes.size(); ++i) {
        const auto& note = before.notes[i];
        auto& move = moves[i];
        move.start = PianoRollPattern::toTicks(note.startStep);
        move.length = PianoRollPattern::toTicks(note.lengthSteps);
        const auto* now = after.find(note.id);
        if (now == nullptr) continue;
        move.newStart = PianoRollPattern::toTicks(now->startStep);
        move.newLength = PianoRollPattern::toTicks(now->lengthSteps);
        move.moving = move.newStart != move.start || (scaleTimes && move.newLength != move.length);
        if (!move.moving) { staying.notes.push_back(*now); continue; }
        first = std::min(first, move.start);
        last = std::max(last, move.start + move.length);
    }
    if (last < 0) return;

    struct Arrival { MidiControllerPoint from, to; int low{}, high{}; bool onEnd{}; };
    std::vector<Arrival> arrivals;
    std::vector<std::size_t> owners;
    const int end = after.loopSteps * PianoRollPattern::ticksPerStep;
    for (const auto& point : before.controllers) {
        if (point.tick < first || point.tick > last) continue;
        controllerOwners(before.notes, point.tick, owners);
        if (owners.empty() || std::any_of(owners.begin(), owners.end(), [&](auto i) { return !moves[i].moving; })) continue;
        const auto owner = *std::min_element(owners.begin(), owners.end(), [&](auto a, auto b) {
            return moves[a].start != moves[b].start ? moves[a].start > moves[b].start : moves[a].newStart < moves[b].newStart;
        });
        const auto& move = moves[owner];
        const int offset = point.tick - move.start;
        const int moved = scaleTimes ? static_cast<int>(std::llround(static_cast<double>(offset) * move.newLength / move.length)) : offset;
        auto to = point;
        to.tick = std::clamp(move.newStart + moved, 0, end - 1);
        arrivals.push_back({point, to, move.newStart, move.newStart + move.newLength, offset >= move.length});
    }
    if (arrivals.empty()) return;

    for (const auto& arrival : arrivals) after.eraseControllerPoint(arrival.from);
    std::erase_if(after.controllers, [&](const MidiControllerPoint& point) {
        const bool replaced = std::any_of(arrivals.begin(), arrivals.end(), [&](const Arrival& a) {
            return a.from.controller == point.controller && a.low < point.tick && point.tick < a.high;
        });
        if (!replaced) return false;
        for (const auto& note : staying.notes) {
            const int start = PianoRollPattern::toTicks(note.startStep);
            if (start <= point.tick && point.tick < start + PianoRollPattern::toTicks(note.lengthSteps)) return false;
        }
        return true;
    });
    for (const auto& arrival : arrivals) {
        if (arrival.onEnd && std::any_of(after.controllers.begin(), after.controllers.end(),
                [&](const MidiControllerPoint& point) { return point.key() == arrival.to.key(); })) continue;
        after.setControllerPoint(arrival.to);
    }
}

// The empty clip. A namespace-scope object, built before main() (an empty vector
// holds no notes; MSVC's debug vector still allocates, so it can't be constinit),
// so reading it never takes an initialisation guard and the audio thread may use it.
inline const PianoRollPattern emptyPianoRollPattern{};
inline const PianoRollPattern& emptyPianoRoll() noexcept { return emptyPianoRollPattern; }

// A clip's notes as a shared, immutable pattern. Copying one copies a pointer,
// so a song snapshot or a project's save data refers to the notes the document
// already holds instead of carrying a copy of every clip. Empty (null)
// reads as emptyPianoRoll(). Assigning a pattern makes one shared copy, so that
// and destruction belong on the message thread; reading never allocates.
class SharedPianoRoll {
public:
    SharedPianoRoll() = default;
    SharedPianoRoll(std::shared_ptr<const PianoRollPattern> notes) noexcept : pointer(std::move(notes)) {}
    SharedPianoRoll& operator=(std::shared_ptr<const PianoRollPattern> notes) noexcept { pointer = std::move(notes); return *this; }
    SharedPianoRoll& operator=(const PianoRollPattern& notes) { pointer = std::make_shared<const PianoRollPattern>(notes); return *this; }
    const PianoRollPattern& get() const noexcept { return pointer != nullptr ? *pointer : emptyPianoRoll(); }
    operator const PianoRollPattern&() const noexcept { return get(); }
    const PianoRollPattern* operator->() const noexcept { return &get(); }
    const PianoRollPattern& operator*() const noexcept { return get(); }
    const std::shared_ptr<const PianoRollPattern>& shared() const noexcept { return pointer; }
private:
    std::shared_ptr<const PianoRollPattern> pointer;
};

// One GUI producer, one audio consumer. Each owns a buffer; the third is
// exchanged atomically. The producer can overwrite an unread snapshot, but the
// latest edit is always available, including a final deletion/clear. Neither
// side touches the other's buffer, retries, waits, or takes a lock. Publishing
// copies the pattern into the producer's buffer, which may allocate (message
// thread); the consumer only reads its own buffer in place, so it never allocates
// or frees memory.
class PianoRollMailbox {
public:
    bool publish(const PianoRollPattern& pattern) {
        if (!pattern.valid()) return false;
        buffers[back] = pattern;
        back = middle.exchange(back | dirty, std::memory_order_acq_rel) & indexMask;
        return true;
    }
    // Audio thread: the newest snapshot, or null when nothing changed since the last
    // call. It stays readable, and unchanged, until the next consume().
    const PianoRollPattern* consume() noexcept {
        if ((middle.load(std::memory_order_acquire) & dirty) == 0) return nullptr;
        front = middle.exchange(front, std::memory_order_acq_rel) & indexMask;
        return &buffers[front];
    }
    // A copy of the newest snapshot. Copying allocates: for tests and the message thread, never the audio thread.
    bool consume(PianoRollPattern& destination) {
        const auto* fresh = consume();
        if (fresh == nullptr) return false;
        destination = *fresh;
        return true;
    }
private:
    static constexpr unsigned dirty = 4, indexMask = 3;
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    std::array<PianoRollPattern, 3> buffers{};
    std::atomic<unsigned> middle{1};
    unsigned front{}, back{2};
};

// Audio-thread owned. Call beginBlock once per callback and nextSample before
// rendering each sample. send(pitch, velocity, on) must route to a dedicated
// synth channel and must itself be real-time safe. Only this clip's notes are
// released. Same-pitch overlaps form one held gate until the last note ends.
// Each rendered sample dispatches releases before starts. A gate shorter than
// one sample that falls wholly between two samples is silent, never left held.
// MIDI-08 part 2: when send can also be called as send(pitch, velocity, on, voice, value), a note that carries MPE
// expression plays as a voice of its own (0..expressionVoices-1, its own synth channel) instead of joining a held
// gate, and `value` is its expression where it starts; `expression()` then gives each such voice's value at the
// playhead. With more than expressionVoices expressive notes at once, the rest play without their expression.
class PianoRollScheduler {
public:
    static constexpr int expressionVoices = 16;
    // A controller point as a loaded clip holds it: every scheduler keeps two clips' worth, so it is kept small.
    struct LoadedControl { std::int32_t tick{}; std::uint16_t controller{}, value{}; };
    // Calls f(voice, value) for each note sounding with its expression, at the playhead. Allocation-free.
    template<class F>
    void expression(F&& f) const noexcept {
        if (voicesInUse == 0 || step < 0) return;
        const double position = samplePosition();
        for (int voice = 0; voice < expressionVoices; ++voice) {
            const int index = voiceNote[static_cast<std::size_t>(voice)];
            if (index < 0) continue;
            const auto& n = pattern.notes[static_cast<std::size_t>(index)];
            f(voice, n.expression.at((position - n.startStep) / n.lengthSteps));
        }
    }
    int expressionVoicesInUse() const noexcept { return voicesInUse; }
    template<class Send>
    void beginBlock(PianoRollMailbox& mailbox, bool play, double rate, double tempo, Send&& send) noexcept {
        sampleRate = std::isfinite(rate) && rate > 0 ? rate : 44100.0;
        bpm = std::isfinite(tempo) && tempo > 0 ? std::clamp(tempo, 1.0, 1000.0) : 120.0;
        if (!play) stop(send);
        sourceCcEnabled = true;
        if (const auto* fresh = mailbox.consume()) replace(*fresh, send);
        if (play && !running) {
            running = true; untilStep = 0; step = -1; nextStep = 0; nextEvent = 0; nextControl = 0; cycle = 0;
            activeClip = loadedClip;
        }
    }
    template<class Send>
    void beginBlock(bool play, double rate, double tempo, Send&& send) noexcept {
        sampleRate = std::isfinite(rate) && rate > 0 ? rate : 44100.0;
        bpm = std::isfinite(tempo) && tempo > 0 ? std::clamp(tempo, 1.0, 1000.0) : 120.0;
        if (!play) stop(send);
        if (play && !running) {
            running = true; untilStep = 0; step = -1; nextStep = 0; nextEvent = 0; nextControl = 0; cycle = 0;
            activeClip = loadedClip;
        }
    }
    // Timeline playback. The owner sets the audio rate and tempo once per block.
    void setTiming(double rate, double tempo) noexcept {
        sampleRate = std::isfinite(rate) && rate > 0 ? rate : 44100.0;
        bpm = std::isfinite(tempo) && tempo > 0 ? std::clamp(tempo, 1.0, 1000.0) : 120.0;
    }
    // Timeline playback: the song's tempo changed part-way through a sixteenth. The
    // rest of that sixteenth plays at the new tempo, keeping the position in the clip.
    void retime(double tempo) noexcept {
        const double before = intervalSamples;
        setTiming(sampleRate, tempo);
        intervalSamples = sampleRate * 60.0 / (bpm * 4.0);
        if (running && before > 0.0) untilStep *= intervalSamples / before;
    }
    // Starts `replacement` playing at once, `startStep` sixteenths into its loop
    // (past the loop length it wraps, and counts the passes so probabilistic notes
    // come out the same however the timeline was entered). Notes that cover that
    // point sound immediately; what was playing is released first.
    template<class Send>
    bool startAt(const PianoRollPattern& replacement, int clipIndex, double startStep, Send&& send, bool enableSourceCc = true) noexcept {
        if (!replacement.valid() || clipIndex < -1 || !std::isfinite(startStep) || startStep < 0.0) return false;
        stop(send);
        sourceCcEnabled = enableSourceCc;
        pattern.assign(replacement, &trackGroove);
        active.fill(false);
        held.fill(0); clearVoices();
        pending = false; synchronizedPending = false;
        loadedClip = activeClip = clipIndex;
        const double loop = static_cast<double>(pattern.loopSteps);
        const double wrapped = std::fmod(startStep, loop);
        cycle = static_cast<std::uint32_t>(startStep / loop);
        const int whole = std::min(static_cast<int>(wrapped), pattern.loopSteps - 1);
        intervalSamples = sampleRate * 60.0 / (bpm * 4.0);
        running = true; step = -1; nextStep = whole; nextControl = 0;
        untilStep = -(wrapped - whole) * intervalSamples;   // the first sample lands part-way into the sixteenth
        quantizationPhase = whole % std::max(1, barSteps);
        rebuildEvents();
        const double ticks = wrapped * PianoRollPattern::ticksPerStep;
        nextEvent = 0;
        while (nextEvent < eventCount && events[nextEvent].ticks < ticks - tickTolerance) ++nextEvent;
        reconcile = true;   // notes that began earlier but still cover this point sound now
        return true;
    }
    // Swaps in an edited version of the pattern that is playing, keeping notes
    // that did not change sounding. Same loop length only; a different length
    // needs startAt, because the position inside the loop no longer means the same.
    template<class Send>
    bool updatePattern(const PianoRollPattern& replacement, Send&& send) noexcept {
        if (!running || !replacement.valid() || replacement.loopSteps != pattern.loopSteps) return false;
        replace(replacement, send);
        return true;
    }
    // Waits for the clip's own loop to start (the default), the way a whole-pattern launch always has.
    static constexpr int launchAtLoopStart = 1 << 20;
    // `launchQuantizationSteps`: 0 and 1 start on the next sixteenth, 2, 4, 8 and 16 on that many sixteenths of the
    // bar, a larger multiple of 16 on that many bars of the transport (7.4). `legato`: the queued clip carries on at
    // the playing clip's position in its loop instead of starting from its beginning.
    bool queuePattern(const PianoRollPattern& replacement, int clipIndex, bool waitForSynchronizedLaunch = false,
                      int launchQuantizationSteps = launchAtLoopStart, bool legato = false) noexcept {
        if (!replacement.valid() || clipIndex < -1) return false;
        pendingPattern.assign(replacement, &trackGroove);
        pendingClip = clipIndex;
        pendingQuantizationSteps = launchQuantizationSteps >= 0 ? launchQuantizationSteps : launchAtLoopStart;
        pendingLegato = legato;
        pending = true;
        synchronizedPending = waitForSynchronizedLaunch;
        return true;
    }
    bool launchBoundaryDue(int quantizationSteps) const noexcept {
        if (!running || untilStep > 0 || quantizationSteps < 0) return false;
        if (quantizationSteps >= launchAtLoopStart) return nextStep == 0;
        if (quantizationSteps <= 1) return true;                    // none, or a sixteenth: every step
        if (quantizationSteps > 16)                                 // whole bars of the transport
            return quantizationPhase == 0 && quantizationBar % static_cast<std::uint32_t>(quantizationSteps / 16) == 0;
        return quantizationPhase % quantizationSteps == 0;
    }
    // A clip with notes is sounding, so a legato launch has a position in its loop to carry on from.
    bool playingClip() const noexcept { return running && step >= 0 && activeClip >= 0 && (pattern.count > 0 || pattern.cc.count > 0); }
    template<class Send>
    void launchPendingNow(Send&& send) noexcept {
        if (pending) activatePending(send);
    }
    template<class Send>
    int nextSample(Send&& send) noexcept {
        if (!running) return -1;
        int tick = -1;
        if (untilStep <= 0) {
            if (nextStep == 0 && step >= 0) {
                // End the previous cycle before dispatching any new-cycle starts.
                dispatch(PianoRollPattern::fromTicks(pattern.loopSteps * PianoRollPattern::ticksPerStep), send);
                nextEvent = 0;
                nextControl = 0;
                ++cycle;
            }
            if (pending && !synchronizedPending && launchBoundaryDue(pendingQuantizationSteps))
                activatePending(send);
            step = nextStep;
            nextStep = (step + 1) % pattern.loopSteps;
            tick = step;
            // A tempo edit preserves the pending sixteenth boundary and takes
            // effect in the next interval, matching the existing step clock.
            intervalSamples = sampleRate * 60.0 / (bpm * 4.0);
            untilStep += intervalSamples;
            quantizationPhase = (quantizationPhase + 1) % std::max(1, barSteps);
            if (quantizationPhase == 0) ++quantizationBar;
        }
        const double position = samplePosition();
        dispatch(position, send);
        untilStep -= 1.0;
        return tick;
    }
    template<class Send>
    void stop(Send&& send) noexcept {
        for (std::size_t i = 0; i < pattern.count; ++i) if (active[i]) release(i, send);
        restoreControls(send);
        running = false; reconcile = false; step = -1; nextStep = 0; nextEvent = 0; nextControl = 0; untilStep = 0;
        quantizationPhase = 0; quantizationBar = 0;
        activeClip = -1;
        lastSwitch = -1;   // the next play says which articulation again
    }
    // Ends every note and forgets the loaded clip and any queued one, so playing again starts nothing
    // (a track slot that leaves use, T1-04 C).
    template<class Send>
    void unload(Send&& send) noexcept {
        stop(send);
        pattern.clear(); loadedClip = -1; pending = false; synchronizedPending = false;
        active.fill(false); held.fill(0); clearVoices();
        rebuildEvents();
    }
    int currentStep() const noexcept { return step; }
    int activeClipIndex() const noexcept { return activeClip; }
    double positionStep() const noexcept { return step < 0 ? -1.0 : samplePosition(); }
    // Read by the recorder to place played notes inside the loop.
    bool isRunning() const noexcept { return running; }
    std::uint32_t cycleCount() const noexcept { return cycle; }
    int loopLengthSteps() const noexcept { return pattern.loopSteps; }
    template<class Send>
    void setSourceCcEnabled(bool enabled, Send&& send) noexcept {
        if (sourceCcEnabled == enabled) return;
        if (sourceCcEnabled && pattern.cc.count != 0) restoreControl(pattern.ccController, send);
        sourceCcEnabled = enabled;
        reconcile = true;
    }
private:
    // The notes the scheduler plays, in fixed storage it owns: loading a pattern
    // copies its notes in, so the audio thread never allocates or frees memory.
    struct LoadedEnvelope {
        struct Point { std::int32_t tick{}; float value{}; };
        std::array<Point, timeline::maxEnvelopePoints> points{};
        std::size_t count{};
        std::int64_t repeat{};
        void assign(const MidiClipEnvelope& source) noexcept {
            count = std::min(source.points.size(), points.size());
            repeat = source.repeat;
            for (std::size_t i = 0; i < count; ++i)
                points[i] = {static_cast<std::int32_t>(source.points[i].tick), source.points[i].value};
        }
        double at(double tick, double fallback) const noexcept {
            return timeline::envelopeValue(points.data(), count, timeline::envelopeTick(tick, repeat), fallback);
        }
    };
    struct Loaded {
        std::array<PianoRollNote, PianoRollPattern::maxNotes> notes{};
        std::size_t count{};
        std::array<LoadedControl, PianoRollPattern::maxControllerPoints> controllers{};
        std::size_t controls{};
        LoadedEnvelope velocity, cc;
        int ccController{1};
        std::uint32_t channels{1};
        int loopSteps{PianoRollPattern::defaultLoopSteps};
        // `track`: the groove of the track the clip plays on (MIDI-05). A clip's own live groove wins over it.
        void assign(const PianoRollPattern& source, const ClipGroove* track = nullptr) noexcept {
            count = std::min(source.notes.size(), PianoRollPattern::maxNotes);
            std::copy_n(source.notes.begin(), static_cast<std::ptrdiff_t>(count), notes.begin());
            loopSteps = source.loopSteps;
            velocity.assign(source.velocityEnvelope); cc.assign(source.ccEnvelope);
            ccController = source.ccController;
            // A clip's live groove is applied here, once, so the scheduler plays the notes as the groove shapes them.
            const ClipGroove* shaper = source.groove.on() ? &source.groove : (track != nullptr && track->on() ? track : nullptr);
            if (shaper != nullptr) for (std::size_t i = 0; i < count; ++i) notes[i] = shaper->shape(notes[i], loopSteps);
            controls = std::min(source.controllers.size(), PianoRollPattern::maxControllerPoints);
            for (std::size_t i = 0; i < controls; ++i) {
                const auto& point = source.controllers[i];
                controllers[i] = {point.tick, static_cast<std::uint16_t>(point.controller), static_cast<std::uint16_t>(point.value)};
            }
            channels = 0;
            for (std::size_t i = 0; i < count; ++i) channels |= 1u << std::clamp(notes[i].performance.channel, 0, 16);
            if (channels == 0) channels = 1;
        }
        void assign(const Loaded& source) noexcept {
            count = source.count;
            std::copy_n(source.notes.begin(), count, notes.begin());
            controls = source.controls; channels = source.channels; velocity = source.velocity; cc = source.cc;
            ccController = source.ccController;
            std::copy_n(source.controllers.begin(), controls, controllers.begin());
            loopSteps = source.loopSteps;
        }
        void clear() noexcept { count = 0; controls = 0; channels = 1; velocity = {}; cc = {}; ccController = 1; }
    };
    static_assert(PianoRollPattern::maxNotes <= 65536);
    struct Event { int ticks{}; std::uint16_t note{}; bool on{}; };
    static constexpr double tickTolerance = 1e-9;
    static bool covers(const PianoRollNote& n, double position) noexcept {
        const double ticks = position * PianoRollPattern::ticksPerStep;
        const int start = PianoRollPattern::toTicks(n.startStep);
        const int end = start + PianoRollPattern::toTicks(n.lengthSteps);
        return start <= ticks + tickTolerance && ticks < end - tickTolerance;
    }
    bool shouldPlay(const PianoRollNote& note) const noexcept {
        if (note.probability >= 1.0f) return true;
        if (note.probability <= 0.0f) return false;
        const auto value = noteRandom(note.id, cycle, 0x85ebca6bu);
        return static_cast<double>(value) / 4294967296.0 < note.probability;
    }
    double samplePosition() const noexcept {
        return static_cast<double>(step) + std::clamp(1.0 - untilStep / intervalSamples, 0.0, 1.0);
    }
    template<class Send>
    void activatePending(Send&& send) noexcept {
        // Legato: the new clip carries on from where the playing one is in its loop. Only a clip that is sounding
        // has a position to carry; otherwise (and for a stop) it starts from its beginning.
        const bool carry = pendingLegato && pendingClip >= 0 && playingClip() && pendingPattern.loopSteps > 0;
        const int resume = carry ? nextStep % pendingPattern.loopSteps : 0;
        for (std::size_t i = 0; i < pattern.count; ++i) if (active[i]) release(i, send);
        restoreControls(send);
        pattern.assign(pendingPattern);
        active.fill(false);
        held.fill(0); clearVoices();
        loadedClip = pendingClip;
        activeClip = pendingClip;
        pending = false;
        synchronizedPending = false;
        reconcile = false;
        // Rebuild from the new clip's beginning rather than seeking from the
        // previous clip's final step.
        step = -1;
        nextStep = resume;
        untilStep = 0;
        nextEvent = 0;
        nextControl = 0;
        rebuildEvents();
        if (resume > 0) {
            const double ticks = resume * PianoRollPattern::ticksPerStep;
            while (nextEvent < eventCount && events[nextEvent].ticks < ticks - tickTolerance) ++nextEvent;
            reconcile = true;   // notes that began earlier but still cover this point sound now
        }
    }
    template<class Send>
    static constexpr bool sendsExpression =
        std::is_invocable_v<Send&, int, float, bool, int, NoteExpression::Value>;
    template<class Send>
    void press(std::size_t index, Send&& send) noexcept {
        const auto& n = pattern.notes[index];
        active[index] = true;
        auto velocity = n.playbackVelocity(cycle);
        if (pattern.velocity.count != 0)
            velocity = std::clamp(velocity * static_cast<float>(pattern.velocity.at(samplePosition() * PianoRollPattern::ticksPerStep, 1.0)),
                                  1.0f / 127.0f, 1.0f);
        // REQ-10: the key switch goes just before the first note that asks for a different one.
        if constexpr (requires { send.keySwitch(n, true); }) {
            if (n.performance.keySwitch >= 0 && n.performance.keySwitch != lastSwitch) {
                lastSwitch = n.performance.keySwitch;
                send.keySwitch(n, true);
                send.keySwitch(n, false);
            }
        }
        if (n.performance.portamento) {
            if constexpr (requires { send.slide(n, velocity, 1); }) {
                const double remaining = n.startStep + n.lengthSteps - std::max(n.startStep, samplePosition());
                const double samples = std::clamp(remaining * intervalSamples, 1.0, 2147483647.0);
                send.slide(n, velocity, static_cast<int>(std::llround(samples)));
            }
            return;
        }
        if constexpr (sendsExpression<Send>) {
            if (n.expression.present && n.performance.channel == 0) {
                for (int voice = 0; voice < expressionVoices; ++voice) {
                    auto& owner = voiceNote[static_cast<std::size_t>(voice)];
                    if (owner >= 0) continue;
                    owner = static_cast<int>(index); ++voicesInUse;
                    send(n.pitch, velocity, true, voice, n.expression.at(0.0));
                    return;
                }
            }
        }
        if (held[heldIndex<Send>(n)]++ == 0) sendPlain(send, n, velocity, true);
    }
    template<class Send>
    void release(std::size_t index, Send&& send) noexcept {
        const auto& n = pattern.notes[index];
        active[index] = false;
        if (n.performance.portamento) return;
        if constexpr (sendsExpression<Send>) {
            for (int voice = 0; voice < expressionVoices; ++voice) {
                auto& owner = voiceNote[static_cast<std::size_t>(voice)];
                if (owner != static_cast<int>(index)) continue;
                owner = -1; --voicesInUse;
                send(n.pitch, 0.0f, false, voice, NoteExpression::Value{});
                return;
            }
        }
        if (--held[heldIndex<Send>(n)] == 0) sendPlain(send, n, 0.0f, false);
    }
    template<class Send>
    static std::size_t heldIndex(const PianoRollNote& note) noexcept {
        int channel = 0;
        if constexpr (requires (Send& send) { send.group(note, 0.0f, false); }) channel = note.performance.channel;
        return static_cast<std::size_t>(channel * 128 + note.pitch);
    }
    template<class Send>
    static void sendPlain(Send& send, const PianoRollNote& note, float velocity, bool on) noexcept {
        if constexpr (requires { send.group(note, velocity, on); }) {
            if (note.performance.channel != 0) { send.group(note, velocity, on); return; }
        }
        send(note.pitch, velocity, on);
    }
    void clearVoices() noexcept { voiceNote.fill(-1); voicesInUse = 0; }
    static constexpr std::size_t controllerCount = MidiControllerPoint::polyPressureLast + 1;
    template<class Send>
    static constexpr bool sendsControls = std::is_invocable_v<Send&, ClipControl>;
    template<class Send>
    void sendControl(int controller, int value, Send&& send) noexcept {
        if constexpr (sendsControls<Send>) {
            sent[static_cast<std::size_t>(controller)] = static_cast<std::int16_t>(value);
            send(ClipControl{controller, value, pattern.channels});
        }
    }
public:
    // Where a controller rests when no clip is moving it, or -1 for one that keeps its last value.
    static constexpr int restValue(int controller) noexcept {
        if (controller == MidiControllerPoint::pitchBend) return 8192;
        if (controller == 7 || controller == 11) return 127;   // PARITY-06: volume and expression come back to full
        if (MidiControllerPoint::isPolyPressure(controller)) return 0;   // PARITY-41: a key's pressure lets go
        return controller == 1 || controller == 64 || controller == MidiControllerPoint::channelPressure ? 0 : -1;
    }
private:
    template<class Send>
    void restoreControl(int controller, Send&& send) noexcept {
        const auto index = static_cast<std::size_t>(controller);
        const int rest = restValue(controller);
        if (sent[index] >= 0 && rest >= 0 && sent[index] != rest) sendControl(controller, rest, send);
        sent[index] = -1;
    }
    template<class Send>
    void restoreControls(Send&& send) noexcept {
        if constexpr (sendsControls<Send>)
            for (int controller : {1, 7, 11, 64, MidiControllerPoint::pitchBend, MidiControllerPoint::channelPressure})
                restoreControl(controller, send);
        if constexpr (sendsControls<Send>)
            for (int controller = MidiControllerPoint::polyPressureFirst; controller <= MidiControllerPoint::polyPressureLast; ++controller)
                restoreControl(controller, send);
        sent.fill(-1);
    }
    // The playhead was moved or the clip edited: each controller takes the value it would have had by playing here.
    template<class Send>
    void chaseControls(double ticks, Send&& send) noexcept {
        std::array<std::int16_t, controllerCount> latest;
        latest.fill(-1);
        std::array<bool, controllerCount> present{};
        const int enveloped = sourceCcEnabled && pattern.cc.count != 0 ? pattern.ccController : -1;
        nextControl = 0;
        for (std::size_t i = 0; i < pattern.controls; ++i) {
            const auto& point = pattern.controllers[i];
            const auto index = static_cast<std::size_t>(point.controller);
            if (point.tick <= ticks + tickTolerance) nextControl = i + 1;
            if (index >= controllerCount || static_cast<int>(index) == enveloped) continue;
            present[index] = true;
            if (point.tick > ticks + tickTolerance && cycle == 0) continue;   // a later point counts only once the loop has come round
            latest[index] = static_cast<std::int16_t>(point.value);
        }
        // Points from the pass before come first in time, so this pass's earlier points win.
        for (std::size_t i = 0; i < nextControl; ++i) {
            const auto index = static_cast<std::size_t>(pattern.controllers[i].controller);
            if (index < controllerCount && static_cast<int>(index) != enveloped) latest[index] = static_cast<std::int16_t>(pattern.controllers[i].value);
        }
        for (std::size_t i = 0; i < controllerCount; ++i) {
            if (static_cast<int>(i) == enveloped) continue;
            if (!present[i]) restoreControl(static_cast<int>(i), send);   // its lane was deleted
            else if (latest[i] >= 0 && latest[i] != sent[i]) sendControl(static_cast<int>(i), latest[i], send);
        }
    }
    template<class Send>
    void dispatch(double position, Send&& send) noexcept {
        const double ticks = position * PianoRollPattern::ticksPerStep;
        std::size_t end = nextEvent;
        while (end < eventCount && events[end].ticks <= ticks + tickTolerance) ++end;
        // Batch all due releases first, including different tick times rounded
        // to the same sample. Never start a note whose end is already due.
        for (std::size_t i = nextEvent; i < end; ++i)
            if (!events[i].on && active[events[i].note]) release(events[i].note, send);
        const auto start = [&](std::size_t index, bool slide) {
            const auto& note = pattern.notes[index];
            if (note.performance.portamento == slide && !active[index] && covers(note, position) && shouldPlay(note))
                press(index, send);
        };
        // Controllers apply after the releases and before the notes that start with them.
        if (reconcile) {
            if constexpr (sendsControls<Send>) chaseControls(ticks, send);
        } else {
            for (; nextControl < pattern.controls && pattern.controllers[nextControl].tick <= ticks + tickTolerance;
                 ++nextControl) {
                const auto& control = pattern.controllers[nextControl];
                if (control.controller != pattern.ccController || !sourceCcEnabled || pattern.cc.count == 0)
                    sendControl(control.controller, control.value, send);
            }
        }
        if constexpr (sendsControls<Send>) {
            if (sourceCcEnabled && pattern.cc.count != 0) {
                const int value = std::clamp(static_cast<int>(std::lround(pattern.cc.at(ticks, 0.0) * 127.0)), 0, 127);
                if (sent[static_cast<std::size_t>(pattern.ccController)] != value) sendControl(pattern.ccController, value, send);
            }
        }
        // Note-ons precede slide targets within the same rendered sample.
        if (reconcile) {
            for (bool slide : {false, true})
                for (std::size_t i = 0; i < pattern.count; ++i) start(i, slide);
            reconcile = false;
        } else {
            for (bool slide : {false, true})
                for (std::size_t i = nextEvent; i < end; ++i)
                    if (events[i].on) start(events[i].note, slide);
        }
        nextEvent = end;
    }
    void rebuildEvents() noexcept {
        eventCount = 0;
        for (std::size_t i = 0; i < pattern.count; ++i) {
            const auto& n = pattern.notes[i];
            const int start = PianoRollPattern::toTicks(n.startStep);
            const auto noteIndex = static_cast<std::uint16_t>(i);
            events[eventCount++] = {start, noteIndex, true};
            events[eventCount++] = {start + PianoRollPattern::toTicks(n.lengthSteps), noteIndex, false};
        }
        auto less = [](const Event& a, const Event& b) {
            if (a.ticks != b.ticks) return a.ticks < b.ticks;
            if (a.on != b.on) return !a.on;
            return a.note < b.note;
        };
        // At most 2 * maxNotes entries, sorted in place in O(n log n) using only
        // this fixed storage (no allocation on the audio thread).
        std::sort(events.begin(), events.begin() + static_cast<std::ptrdiff_t>(eventCount), less);
        nextEvent = 0;
        nextControl = 0;
        if (step >= 0) {
            const double ticks = samplePosition() * PianoRollPattern::ticksPerStep;
            // Events exactly at the next sample position must still dispatch.
            while (nextEvent < eventCount && events[nextEvent].ticks < ticks - tickTolerance) ++nextEvent;
            while (nextControl < pattern.controls && pattern.controllers[nextControl].tick < ticks - tickTolerance) ++nextControl;
        }
    }
    template<class Send>
    void replace(const PianoRollPattern& replacement, Send&& send) noexcept {
        std::array<bool, PianoRollPattern::maxNotes> retained{};
        std::array<int, expressionVoices> moved; moved.fill(-1);   // where each kept expression voice's note now is
        if (replacement.loopSteps == pattern.loopSteps) {
            // Dense edits must not scan the replacement once for every held note.
            std::array<std::uint16_t, PianoRollPattern::maxNotes> byId;
            const auto count = std::min(replacement.notes.size(), PianoRollPattern::maxNotes);
            for (std::size_t i = 0; i < count; ++i) byId[i] = static_cast<std::uint16_t>(i);
            const auto end = byId.begin() + static_cast<std::ptrdiff_t>(count);
            const auto id = [&replacement](auto i) { return replacement.notes[i].id; };
            std::sort(byId.begin(), end, [&](auto a, auto b) { return id(a) < id(b); });
            const double position = samplePosition();
            for (std::size_t i = 0; i < pattern.count; ++i) if (active[i]) {
                const auto& old = pattern.notes[i];
                const auto found = std::lower_bound(byId.begin(), end, old.id,
                    [&](auto index, auto target) { return id(index) < target; });
                if (found != end && id(*found) == old.id) {
                    const auto n = replacement.groove.shape(replacement.notes[*found], replacement.loopSteps);   // as it will play
                    if (n.pitch == old.pitch && n.startStep == old.startStep && n.lengthSteps == old.lengthSteps
                        && n.performance == old.performance && covers(n, position)) {
                        retained[*found] = true;
                        for (std::size_t voice = 0; voice < voiceNote.size(); ++voice)
                            if (voiceNote[voice] == static_cast<int>(i)) moved[voice] = *found;
                        continue;
                    }
                }
                release(i, send);
            }
        } else {
            // Length changes restart at step zero to keep notes in range.
            for (std::size_t i = 0; i < pattern.count; ++i) if (active[i]) release(i, send);
            step = -1; nextStep = 0; untilStep = 0;
        }
        pattern.assign(replacement, &trackGroove);
        active = retained;
        voiceNote = moved; voicesInUse = 0;
        for (const int owner : voiceNote) if (owner >= 0) ++voicesInUse;
        reconcile = running && step >= 0;
        rebuildEvents();
    }
    Loaded pattern;
    Loaded pendingPattern;
public:
    // MIDI-05: the groove of the track this scheduler plays for. It shapes every clip loaded from now on that carries no
    // groove of its own (the notes stay as written); a clip already loaded keeps the groove it started with.
    ClipGroove trackGroove{};
private:
    std::array<bool, PianoRollPattern::maxNotes> active{};
    std::array<std::uint16_t, 17 * 128> held{};
    std::array<int, expressionVoices> voiceNote{-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};   // MIDI-08 part 2
    int voicesInUse{};
    int lastSwitch{-1};
    std::array<Event, PianoRollPattern::maxNotes * 2> events{};
    std::size_t eventCount{}, nextEvent{}, nextControl{};
    // What this clip last sent for each controller, or -1 for one it has not touched.
    std::array<std::int16_t, controllerCount> sent = [] { std::array<std::int16_t, controllerCount> a{}; a.fill(-1); return a; }();
    double sampleRate{44100.0}, bpm{120.0}, untilStep{}, intervalSamples{1.0};
    int step{-1}, nextStep{};
    std::uint32_t cycle{};
    int loadedClip{-1}, activeClip{-1}, pendingClip{-1}, pendingQuantizationSteps{launchAtLoopStart}, quantizationPhase{};
public:
    int barSteps{16};   // 7.4: sixteenths in one Session bar (a scene's time signature changes it); bar-long launch boundaries count these
private:
    std::uint32_t quantizationBar{};   // whole bars of the transport since it started (counted at each sixteenth step)
    bool running{}, reconcile{}, pending{}, synchronizedPending{}, pendingLegato{};
    bool sourceCcEnabled{true};
};
}

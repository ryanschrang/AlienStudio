#pragma once
// The arrangement timeline: a song laid out along one time axis. No JUCE and no
// audio code, so every editing rule is unit-testable in milliseconds.
//
// Time is measured in ticks, 960 to a quarter note (a sixteenth is 240 ticks,
// the same unit the piano roll uses, a 4/4 bar is 3840). A region places one of
// two kinds of source on the timeline by reference:
//   * a Session clip (a track and a scene), which is MIDI or audio depending on
//     what that slot holds, lives on its track's row;
//   * a placement clip (a clip library id, no scene), a MIDI clip of the song's
//     own that no Session cell launches, also lives on its track's row;
//   * a Channel Rack pattern (a pattern index) lives on one of the rack lanes.
// Several placements of one source all follow its edits. Regions on a row never
// overlap: placing, pasting or moving a region over others overwrites them.
//
// Message-thread value type. The audio thread only ever reads an immutable copy.
#include "PianoRollSequence.h"
#include "SongChord.h"
#include "Automation.h"
#include "RackModel.h"
#include "SessionCapacity.h"
#include "ParameterAutomation.h"
#include <algorithm>
#include <optional>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace alien::timeline {

inline constexpr std::int64_t ticksPerStep = 240, ticksPerBeat = 960, ticksPerBar = 3840;
static_assert(ticksPerStep == PianoRollPattern::ticksPerStep, "the timeline and the piano roll share one tick");
inline constexpr int maxBars = 16384, defaultBars = 16;   // 18 h 12 min at 60 BPM, the longest song the engine and export support
inline constexpr std::int64_t maxLength = maxBars * ticksPerBar;
inline constexpr int rackLanes = 4;
inline constexpr int rackRowBase = maxSessionTracks;      // rows 0..maxSessionTracks-1 are Session tracks, then the rack lanes
inline constexpr int rowCount = rackRowBase + rackLanes;
// Saved Song rows. Formats 8-31 numbered the rack lanes after a fixed 16 track rows; format 32 saves a
// lane as its own number (row -1, "lane"), so a saved row never depends on the compiled track limit.
inline constexpr int legacySavedRackRowBase = 16;
inline constexpr int savedRow(int row) noexcept { return row >= rackRowBase ? -1 : row; }
inline constexpr int savedLane(int row) noexcept { return row >= rackRowBase ? row - rackRowBase : -1; }
// The row a saved region is on, or -1 (never valid) when the saved pair names neither a track row nor a lane.
inline constexpr int rowFromSaved(int row, int lane, bool legacyRows) noexcept {
    if (lane >= 0 || row < 0) return row == -1 && lane >= 0 && lane < rackLanes ? rackRowBase + lane : -1;
    if (legacyRows && row >= legacySavedRackRowBase)
        return row < legacySavedRackRowBase + rackLanes ? rackRowBase + row - legacySavedRackRowBase : -1;
    return row < rackRowBase ? row : -1;
}
inline constexpr std::size_t maxRegions = 4096, maxMarkers = 128, maxTakes = 256, maxSections = 64, maxChords = 256;
inline constexpr int maxMarkerNameBytes = 32;
inline constexpr int maxNoteCharacters = 2000;   // REQ-13: a track's or a marker's note

inline constexpr bool isTrackRow(int row) noexcept { return row >= 0 && row < rackRowBase; }
inline constexpr bool isPatternRow(int row) noexcept { return row >= rackRowBase && row < rowCount; }

// Process-unique identity for regions, groups and markers, so a selection can
// tell "the same region" from "a different one that reused a slot" across edits
// and undo. Message thread only.
namespace id_stream {
inline std::uint32_t& counter() noexcept { static std::uint32_t next = 0; return next; }
inline thread_local std::uint32_t* scoped = nullptr;
// While one lives, newId() draws from a local copy of the stream, which is dropped
// with it. A command Preview uses one, so it hands out the ids the live edit will
// hand out next; a check that only asks "would this work?" uses one so it hands out none.
class Scope {
public:
    Scope() noexcept : previous(scoped), local(previous != nullptr ? *previous : counter()) { scoped = &local; }
    ~Scope() { scoped = previous; }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
private:
    std::uint32_t* previous; std::uint32_t local;
};
}
inline std::uint32_t newId() noexcept {
    auto& next = id_stream::scoped != nullptr ? *id_stream::scoped : id_stream::counter();
    if (++next == 0) ++next;
    return next;
}

inline double secondsForTicks(double ticks, double bpm) noexcept {
    const double tempo = std::isfinite(bpm) && bpm > 0.0 ? bpm : 120.0;
    return ticks * 60.0 / (tempo * static_cast<double>(ticksPerBeat));
}
// A tempo change on the song: from `tick` on, the song plays at `bpm` until the
// next change. Before the first change it plays at the project tempo. Ticks stay
// musical (960 to a quarter note); only their length in seconds changes.
struct TempoChange {
    std::int64_t tick{};
    double bpm{120.0};
    bool operator==(const TempoChange&) const = default;
};
inline constexpr std::size_t maxTempoChanges = 1024;
inline constexpr double minTempo = 20.0, maxTempo = 999.0;   // the project tempo's range (was 60-200 before PARITY-24)
inline bool validTempo(double bpm) noexcept { return std::isfinite(bpm) && bpm >= minTempo && bpm <= maxTempo; }

// Reads a tempo map: `changes` (ascending, as in Timeline::tempoChanges) after the
// `base` tempo. Real-time safe: no allocation, one step per tempo change crossed.
// The audio thread pairs a song snapshot's changes with the live project tempo.
struct TempoMap {
    const std::vector<TempoChange>& changes;
    double base{120.0};

    // The tempo that plays at `tick`; a change applies from its own tick on.
    double tempoAt(double tick) const noexcept {
        const auto after = firstAfter(tick);
        return after == changes.begin() ? baseTempo() : std::prev(after)->bpm;
    }
    // The first tempo change after `tick`, or infinity.
    double nextChange(double tick) const noexcept {
        const auto after = firstAfter(tick);
        return after == changes.end() ? std::numeric_limits<double>::infinity() : static_cast<double>(after->tick);
    }
    // Seconds from tick `from` to tick `to`; negative when `to` is earlier.
    double secondsBetween(double from, double to) const noexcept {
        if (to < from) return -secondsBetween(to, from);
        auto it = firstAfter(from);
        double bpm = it == changes.begin() ? baseTempo() : std::prev(it)->bpm;
        double seconds = 0.0, at = from;
        for (; it != changes.end() && static_cast<double>(it->tick) < to; ++it) {
            seconds += secondsForTicks(static_cast<double>(it->tick) - at, bpm);
            at = static_cast<double>(it->tick); bpm = it->bpm;
        }
        return seconds + secondsForTicks(to - at, bpm);
    }
    // The tick `seconds` after tick `from` (before it when negative). Before tick 0
    // the base tempo continues.
    double tickAfter(double from, double seconds) const noexcept {
        if (!std::isfinite(seconds) || seconds == 0.0) return from;
        if (seconds > 0.0) {
            auto it = firstAfter(from);
            double bpm = it == changes.begin() ? baseTempo() : std::prev(it)->bpm, at = from;
            for (; it != changes.end(); ++it) {
                const double span = secondsForTicks(static_cast<double>(it->tick) - at, bpm);
                if (seconds <= span) break;
                seconds -= span; at = static_cast<double>(it->tick); bpm = it->bpm;
            }
            return at + seconds * ticksPerSecond(bpm);
        }
        double left = -seconds, at = from;
        auto it = std::lower_bound(changes.begin(), changes.end(), from,
            [](const TempoChange& c, double t) { return static_cast<double>(c.tick) < t; });
        while (it != changes.begin()) {
            const auto previous = std::prev(it);
            const double span = secondsForTicks(at - static_cast<double>(previous->tick), previous->bpm);
            if (left <= span) return at - left * ticksPerSecond(previous->bpm);
            left -= span; at = static_cast<double>(previous->tick); it = previous;
        }
        return at - left * ticksPerSecond(baseTempo());
    }
    static double ticksPerSecond(double bpm) noexcept { return bpm * static_cast<double>(ticksPerBeat) / 60.0; }
private:
    double baseTempo() const noexcept { return std::isfinite(base) && base > 0.0 ? base : 120.0; }
    std::vector<TempoChange>::const_iterator firstAfter(double tick) const noexcept {
        return std::upper_bound(changes.begin(), changes.end(), tick,
            [](double t, const TempoChange& c) { return t < static_cast<double>(c.tick); });
    }
};

// A time signature change on the song: from the start of bar `bar` (0 is the first bar) on, a bar
// holds `numerator` beats of a 1/`denominator` note. Before the first change the song is in 4/4.
// Bars move when the meter changes; ticks (960 to a quarter note) and so every clip, note and
// tempo change stay where they are.
struct MeterChange {
    int bar{};
    int numerator{4}, denominator{4};
    bool operator==(const MeterChange&) const = default;
};
inline constexpr std::size_t maxMeterChanges = 1024;
inline constexpr int maxMeterNumerator = 32;
inline bool validMeter(int numerator, int denominator) noexcept {
    return numerator >= 1 && numerator <= maxMeterNumerator && (denominator == 2 || denominator == 4 || denominator == 8 || denominator == 16);
}
struct Meter {
    int numerator{4}, denominator{4};
    std::int64_t beatTicks() const noexcept { return ticksPerBeat * 4 / denominator; }
    std::int64_t barTicks() const noexcept { return beatTicks() * numerator; }
    bool operator==(const Meter&) const = default;
};
// Reads the bars of a song from its meter changes (ascending by bar). No allocation; a query
// walks the changes before the bar or tick it asks about.
struct MeterMap {
    const std::vector<MeterChange>& changes;
    struct Bar { std::int64_t index{}, start{}; Meter meter; };

    Meter meterAtBar(std::int64_t bar) const noexcept {
        Meter m;
        for (const auto& c : changes) { if (c.bar > bar) break; m = {c.numerator, c.denominator}; }
        return m;
    }
    // The tick where bar `bar` starts (bars past the last change keep its meter).
    std::int64_t tickOfBar(std::int64_t bar) const noexcept {
        std::int64_t tick = 0, at = 0;
        Meter m;
        for (const auto& c : changes) {
            if (c.bar >= bar) break;
            tick += (c.bar - at) * m.barTicks(); at = c.bar; m = {c.numerator, c.denominator};
        }
        return tick + (bar - at) * m.barTicks();
    }
    // The bar that `tick` falls in (tick 0 and later).
    Bar barAt(double tick) const noexcept {
        std::int64_t start = 0, at = 0;
        Meter m;
        for (const auto& c : changes) {
            const auto changeTick = start + (c.bar - at) * m.barTicks();
            if (static_cast<double>(changeTick) > tick) break;
            start = changeTick; at = c.bar; m = {c.numerator, c.denominator};
        }
        const auto whole = std::max<std::int64_t>(0, static_cast<std::int64_t>(std::floor((tick - static_cast<double>(start)) / static_cast<double>(m.barTicks()))));
        return {at + whole, start + whole * m.barTicks(), m};
    }
    // How many bars it takes to reach `tick`: the bar it falls in, plus one unless it is that bar's start.
    std::int64_t barsCovering(std::int64_t tick) const noexcept {
        if (tick <= 0) return 0;
        const auto b = barAt(static_cast<double>(tick));
        return b.start == tick ? b.index : b.index + 1;
    }
};

// The shape of a fade (T1-08): gain against how far through the fade it is, 0..1, for a fade in. A fade out, and
// the outgoing side of a crossfade, is the same shape mirrored, so equal-power stays equal-power both ways.
enum class FadeCurve : std::uint8_t { linear, equalPower, slow, fast, sCurve };
inline constexpr int fadeCurveCount = 5;
inline double fadeGain(FadeCurve curve, double x) noexcept {
    x = std::clamp(x, 0.0, 1.0);
    switch (curve) {
    case FadeCurve::linear: return x;
    case FadeCurve::equalPower: return std::sin(x * 1.5707963267948966);
    case FadeCurve::slow: return x * x;                       // creeps in, then rises (exponential-like)
    case FadeCurve::fast: return x * (2.0 - x);               // rises at once, then settles (logarithmic-like)
    case FadeCurve::sCurve: return x * x * (3.0 - 2.0 * x);   // gentle at both ends
    }
    return x;
}
inline bool validFadeCurve(FadeCurve curve) noexcept { return static_cast<int>(curve) >= 0 && static_cast<int>(curve) < fadeCurveCount; }
// Names as saved in a project and shown in menus.
inline const char* fadeCurveKey(FadeCurve curve) noexcept {
    switch (curve) {
    case FadeCurve::linear: return "linear"; case FadeCurve::equalPower: return "equalPower"; case FadeCurve::slow: return "slow";
    case FadeCurve::fast: return "fast"; case FadeCurve::sCurve: return "sCurve";
    }
    return "linear";
}
inline const char* fadeCurveLabel(FadeCurve curve) noexcept {
    switch (curve) {
    case FadeCurve::linear: return "Linear"; case FadeCurve::equalPower: return "Equal power"; case FadeCurve::slow: return "Slow (exponential)";
    case FadeCurve::fast: return "Fast (logarithmic)"; case FadeCurve::sCurve: return "S-curve";
    }
    return "Linear";
}
// Which fade of a region a shape is for.
enum class FadeEdge { in, out, crossfade };

// Source seconds at musical content ticks. Trims/splits retain this map and
// advance Region::offset, so markers remain attached to the same source audio.
// stretch (WARP-04): pitch-preserving like pitchPreserving, but stretched live in the audio callback (LiveStretch.h), so it
// follows tempo and marker edits at once and never waits for a cache. repitch is the same live read by resampling.
enum class WarpMode { pitchPreserving, repitch, stretch };

struct WarpMarker {
    std::int64_t tick{};
    double seconds{};
    bool operator==(const WarpMarker&) const = default;
};
inline constexpr std::size_t maxWarpMarkers = 256;
inline bool validWarp(const std::vector<WarpMarker>& markers) noexcept {
    if (markers.empty()) return true;
    if (markers.size() < 2 || markers.size() > maxWarpMarkers) return false;
    for (std::size_t i = 0; i < markers.size(); ++i) {
        const auto& m = markers[i];
        if (m.tick < 0 || m.tick > maxLength || !std::isfinite(m.seconds) || m.seconds < 0 || m.seconds > 1.0e9
            || (i && (m.tick <= markers[i-1].tick || m.seconds <= markers[i-1].seconds))) return false;
    }
    return true;
}
inline double warpSeconds(const std::vector<WarpMarker>& markers, double tick) noexcept {
    if (markers.size() < 2) return 0;
    auto after = std::upper_bound(markers.begin(), markers.end(), tick, [](double t, const WarpMarker& m) { return t < m.tick; });
    const auto b = after == markers.begin() ? std::next(after) : after == markers.end() ? std::prev(after) : after;
    const auto a = std::prev(b);
    return a->seconds + (tick - a->tick) * (b->seconds - a->seconds) / static_cast<double>(b->tick - a->tick);
}
inline double warpTick(const std::vector<WarpMarker>& markers, double seconds) noexcept {
    if (markers.size() < 2) return 0;
    auto after = std::upper_bound(markers.begin(), markers.end(), seconds, [](double t, const WarpMarker& m) { return t < m.seconds; });
    const auto b = after == markers.begin() ? std::next(after) : after == markers.end() ? std::prev(after) : after;
    const auto a = std::prev(b);
    return a->tick + (seconds - a->seconds) * static_cast<double>(b->tick - a->tick) / (b->seconds - a->seconds);
}

inline constexpr bool validClipPitch(int semitones, int cents) noexcept {
    return semitones >= -24 && semitones <= 24 && cents >= -100 && cents <= 100;
}

// PARITY-18 part 2: a point of an audio clip's volume or pan envelope. `tick` counts the clip's content, like a
// warp marker (Region::offset), so trimming or splitting a clip leaves every point over the same audio.
struct EnvelopePoint {
    std::int64_t tick{};
    float value{};
    bool operator==(const EnvelopePoint&) const = default;
};
inline constexpr std::size_t maxEnvelopePoints = 64;
// T1-07: an envelope may repeat at its own length instead of following the clip. `loop` in ticks, 0 follows the clip.
inline double envelopeTick(double tick, std::int64_t loop) noexcept {
    return loop > 0 && tick > 0.0 ? std::fmod(tick, static_cast<double>(loop)) : tick;
}
// Volume multiplies the clip's gain (0 to 2); pan turns one side down (-1 left to 1 right).
// PARITY-18 / T1-07 residual: velocity multiplies note velocity (0 to 2); cc is 0 to 1 (sent as CC1).
enum class ClipEnvelopeTarget { volume, pan, velocity, cc };
inline constexpr const char* envelopeTargetName(ClipEnvelopeTarget target) noexcept {
    switch (target) {
    case ClipEnvelopeTarget::volume: return "volume";
    case ClipEnvelopeTarget::pan: return "pan";
    case ClipEnvelopeTarget::velocity: return "velocity";
    case ClipEnvelopeTarget::cc: return "cc";
    }
    return "volume";
}
inline bool envelopeTargetFromName(std::string_view name, ClipEnvelopeTarget& out) noexcept {
    if (name == "volume") { out = ClipEnvelopeTarget::volume; return true; }
    if (name == "pan") { out = ClipEnvelopeTarget::pan; return true; }
    if (name == "velocity") { out = ClipEnvelopeTarget::velocity; return true; }
    if (name == "cc") { out = ClipEnvelopeTarget::cc; return true; }
    return false;
}
inline float envelopeLow(ClipEnvelopeTarget target) noexcept {
    return target == ClipEnvelopeTarget::pan ? -1.0f : 0.0f;
}
inline float envelopeHigh(ClipEnvelopeTarget target) noexcept {
    switch (target) {
    case ClipEnvelopeTarget::volume: case ClipEnvelopeTarget::velocity: return 2.0f;
    case ClipEnvelopeTarget::pan: case ClipEnvelopeTarget::cc: return 1.0f;
    }
    return 1.0f;
}
inline double envelopeFallback(ClipEnvelopeTarget target) noexcept {
    return target == ClipEnvelopeTarget::volume || target == ClipEnvelopeTarget::velocity ? 1.0 : 0.0;
}
// Maps a 0..1 vertical part of the editor to the target's stored value.
inline float envelopeValueFromPart(ClipEnvelopeTarget target, float part) noexcept {
    const float p = std::clamp(part, 0.0f, 1.0f);
    return envelopeLow(target) + p * (envelopeHigh(target) - envelopeLow(target));
}
inline float envelopePartFromValue(ClipEnvelopeTarget target, float value) noexcept {
    const float span = envelopeHigh(target) - envelopeLow(target);
    return span > 0.0f ? (value - envelopeLow(target)) / span : 0.0f;
}
inline bool validEnvelope(const std::vector<EnvelopePoint>& points, ClipEnvelopeTarget target) noexcept {
    const float low = envelopeLow(target), high = envelopeHigh(target);
    if (points.size() > maxEnvelopePoints) return false;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto& p = points[i];
        if (p.tick < 0 || p.tick > maxLength || !std::isfinite(p.value) || p.value < low || p.value > high || (i > 0 && p.tick <= points[i - 1].tick)) return false;
    }
    return true;
}
// The envelope's value at content tick `tick`: straight between points, held past the ends, `fallback` with no points.
// No allocation, so the audio thread may call it.
template <class Point>
double envelopeValue(const Point* points, std::size_t count, double tick, double fallback) noexcept {
    if (count == 0) return fallback;
    if (tick <= static_cast<double>(points[0].tick)) return points[0].value;
    for (std::size_t i = 1; i < count; ++i)
        if (tick < static_cast<double>(points[i].tick)) {
            const auto& a = points[i - 1]; const auto& b = points[i];
            return a.value + (static_cast<double>(b.value) - a.value) * (tick - static_cast<double>(a.tick)) / static_cast<double>(b.tick - a.tick);
        }
    return points[count - 1].value;
}
inline double envelopeValue(const std::vector<EnvelopePoint>& points, double tick, double fallback) noexcept {
    return envelopeValue(points.data(), points.size(), tick, fallback);
}

struct Region {
    std::uint32_t id{};
    std::uint32_t group{};            // 0: not grouped. Regions sharing a group move, copy and select together.
    int row{};                        // Session track, or rackRowBase + lane
    int source{};                     // Session scene, or Channel Rack pattern index (-1 for a placement clip)
    // A placement clip: the id (library::ClipId) of the clip this region plays instead of a Session cell.
    // 0 for every other region. Regions with the same id share it, so an edit of one is heard in all.
    std::uint64_t clip{};
    std::uint64_t rackClip{};          // explicit rack source; source caches its bank index (format 26)
    std::int64_t start{}, length{ticksPerBar};
    // Where in the source the region begins (nonzero after trimming its left edge).
    // MIDI and rack patterns count ticks, audio counts seconds; both are kept
    // so a region still plays the right part if its clip is replaced by the other kind.
    std::int64_t offset{};
    double audioOffset{};
    std::vector<WarpMarker> warp; // empty: ordinary, unstretched audio
    WarpMode warpMode{WarpMode::pitchPreserving};
    int transpose{}, detune{}; // semitones and cents
    bool liveRepitch() const noexcept { return warpMode == WarpMode::repitch && !warp.empty(); }
    // Live Stretch plays forward and untransposed only (the stretcher reads the source ahead of the playhead); a stretch
    // region that is reversed or transposed falls back to the cached pitch-preserving warp, so it still plays.
    bool liveStretch() const noexcept { return warpMode == WarpMode::stretch && !warp.empty() && !reversed && !pitchShifted(); }
    // Read from the source in the audio callback (either way) instead of from a worker's cache.
    bool liveWarp() const noexcept { return liveRepitch() || liveStretch(); }
    bool pitchShifted() const noexcept { return transpose != 0 || detune != 0; }
    // Live Re-Pitch reads the source in the callback. A pitch-preserving warp or a transpose still needs a worker cache.
    bool needsWarpCache() const noexcept { return pitchShifted() || (!warp.empty() && !liveWarp()); }
    bool validWarpMode() const noexcept { return warpMode == WarpMode::pitchPreserving || warpMode == WarpMode::stretch || liveRepitch(); }
    bool muted{};
    // Non-destructive audio edits. The source file is immutable; playback and export
    // interpret these values when reading it.
    double gain{1.0};
    std::int64_t fadeIn{}, fadeOut{};
    // Ticks at the region's start that overlap the audio region ending exactly there:
    // that region's audio plays on past its end, and the two cross with equal-power curves.
    // Without such a neighbour it is an equal-power fade in.
    std::int64_t crossfade{};
    bool loopSource{}, reversed{};
    // The fades' shapes: straight edge fades and an equal-power crossfade unless chosen otherwise (format 27).
    FadeCurve fadeInCurve{FadeCurve::linear}, fadeOutCurve{FadeCurve::linear}, crossfadeCurve{FadeCurve::equalPower};
    std::int64_t end() const noexcept { return start + length; }
    bool isPattern() const noexcept { return isPatternRow(row); }
    bool ownsClip() const noexcept { return clip != 0; }
    // Plays a Session cell (row, source), as opposed to a rack pattern or a placement clip.
    bool playsCell() const noexcept { return !isPattern() && clip == 0; }
    // The parked track version this region belongs to (Timeline::parked); 0 everywhere else.
    std::uint32_t version{};
    std::vector<EnvelopePoint> volumeEnvelope, panEnvelope;   // audio and MIDI clips, never rack patterns
    std::vector<EnvelopePoint> velocityEnvelope, ccEnvelope;  // MIDI clips only (format 124); CC is CC1
    std::int64_t volumeLoop{}, panLoop{};   // each envelope's own repeat length; 0 follows the clip
    std::int64_t velocityLoop{}, ccLoop{};
    const std::vector<EnvelopePoint>& envelope(ClipEnvelopeTarget target) const noexcept {
        switch (target) {
        case ClipEnvelopeTarget::volume: return volumeEnvelope;
        case ClipEnvelopeTarget::pan: return panEnvelope;
        case ClipEnvelopeTarget::velocity: return velocityEnvelope;
        case ClipEnvelopeTarget::cc: return ccEnvelope;
        }
        return volumeEnvelope;
    }
    std::vector<EnvelopePoint>& envelope(ClipEnvelopeTarget target) noexcept {
        return const_cast<std::vector<EnvelopePoint>&>(std::as_const(*this).envelope(target));
    }
    std::int64_t envelopeLoop(ClipEnvelopeTarget target) const noexcept {
        switch (target) {
        case ClipEnvelopeTarget::volume: return volumeLoop;
        case ClipEnvelopeTarget::pan: return panLoop;
        case ClipEnvelopeTarget::velocity: return velocityLoop;
        case ClipEnvelopeTarget::cc: return ccLoop;
        }
        return 0;
    }
    std::int64_t& envelopeLoop(ClipEnvelopeTarget target) noexcept {
        switch (target) {
        case ClipEnvelopeTarget::volume: return volumeLoop;
        case ClipEnvelopeTarget::pan: return panLoop;
        case ClipEnvelopeTarget::velocity: return velocityLoop;
        case ClipEnvelopeTarget::cc: return ccLoop;
        }
        return volumeLoop;
    }
    bool validEnvelopes() const noexcept {
        const auto ok = [&](ClipEnvelopeTarget target) {
            return validEnvelope(envelope(target), target)
                && envelopeLoop(target) >= 0 && envelopeLoop(target) <= maxLength
                && (envelopeLoop(target) == 0 || !envelope(target).empty());
        };
        if (!ok(ClipEnvelopeTarget::volume) || !ok(ClipEnvelopeTarget::pan) || !ok(ClipEnvelopeTarget::velocity) || !ok(ClipEnvelopeTarget::cc))
            return false;
        if (isPattern() && (!volumeEnvelope.empty() || !panEnvelope.empty() || !velocityEnvelope.empty() || !ccEnvelope.empty()))
            return false;
        return true;
    }
    bool operator==(const Region&) const = default;
};

// PARITY-32 part 3b / playlists: one named arrangement of a track (a playlist). A row has either none or at least
// two, exactly one active. The active playlist's clips are the row's clips in Timeline::regions; the others wait in
// Timeline::parked. UI and docs call these playlists; the type name stays TrackVersion for the format-110 field.
struct TrackVersion {
    std::uint32_t id{};
    int row{};
    std::string name;
    bool active{};
    bool operator==(const TrackVersion&) const = default;
};
inline constexpr std::size_t maxVersionsPerTrack = 16, maxVersionNameBytes = 64;

struct Marker {
    std::uint32_t id{};
    std::int64_t tick{};
    std::string name;
    std::uint8_t colour{};
    std::string note;   // REQ-13: UTF-8, empty for none
    bool operator==(const Marker&) const = default;
};

using Ids = std::vector<std::uint32_t>;

inline bool contains(const Ids& ids, std::uint32_t id) noexcept {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

// Regions copied from a timeline. Starts are relative to the earliest one.
struct Clipboard {
    std::vector<Region> regions;
    bool empty() const noexcept { return regions.empty(); }
    std::int64_t span() const noexcept {
        std::int64_t end = 0;
        for (const auto& r : regions) end = std::max(end, r.end());
        return end;
    }
    // Drops regions whose track, scene or pattern no longer exists.
    void prune(int tracks, int scenes, int patterns) {
        std::erase_if(regions, [&](const Region& r) {
            if (r.isPattern()) return r.source < 0 || r.source >= patterns;
            if (r.ownsClip()) return r.row < 0 || r.row >= tracks;
            return r.row < 0 || r.row >= tracks || r.source < 0 || r.source >= scenes;
        });
    }
};

struct Section {
    std::uint32_t id{};
    std::int64_t start{}, end{}; // musical ticks, end exclusive
    std::string name;
    std::uint8_t colour{};
    bool operator==(const Section&) const = default;
};

struct Timeline {
    int lengthBars{defaultBars};
    bool loopEnabled{false};
    std::int64_t loopStart{0}, loopEnd{4 * ticksPerBar};
    std::vector<Region> regions;
    std::vector<Region> frozenOriginals; // Original arranged clips, silent until unfreeze.
    int freezeBaseLengthBars{};
    std::vector<Region> takes; // Preserved recording passes, not played directly.
    std::vector<TrackVersion> versions; // in the order they were made, row by row mixed
    std::vector<Region> parked;         // clips of the versions not playing
    std::vector<Marker> markers;   // ascending by tick
    std::vector<Section> sections; // ascending, non-overlapping ranges
    std::vector<SongChord> chords; // independent shared harmonic context, ascending/non-overlapping
    std::vector<automation::Lane> automationLanes;
    // Missing plugins retain their lanes; an orphan must never bind to a replacement.
    static constexpr std::size_t maxParameterLanes = 1024;
    std::vector<automation::ParameterLane> parameterLanes;
    // Rack macro lanes (RACK-01 part 2, format 41), one per rack and macro. A rack that is deleted keeps its lanes.
    static constexpr std::size_t maxMacroLanes = 1024;
    std::vector<automation::MacroLane> macroLanes;
    // MIDI FX parameter lanes (PARITY-09, format 78), one per track, device and parameter.
    static constexpr std::size_t maxMidiFxLanes = 1024;
    std::vector<automation::MidiFxLane> midiFxLanes;
    // The tempo before the first tempo change. The owner keeps it equal to the
    // project tempo; it is not part of the timeline's content.
    double tempo{120.0};
    // Tempo changes, ascending by tick, each after tick 0 and inside the song.
    std::vector<TempoChange> tempoChanges;
    // Time signature changes, ascending by bar, each inside the song.
    std::vector<MeterChange> meterChanges;

    MeterMap meterMap() const noexcept { return {meterChanges}; }
    std::int64_t length() const noexcept { return meterMap().tickOfBar(lengthBars); }
    std::int64_t tickOfBar(std::int64_t bar) const noexcept { return meterMap().tickOfBar(bar); }

    // ---- tempo map --------------------------------------------------------------
    double baseTempo() const noexcept { return std::isfinite(tempo) && tempo > 0.0 ? tempo : 120.0; }
    TempoMap tempoMap() const noexcept { return {tempoChanges, baseTempo()}; }
    double tempoAt(double tick) const noexcept { return tempoMap().tempoAt(tick); }
    double secondsBetween(double from, double to) const noexcept { return tempoMap().secondsBetween(from, to); }
    double tickAfter(double from, double seconds) const noexcept { return tempoMap().tickAfter(from, seconds); }
    double nextTempoChange(double tick) const noexcept { return tempoMap().nextChange(tick); }

    // ---- queries ----------------------------------------------------------------
    const Region* find(std::uint32_t id) const noexcept {
        for (const auto& r : regions) if (r.id == id) return &r;
        return nullptr;
    }
    Region* find(std::uint32_t id) noexcept {
        return const_cast<Region*>(static_cast<const Timeline&>(*this).find(id));
    }
    // The region that covers `tick` on `row`, or nullptr.
    const Region* regionAt(int row, std::int64_t tick) const noexcept {
        for (const auto& r : regions) if (r.row == row && tick >= r.start && tick < r.end()) return &r;
        return nullptr;
    }
    // Regions on rows rowLo..rowHi that overlap [from, to): what a marquee box selects.
    Ids idsIn(int rowLo, int rowHi, std::int64_t from, std::int64_t to) const {
        if (rowLo > rowHi) std::swap(rowLo, rowHi);
        if (from > to) std::swap(from, to);
        Ids ids;
        for (const auto& r : regions)
            if (r.row >= rowLo && r.row <= rowHi && r.start < to && r.end() > from) ids.push_back(r.id);
        return ids;
    }
    // `ids` plus every region grouped with any of them.
    Ids expandGroups(const Ids& ids) const {
        Ids out;
        std::vector<std::uint32_t> groups;
        for (const auto& r : regions)
            if (contains(ids, r.id) && r.group != 0) groups.push_back(r.group);
        for (const auto& r : regions)
            if (contains(ids, r.id) || (r.group != 0 && std::find(groups.begin(), groups.end(), r.group) != groups.end()))
                out.push_back(r.id);
        return out;
    }
    // End of the last region or marker: the song cannot be shortened below it.
    std::int64_t contentEnd() const noexcept {
        std::int64_t end = 0;
        for (const auto& r : regions) end = std::max(end, r.end());
        for (const auto& r : takes) end = std::max(end, r.end());
        for (const auto& r : parked) end = std::max(end, r.end());
        for (const auto& r : frozenOriginals) end = std::max(end, r.end());
        for (const auto& m : markers) end = std::max(end, m.tick);
        for (const auto& s : sections) end = std::max(end, s.end);
        for (const auto& c : chords) end = std::max(end, c.end);
        for (const auto& c : tempoChanges) end = std::max(end, c.tick);
        for (const auto& lane : automationLanes) if (!lane.points.empty()) end = std::max(end, lane.points.back().tick);
        for (const auto& lane : parameterLanes) if (!lane.points.empty()) end = std::max(end, lane.points.back().tick);
        for (const auto& lane : macroLanes) if (!lane.points.empty()) end = std::max(end, lane.points.back().tick);
        for (const auto& lane : midiFxLanes) if (!lane.points.empty()) end = std::max(end, lane.points.back().tick);
        return end;
    }
    int minLengthBars() const noexcept {
        std::int64_t bars = std::max<std::int64_t>(1, meterMap().barsCovering(contentEnd()));
        if (!meterChanges.empty()) bars = std::max<std::int64_t>(bars, meterChanges.back().bar + 1);
        return static_cast<int>(std::min<std::int64_t>(bars, maxBars));
    }
    bool hasRegions() const noexcept { return !regions.empty(); }

    // ---- whole-timeline rules -----------------------------------------------------
    bool valid(int tracks = maxSessionTracks, int scenes = maxSessionScenes, int patterns = rack::maxPatterns) const {
        if (lengthBars < 1 || lengthBars > maxBars || regions.size() > maxRegions || markers.size() > maxMarkers || sections.size() > maxSections || chords.size() > maxChords) return false;
        if (freezeBaseLengthBars < 0 || freezeBaseLengthBars > maxBars || frozenOriginals.size() > maxRegions) return false;
        if (!frozenOriginals.empty()) {
            for (const auto& r : frozenOriginals) if (r.isPattern()) return false;
            auto original = *this; original.regions = frozenOriginals; original.frozenOriginals.clear();
            if (!original.valid(tracks,scenes,patterns)) return false;
        }
        if (!versionsValid(tracks, scenes, patterns)) return false;
        if (takes.size() > maxTakes) return false;
        for (std::size_t i = 0; i < takes.size(); ++i) {
            const auto& r = takes[i];
            if (!r.validEnvelopes() || !r.validWarpMode() || !validClipPitch(r.transpose, r.detune) || (r.pitchShifted() && !r.playsCell()) || !validWarp(r.warp) || r.id == 0 || r.row < 0 || r.row >= tracks || (r.ownsClip() ? r.source != -1 : r.source < 0 || r.source >= scenes)
                || r.start < 0 || r.start > length() || r.length < 1 || r.length > length() - r.start
                || r.offset < 0 || r.offset > maxLength || !std::isfinite(r.audioOffset) || r.audioOffset < 0
                || !std::isfinite(r.gain) || r.gain < 0 || r.gain > 64
                || r.fadeIn < 0 || r.fadeOut < 0 || r.crossfade < 0 || r.fadeIn > r.length
                || r.fadeOut > r.length || r.crossfade > r.length || r.group != 0 || r.rackClip != 0) return false;
            for (std::size_t j = 0; j < i; ++j) if (takes[j].id == r.id) return false;
        }
        if (meterChanges.size() > maxMeterChanges || length() > maxLength) return false;
        for (std::size_t i = 0; i < meterChanges.size(); ++i) {
            const auto& c = meterChanges[i];
            if (c.bar < 0 || c.bar >= lengthBars || !validMeter(c.numerator, c.denominator) || (i > 0 && c.bar <= meterChanges[i - 1].bar)) return false;
        }
        if (tempoChanges.size() > maxTempoChanges) return false;
        for (std::size_t i = 0; i < tempoChanges.size(); ++i) {
            const auto& c = tempoChanges[i];
            if (c.tick <= 0 || c.tick > length() || !validTempo(c.bpm) || (i > 0 && c.tick <= tempoChanges[i - 1].tick)) return false;
        }
        if (automationLanes.size() > static_cast<std::size_t>(tracks) * automation::parametersPerTrack) return false;
        for (std::size_t i = 0; i < automationLanes.size(); ++i) {
            const auto& lane = automationLanes[i];
            if (!lane.valid(tracks, length())) return false;
            for (std::size_t j = 0; j < i; ++j)
                if (automationLanes[j].track == lane.track && automationLanes[j].parameter == lane.parameter) return false;
        }
        if (loopStart < 0 || loopEnd > length() || loopEnd - loopStart < ticksPerStep) return false;
        if (parameterLanes.size() > maxParameterLanes) return false;
        for (std::size_t i = 0; i < parameterLanes.size(); ++i) {
            if (!parameterLanes[i].valid(length())) return false;
            for (std::size_t j = 0; j < i; ++j)
                if (parameterLanes[i].target == parameterLanes[j].target) return false;
        }
        if (macroLanes.size() > maxMacroLanes) return false;
        for (std::size_t i = 0; i < macroLanes.size(); ++i) {
            if (!macroLanes[i].valid(length())) return false;
            for (std::size_t j = 0; j < i; ++j)
                if (macroLanes[i].track == macroLanes[j].track && macroLanes[i].macro == macroLanes[j].macro) return false;
        }
        if (midiFxLanes.size() > maxMidiFxLanes) return false;
        for (std::size_t i = 0; i < midiFxLanes.size(); ++i) {
            if (!midiFxLanes[i].valid(tracks, length())) return false;
            for (std::size_t j = 0; j < i; ++j)
                if (midiFxLanes[i].track == midiFxLanes[j].track && midiFxLanes[i].device == midiFxLanes[j].device
                    && midiFxLanes[i].param == midiFxLanes[j].param) return false;
        }
        std::vector<const Region*> order;
        order.reserve(regions.size());
        for (const auto& r : regions) {
            if (!r.validEnvelopes() || !r.validWarpMode() || !validClipPitch(r.transpose, r.detune) || (r.pitchShifted() && !r.playsCell()) || !validWarp(r.warp) || (!r.warp.empty() && r.isPattern()) || r.id == 0 || r.start < 0 || r.length < 1 || r.end() > length() || r.offset < 0
                || !std::isfinite(r.audioOffset) || r.audioOffset < 0.0 || !std::isfinite(r.gain) || r.gain < 0.0 || r.gain > 64.0
                || r.fadeIn < 0 || r.fadeOut < 0 || r.fadeIn > r.length || r.fadeOut > r.length
                || r.crossfade < 0 || r.crossfade > r.length
                || !validFadeCurve(r.fadeInCurve) || !validFadeCurve(r.fadeOutCurve) || !validFadeCurve(r.crossfadeCurve)) return false;
            if (!r.isPattern() && r.rackClip != 0) return false;
            if (r.isPattern()) { if (r.clip != 0 || r.source < 0 || r.source >= patterns) return false; }
            else if (r.row < 0 || r.row >= tracks) return false;
            else if (r.ownsClip() ? r.source != -1 : r.source < 0 || r.source >= scenes) return false;
            order.push_back(&r);
        }
        std::sort(order.begin(), order.end(), [](const Region* a, const Region* b) {
            return a->row != b->row ? a->row < b->row : a->start < b->start;
        });
        for (std::size_t i = 1; i < order.size(); ++i)
            if (order[i]->row == order[i - 1]->row && order[i]->start < order[i - 1]->end()) return false;
        std::vector<std::uint32_t> ids;
        for (const auto& r : regions) ids.push_back(r.id);
        std::int64_t sectionEnd = 0;
        for (const auto& s : sections) {
            if (!s.id || s.start < sectionEnd || s.start < 0 || s.start > length() || s.end > length() || s.end < s.start || s.end - s.start < ticksPerStep
                || s.name.empty() || cleanName(s.name) != s.name) return false;
            sectionEnd = s.end; ids.push_back(s.id);
        }
        std::int64_t chordEnd = 0;
        for (const auto& c : chords) {
            if (!c.id || c.start < chordEnd || c.start < 0 || c.start > length() || c.end > length() || c.end < c.start
                || c.end - c.start < ticksPerStep || !validChordRoot(c.root) || !validChordQuality(c.quality)) return false;
            chordEnd = c.end; ids.push_back(c.id);
        }
        std::sort(ids.begin(), ids.end());
        if (std::adjacent_find(ids.begin(), ids.end()) != ids.end()) return false;
        ids.clear();
        std::int64_t previous = 0;
        for (const auto& m : markers) {
            if (m.id == 0 || m.tick < 0 || m.tick > length() || m.tick < previous
                || m.name.size() > static_cast<std::size_t>(maxMarkerNameBytes)) return false;
            previous = m.tick;
            ids.push_back(m.id);
        }
        std::sort(ids.begin(), ids.end());
        return std::adjacent_find(ids.begin(), ids.end()) == ids.end();
    }

    // Same song, whatever the tempo bookkeeping.
    bool operator==(const Timeline& o) const noexcept {
        return lengthBars == o.lengthBars && loopEnabled == o.loopEnabled && loopStart == o.loopStart
            && loopEnd == o.loopEnd && regions == o.regions && frozenOriginals == o.frozenOriginals && freezeBaseLengthBars == o.freezeBaseLengthBars && takes == o.takes && versions == o.versions && parked == o.parked && markers == o.markers && automationLanes == o.automationLanes && parameterLanes == o.parameterLanes && macroLanes == o.macroLanes && midiFxLanes == o.midiFxLanes
            && tempoChanges == o.tempoChanges && meterChanges == o.meterChanges && sections == o.sections && chords == o.chords;
    }
    // Would the audio engine play these two identically? Names, colours, ids and
    // groups do not change the sound, so editing them must not republish the song.
    bool playbackEquals(const Timeline& o) const noexcept {
        if (lengthBars != o.lengthBars || loopEnabled != o.loopEnabled || loopStart != o.loopStart
            || loopEnd != o.loopEnd || regions.size() != o.regions.size() || automationLanes != o.automationLanes || parameterLanes != o.parameterLanes || macroLanes != o.macroLanes || midiFxLanes != o.midiFxLanes
            || tempoChanges != o.tempoChanges || meterChanges != o.meterChanges) return false;
        for (std::size_t i = 0; i < regions.size(); ++i) {
            const auto& a = regions[i]; const auto& b = o.regions[i];
            if (a.row != b.row || a.source != b.source || a.clip != b.clip || a.rackClip != b.rackClip || a.start != b.start || a.length != b.length
                || a.warp != b.warp || a.warpMode != b.warpMode || a.transpose != b.transpose || a.detune != b.detune || a.offset != b.offset || a.audioOffset != b.audioOffset || a.gain != b.gain
                || a.volumeEnvelope != b.volumeEnvelope || a.panEnvelope != b.panEnvelope
                || a.velocityEnvelope != b.velocityEnvelope || a.ccEnvelope != b.ccEnvelope
                || a.volumeLoop != b.volumeLoop || a.panLoop != b.panLoop || a.velocityLoop != b.velocityLoop || a.ccLoop != b.ccLoop
                || a.fadeIn != b.fadeIn || a.fadeOut != b.fadeOut || a.crossfade != b.crossfade || a.loopSource != b.loopSource
                || a.reversed != b.reversed || a.muted != b.muted
                || a.fadeInCurve != b.fadeInCurve || a.fadeOutCurve != b.fadeOutCurve || a.crossfadeCurve != b.crossfadeCurve) return false;
        }
        return true;
    }

    // ---- placing and editing regions ------------------------------------------------
    // Places a new region, overwriting whatever it lands on. Returns false (and
    // changes nothing) when the placement is not valid.
    bool place(Region r, std::uint32_t* idOut = nullptr) {
        Timeline next = *this;
        r.id = newId();
        if (r.length < 1 || r.start < 0 || !next.ensureLength(r.end())) return false;
        next.carve(r.row, r.start, r.end());
        next.regions.push_back(r);
        if (!adopt(std::move(next))) return false;
        if (idOut != nullptr) *idOut = r.id;
        return true;
    }
    // REQ-08: adds another project's regions on new rows as they are (their fades and overlaps included).
    bool importRegions(std::vector<Region> incoming) {
        Timeline next = *this;
        for (auto& r : incoming) {
            r.id = newId();
            if (r.length < 1 || r.start < 0 || !next.ensureLength(r.end())) return false;
            next.regions.push_back(r);
        }
        return adopt(std::move(next));
    }
    bool freezeTrack(int row, int scene, std::int64_t renderedTicks, double cacheGain=1.0) {
        if (!isTrackRow(row) || scene < 0 || scene >= maxSessionScenes || renderedTicks < 1 || renderedTicks > maxLength) return false;
        if (std::any_of(frozenOriginals.begin(),frozenOriginals.end(),[=](const Region& r){return r.row==row;})) return false;
        Timeline next=*this;
        for (const auto& r : regions) if (r.row==row) {
            // Cross-track groups must be ungrouped first; don't silently lose their structure.
            if (r.group != 0 && std::any_of(regions.begin(),regions.end(),[&](const Region& other){return other.group==r.group && other.row!=row;})) return false;
            next.frozenOriginals.push_back(r);
        }
        if (next.frozenOriginals == frozenOriginals) return false;
        std::erase_if(next.regions,[=](const Region& r){return r.row==row;});
        Region cached; cached.row=row; cached.source=scene; cached.length=renderedTicks;cached.gain=cacheGain;
        if (!next.place(cached)) return false;
        return adopt(std::move(next));
    }
    bool unfreezeTrack(int row) {
        Timeline next=*this;
        bool found=false;
        for (const auto& r : frozenOriginals) if (r.row==row) { next.regions.push_back(r); found=true; }
        if (!found) return false;
        // Remove only the active cache, not the originals just appended.
        std::erase_if(next.regions,[&](const Region& r){
            return r.row==row && std::none_of(frozenOriginals.begin(),frozenOriginals.end(),[&](const Region& original){return original.id==r.id;});
        });
        std::erase_if(next.frozenOriginals,[=](const Region& r){return r.row==row;});
        return adopt(std::move(next));
    }

    // Retain the unedited pass and place its active copy atomically.
    bool recordTake(Region region) { return recordTakes({std::move(region)}, 0); }
    // The passes of one loop recording, in the order they were played: every pass is kept as a take and
    // the `active` one is put on the arrangement. Ids of the new takes go to `ids` when given.
    bool recordTakes(std::vector<Region> passes, std::size_t active, Ids* ids = nullptr) {
        if (passes.empty() || active >= passes.size() || takes.size() + passes.size() > maxTakes) return false;
        Timeline next = *this;
        Ids made;
        for (auto& region : passes) {
            if (region.isPattern() || region.start < 0 || region.start > maxLength
                || region.length < 1 || region.length > maxLength - region.start) return false;
            region.id = newId(); region.group = 0;
            next.takes.push_back(region);
            made.push_back(region.id);
        }
        if (!next.place(passes[active])) return false;
        if (!adopt(std::move(next))) return false;
        if (ids != nullptr) *ids = std::move(made);
        return true;
    }
    // A range comp edits only the active arrangement. Original take stays intact.
    bool compTake(std::uint32_t id, std::int64_t from, std::int64_t to) {
        const auto found = std::find_if(takes.begin(), takes.end(), [=](const Region& r) { return r.id == id; });
        if (found == takes.end() || from < found->start || to > found->end() || to <= from
            || found->reversed || found->loopSource) return false;
        Region piece = *found;
        const auto delta = from - piece.start;
        piece.audioOffset = piece.warp.empty() ? piece.audioOffset + secondsBetween(static_cast<double>(piece.start), static_cast<double>(from)) : std::max(0.0, warpSeconds(piece.warp, static_cast<double>(piece.offset + delta)));
        piece.offset += delta; piece.start = from; piece.length = to - from;
        piece.muted = false; piece.group = 0; piece.crossfade = 0;
        // Five-millisecond edge fades avoid hard edits; users can refine/crossfade
        // the resulting ordinary audio clips with existing Song editing tools.
        const auto edge = std::min(piece.length / 2, std::max<std::int64_t>(1,
            static_cast<std::int64_t>(std::llround(tickAfter(static_cast<double>(from), 0.005) - static_cast<double>(from)))));
        piece.fadeIn = piece.fadeOut = piece.ownsClip() ? 0 : edge;   // notes need no edge fades
        Timeline next = *this;
        next.carve(piece.row, from, to);
        for (auto& remaining : next.regions) clampFades(remaining);
        piece.id = newId(); next.regions.push_back(piece);
        return adopt(std::move(next));
    }
    // The song ranges, in order, where the arrangement plays take `id` as it was recorded: an unmuted clip of
    // the take's track and source whose audio lines up with the take there (the pass placed when recording,
    // or a comp from it). `tempo` is the song's tempo map, which turns ticks into seconds of the take's file.
    std::vector<std::pair<std::int64_t, std::int64_t>> takePlays(std::uint32_t id, const TempoMap& tempo) const {
        std::vector<std::pair<std::int64_t, std::int64_t>> parts;
        const auto found = std::find_if(takes.begin(), takes.end(), [=](const Region& r) { return r.id == id; });
        if (found == takes.end()) return parts;
        for (const auto& r : regions) {
            if (r.row != found->row || r.source != found->source || r.clip != found->clip || r.muted || r.reversed || r.loopSource) continue;
            const auto from = std::max(r.start, found->start), to = std::min(r.end(), found->end());
            if (to <= from) continue;
            const double expected = found->audioOffset + tempo.secondsBetween(static_cast<double>(found->start), static_cast<double>(r.start));
            if (found->ownsClip() ? r.offset != found->offset + (r.start - found->start) : std::abs(r.audioOffset - expected) > 1e-6) continue;
            parts.emplace_back(from, to);
        }
        std::sort(parts.begin(), parts.end());
        return parts;
    }
    // A whole-bar placement of a Session clip, as the old bar-based arrangement made them.
    bool placeBars(int track, int scene, int startBar, int lengthBarCount, std::uint32_t* idOut = nullptr) {
        Region r;
        r.row = track; r.source = scene;
        r.start = tickOfBar(startBar);
        r.length = tickOfBar(static_cast<std::int64_t>(startBar) + lengthBarCount) - r.start;
        return place(r, idOut);
    }

    // Moves regions by a number of ticks and, for rack patterns, a number of lanes.
    // Session clips stay on their own track's row: a clip belongs to its track.
    // Nothing moves before the start. What the regions land on is overwritten.
    bool move(const Ids& ids, std::int64_t deltaTicks, int deltaRows = 0, Ids* moved = nullptr) {
        Timeline next = *this;
        std::vector<Region> carried;
        for (const auto& r : next.regions) if (contains(ids, r.id)) carried.push_back(r);
        if (carried.empty()) return false;
        std::int64_t minStart = maxLength, maxEnd = 0;
        int minLane = rowCount, maxLane = -1;
        for (const auto& r : carried) {
            minStart = std::min(minStart, r.start); maxEnd = std::max(maxEnd, r.end());
            if (r.isPattern()) { minLane = std::min(minLane, r.row); maxLane = std::max(maxLane, r.row); }
        }
        deltaTicks = std::clamp(deltaTicks, -minStart, maxLength - maxEnd);
        deltaRows = maxLane < 0 ? 0 : std::clamp(deltaRows, rackRowBase - minLane, rowCount - 1 - maxLane);
        if (deltaTicks == 0 && deltaRows == 0) return false;
        std::erase_if(next.regions, [&](const Region& r) { return contains(ids, r.id); });
        next.ensureLength(maxEnd + deltaTicks);
        for (auto& r : carried) {
            r.start += deltaTicks;
            if (r.isPattern()) r.row += deltaRows;
            next.carve(r.row, r.start, r.end());
        }
        for (const auto& r : carried) next.regions.push_back(r);
        if (!adopt(std::move(next))) return false;
        if (moved != nullptr) for (const auto& r : carried) moved->push_back(r.id);
        return true;
    }

    // Moves the left edge of one region, revealing or hiding the start of its
    // source. It cannot pass the region before it, its own end, or the start of
    // the source (there is nothing before that to reveal).
    bool trimStart(std::uint32_t id, std::int64_t newStart) {
        Timeline next = *this;
        Region* r = next.find(id);
        if (r == nullptr) return false;
        // Source that lies before the region's start, in ticks, for MIDI and for audio alike.
        const auto audioRoom = static_cast<std::int64_t>(std::floor(static_cast<double>(r->start)
            - tickAfter(static_cast<double>(r->start), -r->audioOffset) + 1e-9));
        std::int64_t lowest = std::max<std::int64_t>(0, r->start - (r->warp.empty() ? std::min(r->offset, audioRoom) : r->offset));
        for (const auto& o : next.regions)
            if (o.id != id && o.row == r->row && o.end() <= r->start) lowest = std::max(lowest, o.end());
        newStart = std::clamp(newStart, lowest, r->end() - 1);
        if (newStart == r->start) return false;
        next.trimLeftBy(*r, newStart - r->start);
        clampFades(*r);
        return adopt(std::move(next));
    }
    // Moves the right edge of one region. It cannot pass the next region on its row.
    bool trimEnd(std::uint32_t id, std::int64_t newEnd) {
        Timeline next = *this;
        Region* r = next.find(id);
        if (r == nullptr) return false;
        std::int64_t highest = maxLength;
        for (const auto& o : next.regions)
            if (o.id != id && o.row == r->row && o.start >= r->end()) highest = std::min(highest, o.start);
        newEnd = std::clamp(newEnd, r->start + 1, highest);
        if (newEnd == r->end()) return false;
        r->length = newEnd - r->start;
        clampFades(*r);
        next.ensureLength(newEnd);
        return adopt(std::move(next));
    }

    // Moves the right edge of one audio region and time-stretches its audio to fit (PARITY-16): the same part of the
    // source then fills the new length, through warp markers. The edge cannot pass the next region on its row, and the
    // audio cannot be stretched past 8x or squeezed past 1/8 of its own running time.
    // Replaces one of a clip's envelopes, and its repeat length when one is given. No points removes both.
    bool setEnvelope(std::uint32_t id, ClipEnvelopeTarget target, std::vector<EnvelopePoint> points, std::optional<std::int64_t> loop = {}) {
        Timeline next = *this;
        Region* r = next.find(id);
        if (r == nullptr || r->isPattern() || !validEnvelope(points, target)) return false;
        auto& envelope = r->envelope(target);
        auto& repeat = r->envelopeLoop(target);
        const std::int64_t length = points.empty() ? 0 : loop.value_or(repeat);
        if (envelope == points && repeat == length) return false;
        envelope = std::move(points);
        repeat = length;
        return adopt(std::move(next));
    }
    bool stretch(std::uint32_t id, std::int64_t newEnd) {
        Timeline next = *this;
        Region* r = next.find(id);
        if (r == nullptr || r->isPattern() || r->loopSource || r->reversed) return false;
        std::int64_t highest = maxLength;
        for (const auto& o : next.regions)
            if (o.id != id && o.row == r->row && o.start >= r->end()) highest = std::min(highest, o.start);
        newEnd = std::clamp(newEnd, r->start + 1, highest);
        if (newEnd == r->end()) return false;
        auto markers = r->warp;
        if (markers.empty()) {
            // Unwarped audio plays in real time, so a marker at each tempo change keeps what is heard where it is.
            const auto at = [&](std::int64_t tick) {
                return WarpMarker{r->offset + tick - r->start,
                                  r->audioOffset + secondsBetween(static_cast<double>(r->start), static_cast<double>(tick))};
            };
            markers.push_back(at(r->start));
            for (const auto& change : tempoChanges)
                if (change.tick > r->start && change.tick < r->end()) markers.push_back(at(change.tick));
            markers.push_back(at(r->end()));
        }
        const std::int64_t length = newEnd - r->start;
        const double source = warpSeconds(markers, static_cast<double>(r->offset + r->length))
                              - warpSeconds(markers, static_cast<double>(r->offset));
        const double ratio = source > 0.0 ? secondsBetween(static_cast<double>(r->start), static_cast<double>(newEnd)) / source : 0.0;
        if (ratio < 0.125 || ratio > 8.0) return false;
        const double factor = static_cast<double>(length) / static_cast<double>(r->length);
        const auto scaled = [factor](std::int64_t tick) { return static_cast<std::int64_t>(std::llround(static_cast<double>(tick) * factor)); };
        for (auto& m : markers) m.tick = scaled(m.tick);
        if (!validWarp(markers)) return false;
        for (auto target : {ClipEnvelopeTarget::volume, ClipEnvelopeTarget::pan, ClipEnvelopeTarget::velocity, ClipEnvelopeTarget::cc}) {
            auto& envelope = r->envelope(target);
            for (auto& p : envelope) p.tick = std::min<std::int64_t>(scaled(p.tick), maxLength);
            envelope.erase(std::unique(envelope.begin(), envelope.end(), [](const EnvelopePoint& a, const EnvelopePoint& b) { return a.tick == b.tick; }), envelope.end());
            auto& repeat = r->envelopeLoop(target);
            if (repeat > 0) repeat = std::clamp<std::int64_t>(scaled(repeat), 1, maxLength);
        }
        r->offset = scaled(r->offset);
        r->length = length;
        r->warp = std::move(markers);
        r->audioOffset = std::max(0.0, warpSeconds(r->warp, static_cast<double>(r->offset)));
        clampFades(*r);
        next.ensureLength(newEnd);
        return adopt(std::move(next));
    }

    // Cuts every listed region that spans `tick` in two. The new right halves are reported.
    bool split(const Ids& ids, std::int64_t tick, Ids* created = nullptr) {
        Timeline next = *this;
        std::vector<Region> rights;
        for (auto& r : next.regions) {
            if (!contains(ids, r.id) || tick <= r.start || tick >= r.end()) continue;
            Region right = r;
            right.id = newId();
            next.trimLeftBy(right, tick - r.start);
            r.length = tick - r.start;
            // A split creates clean internal edges. The original outer-edge fades
            // remain with the halves that still own those boundaries.
            r.fadeOut = 0; right.fadeIn = 0; right.crossfade = 0;
            clampFades(r); clampFades(right);
            rights.push_back(right);
        }
        if (rights.empty()) return false;
        for (const auto& r : rights) next.regions.push_back(r);
        if (!adopt(std::move(next))) return false;
        if (created != nullptr) for (const auto& r : rights) created->push_back(r.id);
        return true;
    }

    // Copies the listed regions to just after the end of the selection, as one unit.
    bool duplicate(const Ids& ids, Ids* created = nullptr) {
        const auto clip = copy(ids);
        if (clip.empty()) return false;
        std::int64_t first = maxLength;
        for (const auto& r : regions) if (contains(ids, r.id)) first = std::min(first, r.start);
        return paste(clip, first + clip.span(), 0, created);
    }

    Clipboard copy(const Ids& ids) const {
        Clipboard clip;
        std::int64_t first = maxLength;
        for (const auto& r : regions) if (contains(ids, r.id)) first = std::min(first, r.start);
        for (const auto& r : regions) {
            if (!contains(ids, r.id)) continue;
            Region c = r;
            c.id = 0; c.start -= first;
            clip.regions.push_back(c);
        }
        return clip;
    }
    // Pastes at `at`, moving rack patterns by `laneDelta` lanes. Copies get new
    // groups of their own. What they land on is overwritten.
    bool paste(const Clipboard& clip, std::int64_t at, int laneDelta = 0, Ids* created = nullptr) {
        if (clip.empty() || at < 0) return false;
        Timeline next = *this;
        std::vector<Region> fresh;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> groupMap;
        for (auto r : clip.regions) {
            r.id = newId();
            r.start += at;
            if (r.isPattern()) {
                r.row += laneDelta;
                if (!isPatternRow(r.row)) return false;
            }
            if (r.group != 0) {
                auto it = std::find_if(groupMap.begin(), groupMap.end(), [&](const auto& p) { return p.first == r.group; });
                if (it == groupMap.end()) { groupMap.emplace_back(r.group, newId()); it = groupMap.end() - 1; }
                r.group = it->second;
            }
            if (!next.ensureLength(r.end())) return false;
            fresh.push_back(r);
        }
        for (const auto& r : fresh) next.carve(r.row, r.start, r.end());
        for (const auto& r : fresh) next.regions.push_back(r);
        if (!adopt(std::move(next))) return false;
        if (created != nullptr) for (const auto& r : fresh) created->push_back(r.id);
        return true;
    }

    bool remove(const Ids& ids) {
        Timeline next = *this;
        const auto before = next.regions.size();
        std::erase_if(next.regions, [&](const Region& r) { return contains(ids, r.id); });
        if (next.regions.size() == before) return false;
        return adopt(std::move(next));
    }
    // Moves the source underneath the region without moving either edit boundary.
    // Positive values move later into the source. Audio offsets follow the tempo map.
    bool slip(const Ids& ids, std::int64_t deltaTicks) {
        if (deltaTicks == 0) return false;
        Timeline next = *this;
        bool changed = false;
        for (auto& r : next.regions) if (contains(ids, r.id)) {
            const auto applied = std::max(deltaTicks, -r.offset);
            if (applied == 0) continue;
            r.offset += applied;
            r.audioOffset = r.warp.empty() ? std::max(0.0, r.audioOffset + secondsBetween(static_cast<double>(r.start), static_cast<double>(r.start + applied))) : std::max(0.0, warpSeconds(r.warp, static_cast<double>(r.offset)));
            changed = true;
        }
        return changed && adopt(std::move(next));
    }
    bool setWarp(std::uint32_t id, std::vector<WarpMarker> markers, std::optional<WarpMode> requested = {}) {
        auto* r = find(id);
        if (!r || r->isPattern() || !validWarp(markers)) return false;
        const auto mode = markers.empty() ? WarpMode::pitchPreserving : requested.value_or(r->warpMode);
        if ((mode != WarpMode::pitchPreserving && mode != WarpMode::repitch && mode != WarpMode::stretch) || (r->warp == markers && r->warpMode == mode)) return false;
        r->warp = std::move(markers);
        r->warpMode = mode;
        return true;
    }
    bool addWarpMarker(std::uint32_t id, std::int64_t tick) {
        const auto* r = find(id);
        if (!r || r->warp.size() < 2 || r->warp.size() >= maxWarpMarkers || tick <= r->warp.front().tick || tick >= r->warp.back().tick) return false;
        auto markers = r->warp;
        const auto at = std::lower_bound(markers.begin(), markers.end(), tick, [](const WarpMarker& m, auto t) { return m.tick < t; });
        if (at != markers.end() && at->tick == tick) return false;
        const auto seconds = warpSeconds(markers, static_cast<double>(tick));
        markers.insert(at, {tick, seconds}); return setWarp(id, std::move(markers));
    }
    bool moveWarpMarker(std::uint32_t id, std::size_t index, std::int64_t tick) {
        const auto* r = find(id);
        if (!r || index == 0 || index + 1 >= r->warp.size() || tick <= r->warp[index-1].tick || tick >= r->warp[index+1].tick) return false;
        auto markers = r->warp; markers[index].tick = tick; return setWarp(id, std::move(markers));
    }
    bool removeWarpMarker(std::uint32_t id, std::size_t index) {
        const auto* r = find(id);
        if (!r || index == 0 || index + 1 >= r->warp.size()) return false;
        auto markers = r->warp; markers.erase(markers.begin() + static_cast<std::ptrdiff_t>(index)); return setWarp(id, std::move(markers));
    }
    bool setLoopSource(const Ids& ids, bool looped) { return editAudio(ids, [=](Region& r) { if (r.loopSource == looped) return false; r.loopSource = looped; return true; }); }
    bool setReversed(const Ids& ids, bool reversed) { return editAudio(ids, [=](Region& r) { if (r.reversed == reversed) return false; r.reversed = reversed; return true; }); }
    bool setPitch(const Ids& ids, int semitones, int cents) {
        if (!validClipPitch(semitones, cents) || ids.empty()) return false;
        for (const auto id : ids) {
            const auto* region = find(id);
            if (!region || !region->playsCell()) return false;
        }
        bool changed = false;
        for (auto& region : regions) if (contains(ids, region.id)
            && (region.transpose != semitones || region.detune != cents)) {
            region.transpose = semitones;
            region.detune = cents;
            changed = true;
        }
        return changed;
    }

    bool setGain(const Ids& ids, double gain) {
        if (!std::isfinite(gain) || gain < 0.0 || gain > 64.0) return false;
        return editAudio(ids, [=](Region& r) { if (std::abs(r.gain - gain) < 1.0e-12) return false; r.gain = gain; return true; });
    }
    bool setFades(const Ids& ids, std::int64_t fadeIn, std::int64_t fadeOut) {
        if (fadeIn < 0 || fadeOut < 0) return false;
        return editAudio(ids, [=](Region& r) { const auto in = std::min(fadeIn, r.length), out = std::min(fadeOut, r.length); if (r.fadeIn == in && r.fadeOut == out) return false; r.fadeIn = in; r.fadeOut = out; return true; });
    }
    // Gives the chosen fade of every selected audio clip a shape. Clips without that fade keep the choice for when they get one.
    bool setFadeCurve(const Ids& ids, FadeEdge edge, FadeCurve curve) {
        if (!validFadeCurve(curve)) return false;
        return editAudio(ids, [=](Region& r) {
            auto& field = edge == FadeEdge::in ? r.fadeInCurve : edge == FadeEdge::out ? r.fadeOutCurve : r.crossfadeCurve;
            if (field == curve) return false;
            field = curve; return true;
        });
    }
    bool clearFades(const Ids& ids) {
        return editAudio(ids, [](Region& r) { if (r.fadeIn == 0 && r.fadeOut == 0 && r.crossfade == 0) return false; r.fadeIn = r.fadeOut = r.crossfade = 0; return true; });
    }
    // One edge of one clip (the fade handles). A clip with a crossfade adjusts that instead of its fade in.
    bool setFadeIn(std::uint32_t id, std::int64_t ticks) {
        if (ticks < 0) return false;
        const Region* r = find(id);
        if (r != nullptr && r->crossfade > 0) return editAudio({id}, [=](Region& e) { const auto v = std::min(ticks, e.length); if (e.crossfade == v || v == 0) return false; e.crossfade = v; return true; });
        return editAudio({id}, [=](Region& e) { const auto v = std::min(ticks, e.length); if (e.fadeIn == v) return false; e.fadeIn = v; return true; });
    }
    bool setFadeOut(std::uint32_t id, std::int64_t ticks) {
        if (ticks < 0) return false;
        return editAudio({id}, [=](Region& e) { const auto v = std::min(ticks, e.length); if (e.fadeOut == v) return false; e.fadeOut = v; return true; });
    }
    // Crosses two touching clips over the first `ticks` of the right one: the left
    // clip's audio plays on past its end while the right one comes in. Their
    // boundaries stay fixed, so the edit is deterministic and fully reversible.
    // The edge fades the crossfade replaces are cleared; 0 removes the crossfade.
    bool crossfade(std::uint32_t leftId, std::uint32_t rightId, std::int64_t ticks) {
        if (ticks < 0) return false;
        Timeline next = *this;
        auto* left = next.find(leftId); auto* right = next.find(rightId);
        if (left == nullptr || right == nullptr || left->isPattern() || left->row != right->row || left->end() != right->start) return false;
        ticks = std::min(ticks, right->length);
        if (right->crossfade == ticks && (ticks == 0 || (left->fadeOut == 0 && right->fadeIn == 0))) return false;
        right->crossfade = ticks;
        if (ticks > 0) { left->fadeOut = 0; right->fadeIn = 0; }
        return adopt(std::move(next));
    }
    // The audio region that ends exactly where `id` starts on the same track, if any.
    const Region* crossfadePartner(std::uint32_t id) const noexcept {
        const Region* r = find(id);
        if (r == nullptr || r->isPattern()) return nullptr;
        for (const auto& o : regions) if (o.id != id && o.row == r->row && o.end() == r->start) return &o;
        return nullptr;
    }

    bool setMuted(const Ids& ids, bool muted) {
        Timeline next = *this;
        bool changed = false;
        for (auto& r : next.regions) if (contains(ids, r.id) && r.muted != muted) { r.muted = muted; changed = true; }
        return changed && adopt(std::move(next));
    }
    // Ties the listed regions (and everything already grouped with them) together.
    bool group(const Ids& ids) { return groupAs(ids, newId()); }
    // The same, under a group id the caller chose (a command carries it, so Preview and execute agree).
    bool groupAs(const Ids& ids, std::uint32_t g) {
        if (g == 0) return false;
        Timeline next = *this;
        const Ids all = next.expandGroups(ids);
        if (all.size() < 2) return false;
        for (auto& r : next.regions) if (contains(all, r.id)) r.group = g;
        return adopt(std::move(next));
    }
    bool ungroup(const Ids& ids) {
        Timeline next = *this;
        bool changed = false;
        for (const auto id : next.expandGroups(ids)) {
            auto* r = next.find(id);
            if (r != nullptr && r->group != 0) { r->group = 0; changed = true; }
        }
        return changed && adopt(std::move(next));
    }

    // ---- song length, loop and markers --------------------------------------------------
    const SongChord* findChord(std::uint32_t id) const noexcept {
        for (const auto& c : chords) if (c.id == id) return &c;
        return nullptr;
    }
    const SongChord* chordAt(std::int64_t tick) const noexcept {
        for (const auto& c : chords) if (tick >= c.start && tick < c.end) return &c;
        return nullptr; // gaps have no assumed chord, regardless of project key
    }

    // A source cursor may occur several times. Use its first audible occurrence
    // within this placement, including a wrap after a left trim.
    const SongChord* chordForPlacementCursor(std::uint32_t id, std::uint64_t clip,
                                            std::int64_t cursor, std::int64_t loop) const noexcept {
        const auto* region = find(id);
        if (!region || !region->ownsClip() || region->clip != clip || cursor < 0 || cursor >= loop)
            return nullptr;
        auto into = cursor - region->offset % loop;
        if (into < 0) into += loop;
        return into < region->length ? chordAt(region->start + into) : nullptr;
    }
    std::vector<SongChord> chordsOverlapping(std::int64_t start, std::int64_t end) const {
        std::vector<SongChord> result;
        for (const auto& chord : chords)
            if (chord.start < end && chord.end > start) result.push_back(chord);
        return result;
    }
    std::uint32_t addChord(std::int64_t start, std::int64_t end, int root, ChordType quality) {
        const auto id = newId();
        return addChordWithId(id, start, end, root, quality) ? id : 0;
    }
    // A chord or section command carries its new id, so its Preview and the live edit agree.
    bool addChordWithId(std::uint32_t id, std::int64_t start, std::int64_t end, int root, ChordType quality) {
        if (id == 0 || findChord(id) != nullptr || chords.size() >= maxChords || !validChordRoot(root) || !validChordQuality(quality) || start < 0 || start > length()
            || end < start || end > length() || end - start < ticksPerStep) return false;
        for (const auto& c : chords) if (start < c.end && end > c.start) return false;
        SongChord value{id, start, end, root, quality};
        chords.insert(std::lower_bound(chords.begin(), chords.end(), start, [](const SongChord& c, auto tick) { return c.start < tick; }), value);
        return true;
    }
    bool setChord(SongChord value) {
        if (!findChord(value.id)) return false;
        auto next = *this;
        for (auto& c : next.chords) if (c.id == value.id) c = value;
        std::sort(next.chords.begin(), next.chords.end(), [](const SongChord& a, const SongChord& b) { return a.start < b.start; });
        return next != *this && adopt(std::move(next));
    }
    bool removeChord(std::uint32_t id) { return std::erase_if(chords, [=](const SongChord& c) { return c.id == id; }) != 0; }
    const Section* findSection(std::uint32_t id) const noexcept {
        for (const auto& s : sections) if (s.id == id) return &s;
        return nullptr;
    }
    std::uint32_t addSection(std::int64_t start, std::int64_t end, std::string name, std::uint8_t colour = 0) {
        const auto id = newId();
        return addSectionWithId(id, start, end, std::move(name), colour) ? id : 0;
    }
    bool addSectionWithId(std::uint32_t id, std::int64_t start, std::int64_t end, std::string name, std::uint8_t colour = 0) {
        name = cleanName(std::move(name));
        if (id == 0 || findSection(id) != nullptr || sections.size() >= maxSections || name.empty() || start < 0 || start > length() || end > length()
            || end < start || end - start < ticksPerStep) return false;
        for (const auto& s : sections) if (start < s.end && end > s.start) return false;
        Section made{id, start, end, std::move(name), colour};
        sections.insert(std::lower_bound(sections.begin(), sections.end(), start,
            [](const Section& s, auto tick) { return s.start < tick; }), made);
        return true;
    }
    bool setSection(Section value) {
        if (!findSection(value.id)) return false;
        value.name = cleanName(std::move(value.name));
        auto next = *this;
        for (auto& s : next.sections) if (s.id == value.id) s = value;
        std::sort(next.sections.begin(), next.sections.end(), [](const Section& a, const Section& b) { return a.start < b.start; });
        return next != *this && adopt(std::move(next));
    }
    bool removeSection(std::uint32_t id) { return std::erase_if(sections, [=](const Section& s) { return s.id == id; }) != 0; }
    bool setLengthBars(int bars) {
        bars = std::clamp(bars, minLengthBars(), maxBars);
        if (bars == lengthBars) return false;
        Timeline next = *this;
        next.lengthBars = bars;
        if (next.loopEnd > next.length()) {
            next.loopEnd = next.length();
            if (next.loopEnd - next.loopStart < ticksPerStep) next.loopStart = 0;
        }
        return adopt(std::move(next));
    }
    bool setLoop(std::int64_t start, std::int64_t end) {
        if (end < start) std::swap(start, end);
        start = std::clamp<std::int64_t>(start, 0, length());
        end = std::clamp<std::int64_t>(end, 0, length());
        if (end - start < ticksPerStep || (start == loopStart && end == loopEnd)) return false;
        loopStart = start; loopEnd = end;
        return true;
    }
    bool setLoopEnabled(bool on) {
        if (loopEnabled == on) return false;
        loopEnabled = on; return true;
    }

    // Returns the new marker's id, or 0 when there is no room or the tick is off the timeline.
    std::uint32_t addMarker(std::int64_t tick, std::string name, std::uint8_t colour = 0) {
        const auto id = newId();
        return addMarkerWithId(id, tick, std::move(name), colour) ? id : 0;
    }
    // A marker command carries its marker's id, so its Preview and the live edit agree.
    // False when the id is 0 or taken, there is no room, or the tick is off the timeline.
    bool addMarkerWithId(std::uint32_t id, std::int64_t tick, std::string name, std::uint8_t colour = 0) {
        if (id == 0 || findMarker(id) != nullptr || markers.size() >= maxMarkers || tick < 0 || tick > length()) return false;
        Marker m{id, tick, cleanName(std::move(name)), colour};
        markers.insert(std::upper_bound(markers.begin(), markers.end(), tick,
            [](std::int64_t t, const Marker& other) { return t < other.tick; }), m);
        return true;
    }
    const Marker* findMarker(std::uint32_t id) const noexcept {
        const auto it = std::find_if(markers.begin(), markers.end(), [id](const Marker& m) { return m.id == id; });
        return it == markers.end() ? nullptr : &*it;
    }
    // The name a marker stores for `text`: trimmed and cut to fit, never inside a UTF-8 character.
    static std::string markerName(std::string text) { return cleanName(std::move(text)); }
    bool moveMarker(std::uint32_t id, std::int64_t tick) {
        auto it = std::find_if(markers.begin(), markers.end(), [&](const Marker& m) { return m.id == id; });
        if (it == markers.end()) return false;
        tick = std::clamp<std::int64_t>(tick, 0, length());
        if (tick == it->tick) return false;
        Marker m = *it;
        markers.erase(it);
        m.tick = tick;
        markers.insert(std::upper_bound(markers.begin(), markers.end(), tick,
            [](std::int64_t t, const Marker& other) { return t < other.tick; }), m);
        return true;
    }
    bool renameMarker(std::uint32_t id, std::string name) {
        for (auto& m : markers) if (m.id == id) {
            name = cleanName(std::move(name));
            if (name == m.name) return false;
            m.name = std::move(name); return true;
        }
        return false;
    }
    bool colourMarker(std::uint32_t id, std::uint8_t colour) {
        for (auto& m : markers) if (m.id == id && m.colour != colour) { m.colour = colour; return true; }
        return false;
    }
    bool noteMarker(std::uint32_t id, const std::string& note) {
        for (auto& m : markers) if (m.id == id && m.note != note) { m.note = note; return true; }
        return false;
    }
    bool removeMarker(std::uint32_t id) {
        const auto before = markers.size();
        std::erase_if(markers, [&](const Marker& m) { return m.id == id; });
        return markers.size() != before;
    }
    // Sets the time signature from bar `bar` on (a change there already is replaced). A change that
    // repeats the meter already in force there is refused: it would change nothing.
    bool setMeterChange(int bar, int numerator, int denominator) {
        if (bar < 0 || bar >= lengthBars || !validMeter(numerator, denominator)) return false;
        Timeline next = *this;
        auto at = std::lower_bound(next.meterChanges.begin(), next.meterChanges.end(), bar,
            [](const MeterChange& c, int b) { return c.bar < b; });
        if (at != next.meterChanges.end() && at->bar == bar) {
            if (at->numerator == numerator && at->denominator == denominator) return false;
            at->numerator = numerator; at->denominator = denominator;
        } else {
            if (meterMap().meterAtBar(bar) == Meter{numerator, denominator}) return false;
            next.meterChanges.insert(at, MeterChange{bar, numerator, denominator});
        }
        next.fitToMeter();
        return adopt(std::move(next));
    }
    bool removeMeterChange(int bar) {
        Timeline next = *this;
        const auto before = next.meterChanges.size();
        std::erase_if(next.meterChanges, [=](const MeterChange& c) { return c.bar == bar; });
        if (next.meterChanges.size() == before) return false;
        next.fitToMeter();
        return adopt(std::move(next));
    }
    bool clearMeterChanges() {
        if (meterChanges.empty()) return false;
        Timeline next = *this;
        next.meterChanges.clear();
        next.fitToMeter();
        return adopt(std::move(next));
    }
    // After the bars changed length: the song keeps every clip, marker and change inside it (adding
    // bars when its bars got shorter), and the loop stays inside the song.
    void fitToMeter() noexcept {
        lengthBars = std::max(lengthBars, minLengthBars());
        if (loopEnd > length()) {
            loopEnd = length();
            if (loopEnd - loopStart < ticksPerStep) loopStart = 0;
        }
    }
    // Adds a tempo change at `tick`, or changes the one already there.
    bool setTempoChange(std::int64_t tick, double bpm) {
        if (tick <= 0 || tick > length() || !validTempo(bpm)) return false;
        Timeline next = *this;
        auto at = std::lower_bound(next.tempoChanges.begin(), next.tempoChanges.end(), tick,
            [](const TempoChange& c, std::int64_t t) { return c.tick < t; });
        if (at != next.tempoChanges.end() && at->tick == tick) {
            if (at->bpm == bpm) return false;
            at->bpm = bpm;
        } else next.tempoChanges.insert(at, TempoChange{tick, bpm});
        return adopt(std::move(next));
    }
    // Moves the change at `from` to `to`; one already at `to` is replaced.
    bool moveTempoChange(std::int64_t from, std::int64_t to) {
        const auto found = std::find_if(tempoChanges.begin(), tempoChanges.end(), [=](const TempoChange& c) { return c.tick == from; });
        if (found == tempoChanges.end() || to <= 0 || to > length() || to == from) return false;
        const double bpm = found->bpm;
        Timeline next = *this;
        std::erase_if(next.tempoChanges, [=](const TempoChange& c) { return c.tick == from || c.tick == to; });
        next.tempoChanges.insert(std::lower_bound(next.tempoChanges.begin(), next.tempoChanges.end(), to,
            [](const TempoChange& c, std::int64_t t) { return c.tick < t; }), TempoChange{to, bpm});
        return adopt(std::move(next));
    }
    bool removeTempoChange(std::int64_t tick) {
        const auto before = tempoChanges.size();
        std::erase_if(tempoChanges, [=](const TempoChange& c) { return c.tick == tick; });
        return tempoChanges.size() != before;
    }
    bool clearTempoChanges() {
        if (tempoChanges.empty()) return false;
        tempoChanges.clear();
        return true;
    }
    const Marker* markerAfter(std::int64_t tick) const noexcept {
        for (const auto& m : markers) if (m.tick > tick) return &m;
        return nullptr;
    }
    const Marker* markerBefore(std::int64_t tick) const noexcept {
        const Marker* found = nullptr;
        for (const auto& m : markers) if (m.tick < tick) found = &m;
        return found;
    }

    // ---- track versions / playlists -------------------------------------------------------
    std::vector<const TrackVersion*> versionsOf(int row) const {
        std::vector<const TrackVersion*> list;
        for (const auto& v : versions) if (v.row == row) list.push_back(&v);
        return list;
    }
    // Inactive playlists of a row, in the same order as versionsOf (the active one is omitted).
    std::vector<const TrackVersion*> parkedPlaylistsOf(int row) const {
        std::vector<const TrackVersion*> list;
        for (const auto& v : versions) if (v.row == row && !v.active) list.push_back(&v);
        return list;
    }
    // Playlists are named by their place in the row's list, from 1.
    bool newVersion(int row) {
        const auto count = versionsOf(row).size();
        const auto added = count == 0 ? 2u : 1u;
        if (!isTrackRow(row) || frozenRow(row) || count + added > maxVersionsPerTrack) return false;
        Timeline next = *this;
        if (count == 0) next.versions.push_back({newId(), row, "Playlist 1", true});
        std::uint32_t was = 0;
        for (auto& v : next.versions) if (v.row == row && v.active) { was = v.id; v.active = false; }
        for (const auto& r : next.regions) if (!r.isPattern() && r.row == row) {
            auto kept = r; kept.id = newId(); kept.version = was;
            next.parked.push_back(kept);
        }
        int number = static_cast<int>(next.versionsOf(row).size()) + 1;
        const auto taken = [&](const std::string& name) {
            return std::any_of(next.versions.begin(), next.versions.end(), [&](const TrackVersion& v) { return v.row == row && v.name == name; });
        };
        while (taken("Playlist " + std::to_string(number))) ++number;
        next.versions.push_back({newId(), row, "Playlist " + std::to_string(number), true});
        if (next.parked.size() > maxRegions) return false;
        return adopt(std::move(next));
    }
    bool switchVersion(int row, int number) {
        const auto list = versionsOf(row);
        if (frozenRow(row) || number < 1 || number > static_cast<int>(list.size()) || list[static_cast<std::size_t>(number - 1)]->active) return false;
        const auto to = list[static_cast<std::size_t>(number - 1)]->id;
        Timeline next = *this;
        std::uint32_t from = 0;
        for (auto& v : next.versions) if (v.row == row) { if (v.active) from = v.id; v.active = v.id == to; }
        std::vector<Region> playing, waiting;
        for (const auto& r : next.regions) {
            if (r.isPattern() || r.row != row) playing.push_back(r);
            else { auto kept = r; kept.version = from; waiting.push_back(kept); }
        }
        for (const auto& r : next.parked) {
            if (r.version != to) waiting.push_back(r);
            else { auto back = r; back.version = 0; playing.push_back(back); }
        }
        if (playing.size() > maxRegions || waiting.size() > maxRegions) return false;
        next.regions = std::move(playing); next.parked = std::move(waiting);
        next.tidyGroups();
        return adopt(std::move(next));
    }
    bool renameVersion(int row, int number, const std::string& name) {
        const auto list = versionsOf(row);
        const auto cleaned = cleanName(name);
        if (number < 1 || number > static_cast<int>(list.size()) || cleaned.empty() || cleaned == list[static_cast<std::size_t>(number - 1)]->name) return false;
        const auto id = list[static_cast<std::size_t>(number - 1)]->id;
        for (auto& v : versions) if (v.id == id) v.name = cleaned;
        return true;
    }
    // Deleting the playing version plays the one before it (or after it, for the first).
    bool deleteVersion(int row, int number) {
        const auto list = versionsOf(row);
        if (frozenRow(row) || number < 1 || number > static_cast<int>(list.size())) return false;
        const auto id = list[static_cast<std::size_t>(number - 1)]->id;
        Timeline next = *this;
        if (list[static_cast<std::size_t>(number - 1)]->active && !next.switchVersion(row, number == 1 ? 2 : number - 1)) return false;
        std::erase_if(next.versions, [&](const TrackVersion& v) { return v.id == id; });
        std::erase_if(next.parked, [&](const Region& r) { return r.version == id; });
        if (const auto left = next.versionsOf(row); left.size() == 1) {
            const auto last = left.front()->id;
            std::erase_if(next.versions, [&](const TrackVersion& v) { return v.id == last; });
        }
        return adopt(std::move(next));
    }
    // PARITY-32 playlists: copy overlapping clips of an inactive playlist into the active arrangement for [from, to).
    // The inactive playlist is kept; the active arrangement is carved first. Refuses the active playlist and empty ranges.
    bool compPlaylist(int row, int number, std::int64_t from, std::int64_t to) {
        const auto list = versionsOf(row);
        if (frozenRow(row) || number < 1 || number > static_cast<int>(list.size()) || list[static_cast<std::size_t>(number - 1)]->active)
            return false;
        if (to <= from || from < 0 || to > maxLength) return false;
        const auto id = list[static_cast<std::size_t>(number - 1)]->id;
        std::vector<Region> pieces;
        for (const auto& parkedClip : parked) {
            if (parkedClip.version != id || parkedClip.row != row || parkedClip.isPattern()) continue;
            const auto overlapFrom = std::max(parkedClip.start, from), overlapTo = std::min(parkedClip.end(), to);
            if (overlapTo <= overlapFrom) continue;
            Region piece = parkedClip;
            const auto delta = overlapFrom - piece.start;
            piece.audioOffset = piece.warp.empty()
                ? std::max(0.0, piece.audioOffset + secondsBetween(static_cast<double>(piece.start), static_cast<double>(overlapFrom)))
                : std::max(0.0, warpSeconds(piece.warp, static_cast<double>(piece.offset + delta)));
            piece.offset = std::max<std::int64_t>(0, piece.offset + delta);
            piece.start = overlapFrom; piece.length = overlapTo - overlapFrom;
            piece.version = 0; piece.muted = false; piece.group = 0; piece.crossfade = 0;
            piece.id = newId();
            pieces.push_back(piece);
        }
        if (pieces.empty()) return false;
        Timeline next = *this;
        next.carve(row, from, to);
        for (auto& piece : pieces) { clampFades(piece); next.regions.push_back(piece); }
        next.ensureLength(to);
        return adopt(std::move(next));
    }

    // ---- keeping references right when the project changes shape ----------------------------
    void trackDeleted(int track) {
        std::erase_if(frozenOriginals,[=](const Region& r){return r.row==track;});
        for(auto& r:frozenOriginals) if(r.row>track)--r.row;
        std::erase_if(takes, [=](const Region& r) { return r.row == track; });
        for (auto& r : takes) if (r.row > track) --r.row;
        std::erase_if(versions, [=](const TrackVersion& v) { return v.row == track; });
        for (auto& v : versions) if (v.row > track) --v.row;
        std::erase_if(parked, [=](const Region& r) { return r.row == track; });
        for (auto& r : parked) if (r.row > track) --r.row;
        std::erase_if(automationLanes, [=](const automation::Lane& lane) { return lane.track == track; });
        for (auto& lane : automationLanes) if (lane.track > track) --lane.track;
        std::erase_if(midiFxLanes, [=](const automation::MidiFxLane& lane) { return lane.track == track; });
        for (auto& lane : midiFxLanes) if (lane.track > track) --lane.track;
        std::erase_if(regions, [&](const Region& r) { return !r.isPattern() && r.row == track; });
        for (auto& r : regions) if (!r.isPattern() && r.row > track) --r.row;
        tidyGroups();
    }
    void tracksSwapped(int a, int b) {
        for(auto& r:frozenOriginals){if(r.row==a)r.row=b;else if(r.row==b)r.row=a;}
        for (auto& r : takes) { if (r.row == a) r.row = b; else if (r.row == b) r.row = a; }
        for (auto& v : versions) { if (v.row == a) v.row = b; else if (v.row == b) v.row = a; }
        for (auto& r : parked) { if (r.row == a) r.row = b; else if (r.row == b) r.row = a; }
        for (auto& lane : automationLanes) { if (lane.track == a) lane.track = b; else if (lane.track == b) lane.track = a; }
        for (auto& lane : midiFxLanes) { if (lane.track == a) lane.track = b; else if (lane.track == b) lane.track = a; }
        for (auto& r : regions) if (!r.isPattern()) { if (r.row == a) r.row = b; else if (r.row == b) r.row = a; }
    }
    // Scene changes leave placement clips alone: their source is -1, which matches no scene.
    void sceneDeleted(int scene) {
        std::erase_if(frozenOriginals,[=](const Region& r){return r.source==scene;});
        for(auto& r:frozenOriginals)if(r.source>scene)--r.source;
        std::erase_if(takes, [=](const Region& r) { return r.source == scene; });
        for (auto& r : takes) if (r.source > scene) --r.source;
        std::erase_if(parked, [=](const Region& r) { return r.source == scene; });
        for (auto& r : parked) if (r.source > scene) --r.source;
        std::erase_if(regions, [&](const Region& r) { return !r.isPattern() && r.source == scene; });
        for (auto& r : regions) if (!r.isPattern() && r.source > scene) --r.source;
        tidyGroups();
    }
    void scenesSwapped(int a, int b) {
        for(auto& r:frozenOriginals){if(r.source==a)r.source=b;else if(r.source==b)r.source=a;}
        for (auto& r : takes) { if (r.source == a) r.source = b; else if (r.source == b) r.source = a; }
        for (auto& r : parked) { if (r.source == a) r.source = b; else if (r.source == b) r.source = a; }
        for (auto& r : regions) if (!r.isPattern()) { if (r.source == a) r.source = b; else if (r.source == b) r.source = a; }
    }
    void sceneInserted(int index) {
        for(auto& r:frozenOriginals)if(r.source>=index)++r.source;
        for (auto& r : takes) if (r.source >= index) ++r.source;
        for (auto& r : parked) if (r.source >= index) ++r.source;
        for (auto& r : regions) if (!r.isPattern() && r.source >= index) ++r.source;
    }
    void patternDeleted(int index) {
        std::erase_if(regions, [&](const Region& r) { return r.isPattern() && r.source == index; });
        for (auto& r : regions) if (r.isPattern() && r.source > index) --r.source;
        tidyGroups();
    }
    // Drops regions that point at a track, scene or pattern that does not exist.
    void prune(int tracks, int scenes, int patterns) {
        std::erase_if(takes, [=](const Region& r) { return r.row < 0 || r.row >= tracks || r.source < 0 || r.source >= scenes; });
        std::erase_if(versions, [=](const TrackVersion& v) { return v.row < 0 || v.row >= tracks; });
        std::erase_if(parked, [=](const Region& r) {
            return r.row < 0 || r.row >= tracks || (!r.ownsClip() && (r.source < 0 || r.source >= scenes));
        });
        std::erase_if(automationLanes, [=](const automation::Lane& lane) { return lane.track < 0 || lane.track >= tracks; });
        std::erase_if(midiFxLanes, [=](const automation::MidiFxLane& lane) { return lane.track < 0 || lane.track >= tracks; });
        std::erase_if(regions, [&](const Region& r) {
            if (r.isPattern()) return r.source < 0 || r.source >= patterns;
            if (r.ownsClip()) return r.row < 0 || r.row >= tracks;   // a placement clip belongs to no scene
            return r.row < 0 || r.row >= tracks || r.source < 0 || r.source >= scenes;
        });
        tidyGroups();
    }

    // A group of one is not a group.
    bool frozenRow(int row) const noexcept {
        return std::any_of(frozenOriginals.begin(), frozenOriginals.end(), [=](const Region& r) { return r.row == row; });
    }
    bool versionsValid(int tracks, int scenes, int patterns) const {
        if (parked.size() > maxRegions) return false;
        for (const auto& r : regions) if (r.version != 0) return false;
        std::vector<std::uint32_t> ids;
        for (const auto& r : regions) ids.push_back(r.id);
        for (const auto& r : parked) {
            ids.push_back(r.id);
            const auto owner = std::find_if(versions.begin(), versions.end(), [&](const TrackVersion& v) { return v.id == r.version; });
            if (owner == versions.end() || owner->active || r.isPattern() || r.row != owner->row) return false;
        }
        std::sort(ids.begin(), ids.end());
        if (std::adjacent_find(ids.begin(), ids.end()) != ids.end()) return false;
        for (std::size_t i = 0; i < versions.size(); ++i) {
            const auto& v = versions[i];
            if (v.id == 0 || v.row < 0 || v.row >= tracks || v.name.empty() || v.name.size() > maxVersionNameBytes || cleanName(v.name) != v.name) return false;
            std::size_t onRow = 0, playing = 0;
            for (const auto& other : versions) if (other.row == v.row) { ++onRow; playing += other.active ? 1u : 0u; }
            if (onRow < 2 || onRow > maxVersionsPerTrack || playing != 1) return false;
            for (std::size_t j = 0; j < i; ++j) if (versions[j].id == v.id) return false;
            if (v.active) continue;
            // A waiting version must be a lawful arrangement on its own, so switching to it cannot fail.
            Timeline alone;
            alone.lengthBars = lengthBars; alone.meterChanges = meterChanges;
            alone.loopEnd = std::min(alone.loopEnd, alone.length());
            for (const auto& r : parked) if (r.version == v.id) { alone.regions.push_back(r); alone.regions.back().version = 0; }
            if (!alone.valid(tracks, scenes, patterns)) return false;
        }
        return true;
    }
    void tidyGroups() {
        for (auto& r : regions) {
            if (r.group == 0) continue;
            int members = 0;
            for (const auto& o : regions) members += o.group == r.group ? 1 : 0;
            if (members < 2) r.group = 0;
        }
    }

private:
    static void clampFades(Region& r) noexcept {
        r.fadeIn = std::clamp<std::int64_t>(r.fadeIn, 0, r.length);
        r.fadeOut = std::clamp<std::int64_t>(r.fadeOut, 0, r.length);
        r.crossfade = std::clamp<std::int64_t>(r.crossfade, 0, r.length);
    }
    template <typename Edit>
    bool editAudio(const Ids& ids, Edit&& edit) {
        Timeline next = *this; bool changed = false;
        for (auto& r : next.regions) if (!r.isPattern() && contains(ids, r.id)) changed = edit(r) || changed;
        return changed && adopt(std::move(next));
    }
    static std::string cleanName(std::string text) {
        const auto first = text.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return {};
        text = text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
        if (text.size() > static_cast<std::size_t>(maxMarkerNameBytes)) {
            std::size_t cut = static_cast<std::size_t>(maxMarkerNameBytes);
            while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;   // never split a UTF-8 character
            text.resize(cut);
        }
        return text;
    }
    bool ensureLength(std::int64_t endTick) noexcept {
        if (endTick > maxLength) return false;
        const auto bars = meterMap().barsCovering(endTick);
        if (bars > maxBars) return false;
        lengthBars = std::max(lengthBars, static_cast<int>(bars));
        return true;
    }
    // Takes the left `delta` ticks off a region (a negative delta gives them back).
    void trimLeftBy(Region& r, std::int64_t delta) const noexcept {
        r.audioOffset = std::max(0.0, r.audioOffset + secondsBetween(static_cast<double>(r.start), static_cast<double>(r.start + delta)));
        r.start += delta; r.length -= delta; r.offset = std::max<std::int64_t>(0, r.offset + delta);
        if (!r.warp.empty()) r.audioOffset = std::max(0.0, warpSeconds(r.warp, static_cast<double>(r.offset)));
    }
    // Clears [from, to) on a row: regions inside it go, regions that overhang are
    // trimmed, and a region that spans it is cut in two around it.
    void carve(int row, std::int64_t from, std::int64_t to) {
        std::vector<Region> halves;
        for (std::size_t i = 0; i < regions.size();) {
            Region& r = regions[i];
            if (r.row != row || r.end() <= from || r.start >= to) { ++i; continue; }
            if (r.start >= from && r.end() <= to) { regions.erase(regions.begin() + static_cast<std::ptrdiff_t>(i)); continue; }
            if (r.start < from && r.end() > to) {
                Region right = r;
                right.id = newId();
                trimLeftBy(right, to - r.start);
                r.length = from - r.start;
                halves.push_back(right);
            } else if (r.start < from) {
                r.length = from - r.start;
            } else {
                trimLeftBy(r, to - r.start);
            }
            ++i;
        }
        for (const auto& h : halves) regions.push_back(h);
    }
    // Commits `next` if it is a valid timeline.
    bool adopt(Timeline&& next) {
        next.tidyGroups();
        if (!next.valid()) return false;
        *this = std::move(next);
        return true;
    }
};

} // namespace alien::timeline

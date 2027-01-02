#pragma once
#include "PianoRollSequence.h"
#include "SessionCapacity.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace alien {

// Recording options saved with the project (optional "recording" object in the
// project file, so older projects open with these defaults).
struct RecordSettings {
    static constexpr int maxCountInBars = 2, maxLatencyOffsetMs = 100;
    bool metronome{false};         // click while playing; the count-in always clicks
    float metronomeVolume{0.5f};   // 0..1
    int countInBars{1};            // 0 = no count-in
    int latencyOffsetMs{0};        // extra shift on top of the device latency; positive = notes land earlier
    bool replace{false};           // false = overdub (layer onto existing notes), true = replace them
    // Song-view audio takes. A take moves earlier by the device's input and output latency
    // plus this offset (positive = earlier). With punch on, only the loop range is recorded.
    int audioLatencyOffsetMs{0};
    bool punch{false};

    bool valid() const noexcept {
        return std::isfinite(metronomeVolume) && metronomeVolume >= 0.0f && metronomeVolume <= 1.0f
            && countInBars >= 0 && countInBars <= maxCountInBars
            && latencyOffsetMs >= -maxLatencyOffsetMs && latencyOffsetMs <= maxLatencyOffsetMs
            && audioLatencyOffsetMs >= -maxLatencyOffsetMs && audioLatencyOffsetMs <= maxLatencyOffsetMs;
    }
    bool operator==(const RecordSettings&) const = default;
};

// The record-options menu offers a short list of choices instead of free-form
// numbers. Kept here, free of any UI code, so the mapping can be tested.
namespace recordmenu {
inline constexpr std::array<float, 3> volumeLevels{0.25f, 0.5f, 0.8f};
inline constexpr std::array<const char*, 3> volumeNames{"Low", "Medium", "High"};
inline constexpr std::array<int, 9> latencyChoices{-50, -25, -10, 0, 10, 25, 50, 75, 100};
inline constexpr int nudgeMs = 5;
// Menu item ids.
inline constexpr int countInBase = 100, volumeBase = 200, overdubId = 300, replaceId = 301, latencyBase = 400,
                     nudgeEarlierId = 500, nudgeLaterId = 501, audioLatencyBase = 600, audioNudgeEarlierId = 700,
                     audioNudgeLaterId = 701, punchId = 800;

inline int closestVolumeIndex(float volume) noexcept {
    int best = 0;
    for (int i = 1; i < static_cast<int>(volumeLevels.size()); ++i)
        if (std::fabs(volumeLevels[static_cast<std::size_t>(i)] - volume) < std::fabs(volumeLevels[static_cast<std::size_t>(best)] - volume))
            best = i;
    return best;
}

// The settings after the user picks `id`; unknown ids change nothing.
inline RecordSettings apply(RecordSettings settings, int id) noexcept {
    if (id >= countInBase && id <= countInBase + RecordSettings::maxCountInBars) settings.countInBars = id - countInBase;
    else if (id >= volumeBase && id < volumeBase + static_cast<int>(volumeLevels.size()))
        settings.metronomeVolume = volumeLevels[static_cast<std::size_t>(id - volumeBase)];
    else if (id == overdubId) settings.replace = false;
    else if (id == replaceId) settings.replace = true;
    else if (id >= latencyBase && id < latencyBase + static_cast<int>(latencyChoices.size()))
        settings.latencyOffsetMs = latencyChoices[static_cast<std::size_t>(id - latencyBase)];
    else if (id == nudgeEarlierId)
        settings.latencyOffsetMs = std::min(settings.latencyOffsetMs + nudgeMs, RecordSettings::maxLatencyOffsetMs);
    else if (id == nudgeLaterId)
        settings.latencyOffsetMs = std::max(settings.latencyOffsetMs - nudgeMs, -RecordSettings::maxLatencyOffsetMs);
    else if (id >= audioLatencyBase && id < audioLatencyBase + static_cast<int>(latencyChoices.size()))
        settings.audioLatencyOffsetMs = latencyChoices[static_cast<std::size_t>(id - audioLatencyBase)];
    else if (id == audioNudgeEarlierId)
        settings.audioLatencyOffsetMs = std::min(settings.audioLatencyOffsetMs + nudgeMs, RecordSettings::maxLatencyOffsetMs);
    else if (id == audioNudgeLaterId)
        settings.audioLatencyOffsetMs = std::max(settings.audioLatencyOffsetMs - nudgeMs, -RecordSettings::maxLatencyOffsetMs);
    else if (id == punchId) settings.punch = !settings.punch;
    return settings;
}
} // namespace recordmenu

// One captured note-on/off, positioned inside the loop of the track being
// recorded. `cycle` counts loop passes since the clip started (it can be -1
// after latency compensation moves a note before the first downbeat).
// MIDI-08 part 2: `expression` is a snapshot of one MIDI channel's MPE bend, pressure and slide (sent at most once a
// block per channel, while live MPE is on); notes keep the snapshots of their channel while they are held.
// `controller` (a Song take only) is a controller move: `pitch` is its number as in a clip's lanes (CC 0..127, 128
// pitch bend, 129 channel pressure) and `bendCents` its value.
enum class RecordEventKind : std::uint8_t { noteOn, noteOff, end, refused, expression, controller };
struct RecordEvent {
    RecordEventKind kind{RecordEventKind::end};
    std::uint8_t pitch{};
    float velocity{};
    std::int32_t cycle{};
    std::int32_t tick{}; // 0 .. loopTicks-1 (960 ticks per beat)
    std::uint32_t take{}; // which take asked for this event, so a late event of an old take is ignored
    std::uint8_t channel{};        // MIDI channel 1..16 the note or expression came on; 0 = the computer keyboard
    std::int16_t bendCents{};      // expression only: -4800..4800
    std::uint8_t pressure{}, slide{64};
    std::int16_t track{-1};     // a Song MIDI take: the track the note was recorded on
};

// Single audio-thread producer, single GUI consumer. Never blocks or allocates
// after construction. A full ring drops the event and counts it, so the take
// can tell the user instead of silently losing notes.
class RecordEventRing {
public:
    static constexpr std::size_t capacity = 8192;
    RecordEventRing() : events(std::make_unique<RecordEvent[]>(capacity)) {}
    bool push(const RecordEvent& event) noexcept {
        const auto w = write.load(std::memory_order_relaxed);
        const auto next = (w + 1) % capacity;
        if (next == read.load(std::memory_order_acquire)) { dropped.fetch_add(1, std::memory_order_relaxed); return false; }
        events[w] = event;
        write.store(next, std::memory_order_release);
        return true;
    }
    bool pop(RecordEvent& event) noexcept {
        const auto r = read.load(std::memory_order_relaxed);
        if (r == write.load(std::memory_order_acquire)) return false;
        event = events[r];
        read.store((r + 1) % capacity, std::memory_order_release);
        return true;
    }
    std::uint64_t droppedCount() const noexcept { return dropped.load(std::memory_order_relaxed); }
private:
    std::unique_ptr<RecordEvent[]> events;
    std::atomic<std::size_t> read{0}, write{0};
    std::atomic<std::uint64_t> dropped{0};
    static_assert(std::atomic<std::size_t>::is_always_lock_free);
};

// Controls shared between the GUI and the audio thread. The audio thread owns
// `phase`; the GUI writes everything else.
struct RecordControls {
    enum Phase { idle = 0, countIn = 1, recording = 2 };
    std::atomic<bool> metronome{false};
    std::atomic<float> metronomeVolume{0.5f};
    std::atomic<int> countInBars{1};
    std::atomic<int> latencyOffsetMs{0};
    std::atomic<int> targetTrack{-1}, targetScene{-1};
    std::atomic<bool> startRequested{false}, stopRequested{false};
    std::atomic<int> phase{idle};
    std::atomic<std::uint32_t> take{0}; // set by the GUI before it asks to start
    // Set by the GUI before it asks to start: the take records audio from the armed tracks in
    // the Song view (see SongTakeCapture) instead of MIDI into a Session clip.
    std::atomic<bool> audioTake{false};
    // REQ-01: a MIDI take on the Song timeline into `targetTrack` (targetScene is 0 and unused).
    std::atomic<bool> songMidi{false};
    // With songMidi: every track that records notes. `targetTrack` is the one of them that the computer keyboard
    // records and plays on. Set by the GUI before it asks to start, cleared by the engine when the take ends.
    std::array<std::atomic<bool>, static_cast<std::size_t>(maxSessionTracks)> songMidiTracks{};
    // Loop recording (T2-05): set by the GUI before it asks to start. With `passes` above 0 a Session MIDI take ends by
    // itself after that many passes of the clip's loop, counted from the first pass that starts at the loop's start
    // (`firstCycle`, set by the engine; -1 until then); notes after them are not kept.
    std::atomic<int> passes{0};
    std::atomic<int> firstCycle{-1};
    // A Song take of notes alone ends by itself at this tick (punch), as an audio take does; -1: it does not.
    std::atomic<std::int64_t> notePunchOut{-1};
    RecordEventRing events;
    static_assert(std::atomic<float>::is_always_lock_free && std::atomic<int>::is_always_lock_free
                  && std::atomic<std::uint32_t>::is_always_lock_free);

    void apply(const RecordSettings& s) noexcept {
        metronome.store(s.metronome);
        metronomeVolume.store(s.metronomeVolume);
        countInBars.store(s.countInBars);
        latencyOffsetMs.store(s.latencyOffsetMs);
    }
    bool active() const noexcept { return phase.load(std::memory_order_relaxed) != idle; }
};

// Ticks the clock advances per audio sample (960 ticks per beat).
inline double ticksPerSample(double bpm, double sampleRate) noexcept {
    return sampleRate > 0.0 ? 16.0 * bpm / sampleRate : 0.0;
}

struct RecordPosition { std::int32_t cycle{}, tick{}; };

// Positions a played note inside the loop and moves it earlier by shiftTicks to
// make up for the delay between pressing a key and the playhead the engine
// reports. A shift can carry a note back across the loop start.
inline RecordPosition recordPosition(std::int64_t cycle, double positionTicks, std::int64_t shiftTicks,
                                     int loopTicks) noexcept {
    if (loopTicks < 1) return {};
    const std::int64_t total = cycle * loopTicks + std::llround(std::isfinite(positionTicks) ? positionTicks : 0.0) - shiftTicks;
    std::int64_t pass = total / loopTicks;
    std::int64_t tick = total - pass * loopTicks;
    if (tick < 0) { tick += loopTicks; --pass; }
    return {static_cast<std::int32_t>(pass), static_cast<std::int32_t>(tick)};
}

// GUI-side: turns the stream of note-on/off events into notes. Notes still held
// when recording ends are closed at the end position; a note that runs past the
// end of the loop is cut there; pressing a key that is already down restarts it.
class RecordingAssembler {
public:
    struct Note { int pitch{}; int startTick{}; int lengthTicks{}; float velocity{}; NoteExpression expression{}; };
    static constexpr int minimumLengthTicks = 24; // about a tenth of a sixteenth note

    RecordingAssembler() { reset(PianoRollPattern::defaultLoopSteps); }
    explicit RecordingAssembler(int loopSteps) { reset(loopSteps); }

    void reset(int loopSteps) {
        loopTicks = std::clamp(loopSteps, 1, PianoRollPattern::maxLoopSteps) * PianoRollPattern::ticksPerStep;
        recorded.clear();
        open = {};
        for (auto& c : channels) c = {};
        overflow = finished = false;
    }

    void consume(const RecordEvent& event) {
        const auto absolute = static_cast<std::int64_t>(event.cycle) * loopTicks + event.tick;
        switch (event.kind) {
        case RecordEventKind::noteOn: {
            if (event.pitch > 127) return;
            close(event.pitch, absolute);
            auto& held = open[event.pitch];
            held.down = true; held.start = absolute; held.velocity = event.velocity;
            held.channel = event.channel <= 16 ? event.channel : 0;
            held.shape.clear();
            if (const auto& c = channels[held.channel]; held.channel > 0 && c.seen)
                held.shape.push_back({absolute, c.bendCents, c.pressure, c.slide});
            break;
        }
        case RecordEventKind::expression: {
            if (event.channel < 1 || event.channel > 16) return;
            auto& c = channels[event.channel];
            c.seen = true; c.bendCents = event.bendCents; c.pressure = event.pressure; c.slide = event.slide;
            for (auto& held : open)
                if (held.down && held.channel == event.channel && held.shape.size() < maxShapeSamples)
                    held.shape.push_back({absolute, c.bendCents, c.pressure, c.slide});
            break;
        }
        case RecordEventKind::noteOff:
            if (event.pitch <= 127) close(event.pitch, absolute);
            break;
        case RecordEventKind::end:
            for (int pitch = 0; pitch < 128; ++pitch) close(pitch, absolute);
            finished = true;
            break;
        case RecordEventKind::refused: // the take never started; nothing to assemble
            finished = true;
            break;
        case RecordEventKind::controller: // Song takes only (SongMidiAssembler)
            break;
        }
    }

    const std::vector<Note>& notes() const noexcept { return recorded; }
    bool noteLimitReached() const noexcept { return overflow; }
    bool isFinished() const noexcept { return finished; }
    int loopLengthTicks() const noexcept { return loopTicks; }

    // base + recorded notes (or only the recorded notes when replacing). Notes
    // that no longer fit are dropped and `truncated` says so.
    PianoRollPattern mergeInto(const PianoRollPattern& base, bool replace, bool& truncated) const {
        truncated = overflow;
        PianoRollPattern result = base;
        if (replace) result.clear();
        const int limit = result.loopSteps * PianoRollPattern::ticksPerStep;
        for (const auto& note : recorded) {
            if (note.startTick >= limit) continue;
            const int length = std::min(note.lengthTicks, limit - note.startTick);
            const auto id = result.add(note.pitch, PianoRollPattern::fromTicks(note.startTick), PianoRollPattern::fromTicks(length),
                                       note.velocity);
            if (id == 0) {
                truncated = true;
                break;
            }
            if (note.expression.present) result.setExpression(id, note.expression);   // MIDI-08 part 2
        }
        return result;
    }

    // MIDI-08 part 2: retain the legacy evenly spaced values and a bounded timestamped curve from the held note's
    // channel snapshots. Sampling is bounded so expression snapshots stay fixed-size for allocation-free playback.
    struct ShapeSample { std::int64_t tick{}; std::int16_t bendCents{}; std::uint8_t pressure{}, slide{64}; };
    static NoteExpression shapeOf(const std::vector<ShapeSample>& shape, std::int64_t start, std::int64_t length) {
        NoteExpression e;
        if (shape.empty()) return e;
        e.present = true;
        std::size_t at = 0;
        for (int k = 0; k < NoteExpression::points; ++k) {
            const auto when = start + (length - 1) * k / (NoteExpression::points - 1);
            while (at + 1 < shape.size() && shape[at + 1].tick <= when) ++at;
            const auto& s = shape[at];
            const auto i = static_cast<std::size_t>(k);
            e.bendCents[i] = static_cast<std::int16_t>(std::clamp<int>(s.bendCents, -NoteExpression::maxBendCents, NoteExpression::maxBendCents));
            e.pressure[i] = std::min<std::uint8_t>(s.pressure, 127);
            e.slide[i] = std::min<std::uint8_t>(s.slide, 127);
        }
        const auto retained = std::min(shape.size(), NoteExpression::maxCurvePoints);
        for (std::size_t k = 0; k < retained; ++k) {
            const auto source = retained == 1 ? 0 : k * (shape.size() - 1) / (retained - 1);
            const auto& s = shape[source];
            const auto relative = std::clamp<std::int64_t>(s.tick - start, 0, std::max<std::int64_t>(1, length - 1));
            const auto position = static_cast<std::uint16_t>(std::llround(65535.0 * relative / std::max<std::int64_t>(1, length - 1)));
            auto& p = e.curve[e.curveCount];
            p.position = position;
            p.bendCents = static_cast<std::int16_t>(std::clamp<int>(s.bendCents, -NoteExpression::maxBendCents, NoteExpression::maxBendCents));
            p.pressure = std::min<std::uint8_t>(s.pressure, 127);
            p.slide = std::min<std::uint8_t>(s.slide, 127);
            if (e.curveCount == 0 || p.position > e.curve[e.curveCount - 1].position) ++e.curveCount;
            else e.curve[e.curveCount - 1] = p; // collapse updates that share one tick/fraction
        }
        if (e.curveCount < 2) e.curveCount = 0;
        return e;
    }
private:
    static constexpr std::size_t maxShapeSamples = 4096;   // about 20 s of once-a-block snapshots for one note
    struct Open { bool down{}; std::int64_t start{}; float velocity{}; std::uint8_t channel{}; std::vector<ShapeSample> shape; };
    struct ChannelExpression { bool seen{}; std::int16_t bendCents{}; std::uint8_t pressure{}, slide{64}; };
    void close(int pitch, std::int64_t absoluteEnd) {
        auto& held = open[static_cast<std::size_t>(pitch)];
        if (!held.down) return;
        held.down = false;
        if (recorded.size() >= PianoRollPattern::maxNotes) { overflow = true; return; }
        std::int64_t startTick = held.start % loopTicks;
        if (startTick < 0) startTick += loopTicks;
        const std::int64_t played = std::max<std::int64_t>(absoluteEnd - held.start, minimumLengthTicks);
        const auto length = std::clamp<std::int64_t>(played, 1, loopTicks - startTick);
        recorded.push_back({pitch, static_cast<int>(startTick), static_cast<int>(length),
                            std::clamp(held.velocity, 1.0f / 127.0f, 1.0f), shapeOf(held.shape, held.start, length)});
        held.shape.clear();
    }

    int loopTicks{PianoRollPattern::defaultLoopSteps * PianoRollPattern::ticksPerStep};
    std::vector<Note> recorded;
    std::array<Open, 128> open{};
    std::array<ChannelExpression, 17> channels{};
    bool overflow{}, finished{};
};

// A short decaying sine "tick": higher and louder on the first beat of a bar.
// Audio-thread safe: no allocation, one sine per sample while a click rings.
class MetronomeClick {
public:
    static constexpr double accentHz = 1568.0, beatHz = 1046.5, lengthSeconds = 0.04;
    void prepare(double rate) noexcept {
        sampleRate = std::isfinite(rate) && rate > 0 ? rate : 44100.0;
        total = std::max(1, static_cast<int>(sampleRate * lengthSeconds));
        decay = static_cast<float>(std::pow(0.001, 1.0 / total));
        stop();
    }
    void trigger(bool accent, float volume) noexcept {
        amplitude = 0.6f * std::clamp(std::isfinite(volume) ? volume : 0.0f, 0.0f, 1.0f) * (accent ? 1.0f : 0.75f);
        step = static_cast<float>(2.0 * 3.14159265358979323846 * (accent ? accentHz : beatHz) / sampleRate);
        phase = 0.0f; envelope = 1.0f; remaining = total;
    }
    void stop() noexcept { remaining = 0; }
    bool ringing() const noexcept { return remaining > 0; }
    float next() noexcept {
        if (remaining <= 0) return 0.0f;
        const float out = amplitude * envelope * std::sin(phase);
        phase += step;
        if (phase > 6.2831853f) phase -= 6.2831853f;
        envelope *= decay;
        --remaining;
        return out;
    }
private:
    double sampleRate{44100.0};
    int total{1764}, remaining{};
    float decay{0.996f}, amplitude{}, step{}, phase{}, envelope{};
};

} // namespace alien

#pragma once
// Channel Rack data model: a bank of step patterns shared by a set of sample
// and synth channels, in the style of a compact channel rack. No JUCE and no audio
// code, so every rule here is unit-testable in milliseconds.
//
// Threading: Project is a message-thread value type. Pattern contents are
// immutable once shared (copy-on-write), so copying a whole Project, which
// the undo history does after every edit, costs a few kilobytes. Snapshot is
// what the audio thread reads; it is built on the message thread and never
// changes afterwards.
#include "PianoRollSequence.h"
#include "RetiringMailbox.h"
#include "SessionCapacity.h"
#include "SoundSettings.h"
#include "UserSynthPatchControls.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace alien::rack {

inline constexpr int maxChannels = 64;
inline constexpr int maxPatterns = 64;
inline constexpr int maxSteps = 128;
inline constexpr int defaultVelocity = 100;
inline constexpr int stepPitchBaseNote = 60; // zero semitone offset, shared by editing and playback
// Per-step timing: gate is the percent of a step (or of one ratchet hit's share of it) a hit sounds for
// before it is released, 100 meaning the whole sample; nudge delays the step's hits by a percent of a
// step (FL's "shift"); ratchet plays the step 1-4 times, evenly spaced inside it.
inline constexpr int fullGate = 100, maxNudge = 100, maxRatchet = 4;
inline constexpr int masterOutput = -1;     // Channel::output: straight to the master bus
inline constexpr int maxOutputTrack = alien::maxSessionTracks - 1;   // Channel::output: a Session track index
inline constexpr int maxChokeGroup = 8;
inline constexpr int maxNameBytes = 48;
inline constexpr int maxSampleBytes = 1024;
// The width of the Channel Rack's name column, in pixels (a view setting saved with the project).
inline constexpr int defaultNameColumn = 118, minNameColumn = 64, maxNameColumn = 320;
inline constexpr float defaultChannelVolume = 0.8f; // unity gain; the fader goes up to 1.0 (+1.9 dB)

inline bool validLength(int length) noexcept { return length == 16 || length == 32 || length == 64 || length == 128; }

// PROD-04 row rates: how fast a step row moves against the pattern's steps. Index 0 is the pattern's own rate; a
// row at 2x plays two of its steps in each pattern step, one at 1/2x one step every two. `rowRateUp` row steps are
// played every `rowRateDown` pattern steps.
inline constexpr int rowRateCount = 5;
inline constexpr std::array<int, rowRateCount> rowRateUp{1, 1, 2, 1, 4};
inline constexpr std::array<int, rowRateCount> rowRateDown{1, 2, 1, 4, 1};
inline constexpr std::array<const char*, rowRateCount> rowRateNames{"1x", "1/2x", "2x", "1/4x", "4x"};

// PROD-04 trigger conditions: whether a step plays on this pass of its pattern, counted from 0 where the pattern
// (or its Song region's content) starts. 0 plays on every pass; "A:B" on the A-th of every B passes; "1st" only on
// the first pass and "not 1st" on every other. Conditions are certain (they never draw from the chance generator)
// and combine with a step's chance.
inline constexpr int conditionCount = 12;
inline constexpr std::array<const char*, conditionCount> conditionNames{
    "every pass", "1:2", "2:2", "1:3", "2:3", "3:3", "1:4", "2:4", "3:4", "4:4", "1st", "not 1st"};
inline constexpr bool conditionMet(int condition, std::int64_t pass) noexcept {
    if (pass < 0) pass = 0;
    if (condition == 10) return pass == 0;
    if (condition == 11) return pass != 0;
    if (condition <= 0 || condition >= conditionCount) return true;
    const int every = condition <= 2 ? 2 : condition <= 5 ? 3 : 4;            // 1-2 of 2, 3-5 of 3, 6-9 of 4
    const int which = condition - (every == 2 ? 0 : every == 3 ? 2 : 5);     // 1-based
    return pass % every == which - 1;
}

// One cell of the grid. A step that is off keeps its values, so turning it back
// on restores what you had drawn in the graph editor.
struct Step {
    bool on{false};
    std::uint8_t velocity{defaultVelocity};  // 1..127
    std::int8_t pan{0};                      // -63..63 (hard left .. hard right)
    std::int8_t pitch{0};                    // -24..24 semitones
    std::uint8_t probability{100};           // 0..100 percent chance that the step plays
    std::uint8_t gate{fullGate};             // 1..100 (see fullGate)
    std::uint8_t nudge{0};                   // 0..maxNudge percent of a step later
    std::uint8_t ratchet{1};                 // 1..maxRatchet hits
    std::uint8_t condition{0};               // PROD-04: an index into conditionNames, 0 plays on every pass
    bool operator==(const Step&) const = default;
    bool valid() const noexcept {
        return velocity >= 1 && velocity <= 127 && pan >= -63 && pan <= 63
            && pitch >= -24 && pitch <= 24 && probability <= 100
            && gate >= 1 && gate <= fullGate && nudge <= maxNudge && ratchet >= 1 && ratchet <= maxRatchet && condition < conditionCount;
    }
};

// The properties the graph editor can draw, in the order of its tabs.
enum class StepField { velocity, pan, pitch, probability, gate, nudge, ratchet, condition };
inline constexpr int stepFieldCount = 8;
inline int fieldMinimum(StepField f) noexcept {
    switch (f) { case StepField::velocity: return 1; case StepField::pan: return -63;
                 case StepField::pitch: return -24; case StepField::probability: return 0;
                 case StepField::gate: return 1; case StepField::nudge: return 0; case StepField::ratchet: return 1;
                 case StepField::condition: return 0; }
    return 0;
}
inline int fieldMaximum(StepField f) noexcept {
    switch (f) { case StepField::velocity: return 127; case StepField::pan: return 63;
                 case StepField::pitch: return 24; case StepField::probability: return 100;
                 case StepField::gate: return fullGate; case StepField::nudge: return maxNudge; case StepField::ratchet: return maxRatchet;
                 case StepField::condition: return conditionCount - 1; }
    return 0;
}
inline int fieldDefault(StepField f) noexcept {
    switch (f) { case StepField::velocity: return defaultVelocity; case StepField::pan: return 0;
                 case StepField::pitch: return 0; case StepField::probability: return 100;
                 case StepField::gate: return fullGate; case StepField::nudge: return 0; case StepField::ratchet: return 1;
                 case StepField::condition: return 0; }
    return 0;
}
inline int getField(const Step& s, StepField f) noexcept {
    switch (f) { case StepField::velocity: return s.velocity; case StepField::pan: return s.pan;
                 case StepField::pitch: return s.pitch; case StepField::probability: return s.probability;
                 case StepField::gate: return s.gate; case StepField::nudge: return s.nudge; case StepField::ratchet: return s.ratchet;
                 case StepField::condition: return s.condition; }
    return 0;
}
inline void setField(Step& s, StepField f, int value) noexcept {
    value = std::clamp(value, fieldMinimum(f), fieldMaximum(f));
    switch (f) {
    case StepField::velocity: s.velocity = static_cast<std::uint8_t>(value); break;
    case StepField::pan: s.pan = static_cast<std::int8_t>(value); break;
    case StepField::pitch: s.pitch = static_cast<std::int8_t>(value); break;
    case StepField::probability: s.probability = static_cast<std::uint8_t>(value); break;
    case StepField::gate: s.gate = static_cast<std::uint8_t>(value); break;
    case StepField::nudge: s.nudge = static_cast<std::uint8_t>(value); break;
    case StepField::ratchet: s.ratchet = static_cast<std::uint8_t>(value); break;
    case StepField::condition: s.condition = static_cast<std::uint8_t>(value); break;
    }
}

// Message-thread identity for cancellation of queued notes after edits. Never
// generated by the audio callback, never persisted, and unaffected by allocator reuse.
inline std::uint64_t nextNoteRevision() noexcept {
    static std::atomic<std::uint64_t> revision{0};
    return revision.fetch_add(1, std::memory_order_relaxed) + 1;
}

// All channels' steps for one pattern. Steps past `length` are kept (switching
// 64 -> 16 -> 64 loses nothing) but are not played. About 64 KiB, so patterns are
// only ever made with make_shared (see Project::edit), never on a stack.
struct Pattern {
    std::array<std::array<Step, maxSteps>, maxChannels> steps{};
    // Null means drum steps. A non-null immutable sequence is authoritative for
    // this row; the old steps remain dormant until the row is explicitly cleared.
    std::array<std::shared_ptr<const PianoRollPattern>, maxChannels> notes{};
    std::array<std::uint64_t, maxChannels> noteRevisions{};
    // PROD-04: a step row's own loop length, 0 for the whole pattern. A shorter row repeats inside the pattern
    // (12 steps against 16 drift apart each bar) and starts again with it, so every row lines up at the pattern's
    // start. Steps past a row's length are kept, not played. Piano-roll rows always follow the pattern length.
    std::array<std::uint8_t, maxChannels> rowLengths{};
    // PROD-04: a step row's rate, an index into rowRateUp/rowRateDown (0 the pattern's rate). Like the row length,
    // it restarts with the pattern: a 1/2x row of 16 steps in a 16-step pattern plays its first 8.
    std::array<std::uint8_t, maxChannels> rowRates{};
    int length{16};
    int rowRate(int channel) const noexcept {
        if (channel < 0 || channel >= maxChannels) return 0;
        const int r = rowRates[static_cast<std::size_t>(channel)];
        return r < rowRateCount ? r : 0;
    }
    int rowLength(int channel) const noexcept {
        if (channel < 0 || channel >= maxChannels) return length;
        const int own = rowLengths[static_cast<std::size_t>(channel)];
        return own > 0 && own < length ? own : length;
    }
    static bool sameNotes(const PianoRollPattern& a, const PianoRollPattern& b) noexcept {
        if (a.notes.size() != b.notes.size() || a.loopSteps != b.loopSteps || a.notes.size() > PianoRollPattern::maxNotes) return false;
        for (std::size_t i = 0; i < a.notes.size(); ++i) {
            const auto& x = a.notes[i]; const auto& y = b.notes[i];
            if (x.id != y.id || x.pitch != y.pitch || x.startStep != y.startStep
                || x.lengthSteps != y.lengthSteps || x.velocity != y.velocity || x.probability != y.probability || x.performance != y.performance) return false;
        }
        return true;
    }
    bool operator==(const Pattern& other) const {
        if (length != other.length || steps != other.steps || rowLengths != other.rowLengths || rowRates != other.rowRates) return false;
        for (std::size_t c = 0; c < notes.size(); ++c)
            if (notes[c] != other.notes[c] && (!notes[c] || !other.notes[c] || !sameNotes(*notes[c], *other.notes[c]))) return false;
        return true;
    }
    bool valid() const noexcept {
        if (!validLength(length)) return false;
        for (const auto own : rowLengths) if (own > maxSteps) return false;
        for (const auto rate : rowRates) if (rate >= rowRateCount) return false;
        for (const auto& sequence : notes)
            if (sequence && (sequence->loopSteps != length || !sequence->valid())) return false;
        for (const auto& row : steps) for (const auto& s : row) if (!s.valid()) return false;
        return true;
    }
    bool empty() const noexcept {
        for (std::size_t c = 0; c < steps.size(); ++c) {
            if (notes[c]) { if (notes[c]->notes.size() != 0) return false; }
            else for (const auto& s : steps[c]) if (s.on) return false;
        }
        return true;
    }
};

// Granular playback of a sample channel (T2-01, format 42): while a note is held, short overlapping grains are read
// from around `position` in the sample (0 its start, 1 its end), each `grainMs` long with a smooth window, `density`
// grains a second, each starting up to `spray` of the sample away from the position at random. A grain plays at the
// note's pitch. Off, the channel plays its sample (or slice, or zone) once, as before.
struct Granular {
    static constexpr float minGrainMs = 10.0f, maxGrainMs = 500.0f, minDensity = 1.0f, maxDensity = 100.0f;
    bool on{false};
    float position{0.0f}, grainMs{80.0f}, density{20.0f}, spray{0.1f};
    bool operator==(const Granular&) const = default;
    bool isDefault() const noexcept { return *this == Granular{}; }
    bool valid() const noexcept {
        return std::isfinite(position) && position >= 0.0f && position <= 1.0f && std::isfinite(grainMs) && grainMs >= minGrainMs
            && grainMs <= maxGrainMs && std::isfinite(density) && density >= minDensity && density <= maxDensity
            && std::isfinite(spray) && spray >= 0.0f && spray <= 1.0f;
    }
};

// Drum and string settings of a channel (SoundSettings.h).
using Drum = alien::DrumSettings;
using Strings = alien::StringSettings;

// Resynthesis of a sample channel (T2-01, format 46): the sample's pitch around `position` (0 its start, 1 its end) and
// the amplitude of each of its first 32 harmonics, measured once (Resynthesis.h) and saved, so the channel plays that
// sound as a sum of sine waves at any note for as long as the note is held. `fundamental` is 0 until it is measured.
// It plays from the channel's base note on every key, key zones aside. Off, the channel plays its sample.
// The measurement is held once, immutable, and shared by every copy of the channel (projects, Undo states and
// engine snapshots are copied often, and 64 channels of 32 partials inline would make each copy 8 KB larger); it is
// compared by content. The audio thread only reads it.
struct Resynthesis {
    static constexpr int maxPartials = 32;
    static constexpr float minFundamental = 20.0f, maxFundamental = 5000.0f;
    struct Measurement {
        float position{0.0f}, fundamental{0.0f};
        std::array<float, maxPartials> partials{};
        bool operator==(const Measurement&) const = default;
    };
    bool on{false};
    std::shared_ptr<const Measurement> measurement;   // null until measured (or when all zero)

    // A resynthesis with this measurement; an all-zero one is held as none, so it equals the default.
    static Resynthesis of(bool on, const Measurement& m) {
        Resynthesis r; r.on = on;
        if (!(m == Measurement{})) r.measurement = std::make_shared<const Measurement>(m);
        return r;
    }
    float position() const noexcept { return measurement ? measurement->position : 0.0f; }
    float fundamental() const noexcept { return measurement ? measurement->fundamental : 0.0f; }
    float partial(int k) const noexcept {
        return measurement && k >= 0 && k < maxPartials ? measurement->partials[static_cast<std::size_t>(k)] : 0.0f;
    }
    bool operator==(const Resynthesis& o) const noexcept {
        return on == o.on && (measurement == o.measurement || (measurement && o.measurement && *measurement == *o.measurement));
    }
    bool isDefault() const noexcept { return *this == Resynthesis{}; }
    bool measured() const noexcept { return fundamental() > 0.0f; }
    bool valid() const noexcept {
        if (measurement) {
            const auto& m = *measurement;
            if (!std::isfinite(m.position) || m.position < 0.0f || m.position > 1.0f || !std::isfinite(m.fundamental)) return false;
            if (m.fundamental != 0.0f && (m.fundamental < minFundamental || m.fundamental > maxFundamental)) return false;
            for (const float a : m.partials) if (!std::isfinite(a) || a < 0.0f || a > 1.0f) return false;
        }
        return !on || measured();
    }
};

// Sampler shaping of a sample channel (PARITY-28, format 80): where in the sample it starts (`start`, the fraction of
// the sample, or of its slice or zone, skipped at the front), whether it plays backwards, a fine tune in cents, an
// AHDSR volume envelope (attack, hold, decay to `sustain`, release on note-off) and a one-pole low- or high-pass
// filter. The default changes nothing: the sample plays as it always did. Granular, resynthesized and instrument
// channels ignore it. Message thread to set; the audio thread only reads it.
struct SampleShape {
    static constexpr float maxStart = 0.95f, maxFineCents = 100.0f, maxStageMs = 10000.0f, minCutoff = 20.0f, maxCutoff = 20000.0f;
    static constexpr std::uint8_t filterOff = 0, filterLowPass = 1, filterHighPass = 2;
    float start{0.0f};
    bool reverse{false};
    float fineCents{0.0f};
    bool envelope{false};
    float attackMs{0.0f}, holdMs{0.0f}, decayMs{200.0f}, sustain{1.0f}, releaseMs{30.0f};
    std::uint8_t filter{filterOff};
    float cutoff{maxCutoff};
    // Loop points (format 82): while the note is held the sample repeats between loopStart and loopEnd (fractions of its length), forward or
    // back and forth, and ends with the note's release. A forward loop can crossfade its seam. Not with reverse.
    static constexpr float minLoopSpan = 0.002f, maxCrossfadeMs = 500.0f;
    bool loop{false}, pingPong{false};
    float loopStart{0.0f}, loopEnd{1.0f}, crossfadeMs{0.0f};
    bool operator==(const SampleShape&) const = default;
    bool isDefault() const noexcept { return *this == SampleShape{}; }
    static bool stageOk(float ms) noexcept { return std::isfinite(ms) && ms >= 0.0f && ms <= maxStageMs; }
    bool valid() const noexcept {
        return std::isfinite(start) && start >= 0.0f && start <= maxStart && std::isfinite(fineCents) && fineCents >= -maxFineCents
            && fineCents <= maxFineCents && stageOk(attackMs) && stageOk(holdMs) && stageOk(decayMs) && stageOk(releaseMs)
            && std::isfinite(sustain) && sustain >= 0.0f && sustain <= 1.0f && filter <= filterHighPass
            && std::isfinite(cutoff) && cutoff >= minCutoff && cutoff <= maxCutoff
            && std::isfinite(loopStart) && std::isfinite(loopEnd) && loopStart >= 0.0f && loopEnd <= 1.0f && loopEnd - loopStart >= minLoopSpan
            && std::isfinite(crossfadeMs) && crossfadeMs >= 0.0f && crossfadeMs <= maxCrossfadeMs && !(loop && reverse) && (loop || (!pingPong && crossfadeMs == 0.0f));
    }
};

// Immutable custom patches are shared by document copies and callback snapshots.
struct CustomSynthPatch {
    std::shared_ptr<const Patch> value;
    bool operator==(const CustomSynthPatch& other) const noexcept {
        return value == other.value || (value && other.value && user_synth::sameEditable(*value, *other.value));
    }
};

struct Channel {
    float volume{defaultChannelVolume};  // 0..1
    float pan{0.0f};                     // -1..1
    bool mute{false}, solo{false};
    std::int16_t output{masterOutput};   // masterOutput or a Session track index (16-bit since LIVE-04: more than 127 tracks)
    std::uint8_t chokeGroup{0};          // 0: none. Hits in a group cut off every other sound of the group.
    int instrumentPreset{-1}; // -1: sample, otherwise an index in alien::presets
    CustomSynthPatch customPatch; // immutable user settings for instrumentPreset, when present
    bool plugin{false};       // a VST3 instrument (T1-09) plays this channel; ChannelInfo says which
    Granular granular;        // a sample channel's granular playback (T2-01); off by default
    Resynthesis resynthesis;  // a sample channel's resynthesis (T2-01); off by default, and never with granular
    SampleShape shape;        // a sample channel's start, reverse, fine tune, envelope and filter (PARITY-28); the default changes nothing
    Drum drum;                // a drum-synth channel's settings (INST-06); kept, and ignored, on other presets
    Strings strings;          // a string channel's settings (INST-05 part 6); kept, and ignored, on other presets
    bool isSynth() const noexcept { return instrumentPreset >= 0; }
    const Patch& synthPatch() const noexcept {
        return customPatch.value ? *customPatch.value
            : alien::presets[static_cast<std::size_t>(std::clamp(instrumentPreset, 0, alien::presetCount - 1))];
    }
    // Plays notes rather than a sample: the built-in synth or a plugin instrument.
    bool isInstrument() const noexcept { return isSynth() || plugin; }
    bool operator==(const Channel&) const = default;
    bool valid() const noexcept {
        return std::isfinite(volume) && volume >= 0.0f && volume <= 1.0f
            && std::isfinite(pan) && pan >= -1.0f && pan <= 1.0f
            && output >= masterOutput && output <= maxOutputTrack && chokeGroup <= maxChokeGroup
            && instrumentPreset >= -1 && instrumentPreset < alien::presetCount && !(plugin && instrumentPreset >= 0)
            && (!customPatch.value || (isSynth() && user_synth::validLive(instrumentPreset, *customPatch.value)))
            && granular.valid() && !(granular.on && isInstrument())
            && shape.valid() && resynthesis.valid() && !(resynthesis.on && (isInstrument() || granular.on)) && drum.valid() && strings.valid();
    }
};

// A part of a channel's file on a range of keys (T2-01, format 38): source frames `start` to `end` (end exclusive)
// play for notes `low` to `high`, at their own pitch on `root`. A zone may play a file of its own instead (a
// multisample, format 39): `file` names it, and is empty for the channel's own sample. Frames {0, 0} are the whole file.
inline constexpr int maxKeyZones = 16;
struct KeyZone {
    std::int64_t start{}, end{};
    int low{}, high{}, root{};
    std::string file;
    bool wholeFile() const noexcept { return start == 0 && end == 0; }
    bool operator==(const KeyZone&) const = default;
};
// One to sixteen zones, each on keys above the one before, so a note finds at most one.
inline bool validKeyZones(const std::vector<KeyZone>& zones) noexcept {
    if (zones.empty() || zones.size() > static_cast<std::size_t>(maxKeyZones)) return false;
    for (std::size_t i = 0; i < zones.size(); ++i) {
        const auto& z = zones[i];
        if (z.start < 0 || (z.end <= z.start && !z.wholeFile()) || z.low < 0 || z.high > 127 || z.low > z.high || z.root < 0 || z.root > 127
            || (i > 0 && z.low <= zones[i - 1].high) || z.file.size() > static_cast<std::size_t>(maxSampleBytes)
            || z.file.rfind("builtin:", 0) == 0) return false;
    }
    return true;
}

// Where a channel's sound comes from. Message thread only.
inline constexpr int maxSoundFontPreset = 65535;
struct ChannelInfo {
    std::string name;
    // "" (silent), "builtin:<id>" (a synthesized drum sound), or the path of an audio file.
    std::string sample;
    // The part of a file sample the channel plays (T2-01, format 37): source frames, end exclusive. {0, 0} is the whole
    // file. Slices share the file's decoded audio.
    std::int64_t sliceStart{}, sliceEnd{};
    // Which preset (by its place in the file) a SoundFont sample plays (T2-02, format 135); 0 for anything else.
    int soundFontPreset{};
    bool wholeSample() const noexcept { return sliceStart == 0 && sliceEnd == 0; }
    // Key zones: parts of the file on keys, so one channel plays several slices from the piano roll. Null when the
    // channel plays its sample on every key. Compared by content.
    std::shared_ptr<const std::vector<KeyZone>> zones;
    bool hasZones() const noexcept { return zones != nullptr && !zones->empty(); }
    // A VST3 instrument (T1-09): its saved description (XML) and state (JUCE base64), and its instance identity.
    // Held by pointer and compared by content, so a channel without one stays small (projects are copied often).
    struct Plugin {
        std::string description, state;
        std::uint64_t instance{};
        bool operator==(const Plugin&) const = default;
    };
    std::shared_ptr<const Plugin> plugin;
    // A layer channel (T2-02, format 43): the lanes of the channels its notes play, together, instead of a sound of
    // its own. Lanes, not rows, so a member keeps its place when channels move; a removed member is skipped.
    std::vector<std::uint64_t> layers;
    bool isLayer() const noexcept { return !layers.empty(); }
    bool hasPlugin() const { return plugin != nullptr && !plugin->description.empty(); }
    const std::string& pluginDescription() const { return plugin ? plugin->description : none(); }
    const std::string& pluginState() const { return plugin ? plugin->state : none(); }
    std::uint64_t pluginInstance() const { return plugin ? plugin->instance : 0; }
    bool operator==(const ChannelInfo& o) const {
        return name == o.name && sample == o.sample && sliceStart == o.sliceStart && sliceEnd == o.sliceEnd && soundFontPreset == o.soundFontPreset
            && hasZones() == o.hasZones() && (!hasZones() || *zones == *o.zones)
            && (plugin == o.plugin || (plugin && o.plugin && *plugin == *o.plugin)) && layers == o.layers;
    }
private:
    static const std::string& none() { static const std::string empty; return empty; }
public:
    bool isBuiltin() const { return sample.rfind("builtin:", 0) == 0; }
    bool isFile() const { return !sample.empty() && !isBuiltin(); }
    std::string builtinId() const { return isBuiltin() ? sample.substr(8) : std::string{}; }
    // Every audio file the channel names: its sample, then each key zone's own file (a multisample), in key order.
    std::vector<std::string> files() const {
        std::vector<std::string> out;
        if (isFile()) out.push_back(sample);
        if (zones) for (const auto& z : *zones) if (!z.file.empty() && std::find(out.begin(), out.end(), z.file) == out.end()) out.push_back(z.file);
        return out;
    }
    // Moves every file the channel names to where `to` says (`to` answers the path unchanged to leave one), keeping its
    // slice and key zones. A zone moved onto the channel's own sample names it by an empty file again.
    template <class To> bool moveFiles(To&& to) {
        if (!isFile()) return false;
        bool changed = false;
        if (auto moved = std::string(to(sample)); moved != sample) { sample = std::move(moved); changed = true; }
        if (!zones) return changed;
        auto next = *zones;
        for (auto& z : next) {
            if (!z.file.empty()) z.file = to(z.file);
            if (z.file == sample) z.file.clear();
        }
        if (next == *zones) return changed;
        zones = std::make_shared<const std::vector<KeyZone>>(std::move(next));
        return true;
    }
};

// The immutable view of a project that the audio thread plays from.
inline constexpr int maxLayers = 8;   // channels one layer channel plays
struct Snapshot {
    int channelCount{};
    std::array<Channel, maxChannels> channels{};
    // Per channel, the rows a layer channel plays (bit n: row n), resolved from its lanes; 0 for an ordinary channel.
    std::array<std::uint64_t, maxChannels> layerRows{};
    int selectedPattern{};
    float swing{};
    std::array<std::shared_ptr<const Pattern>, maxPatterns> patterns{};
    std::array<std::uint64_t, maxPatterns> clips{}; // library identities, independent of editor selection
    bool anySolo{};
    int indexOfClip(std::uint64_t clip) const noexcept {
        if (clip != 0) for (int i = 0; i < maxPatterns; ++i)
            if (clips[static_cast<std::size_t>(i)] == clip && pattern(i) != nullptr) return i;
        return -1;
    }
    const Pattern* pattern(int index) const noexcept {
        return index >= 0 && index < maxPatterns ? patterns[static_cast<std::size_t>(index)].get() : nullptr;
    }
    // The pattern that plays now, or nullptr when there is none.
    const Pattern* selected() const noexcept { return pattern(selectedPattern); }
    // Mute and solo applied: does this channel sound when the pattern plays?
    bool audible(int channel) const noexcept {
        if (channel < 0 || channel >= channelCount) return false;
        const auto& c = channels[static_cast<std::size_t>(channel)];
        return !c.mute && (!anySolo || c.solo);
    }
};

struct Project {
    int channelCount{};
    std::array<Channel, maxChannels> channels{};
    std::array<ChannelInfo, maxChannels> info{};
    int patternCount{1};
    std::array<std::shared_ptr<const Pattern>, maxPatterns> patterns{};
    std::array<std::string, maxPatterns> patternNames{};
    int selectedPattern{};
    float swing{};  // 0..1: how late every second sixteenth lands (1 = three quarters of the way to the next)
    int nameColumnWidth{defaultNameColumn};   // a view setting like selectedPattern: not an undoable edit
    // Identities for the project's clip library (T1-03 increment C; see docs/SHARED_CLIP_MODEL.md). Each channel's
    // row is a lane with a stable id, so a reordered channel keeps its content and a new channel never inherits a
    // deleted one's; each pattern slot names the library clip that holds its content (0 until the document has
    // put it there). Both move with their channel or pattern.
    std::array<std::uint64_t, maxChannels> lanes{};
    std::array<std::uint64_t, maxPatterns> clips{};
    std::uint64_t nextLane{1};

    static const std::shared_ptr<const Pattern>& emptyPattern() {
        static const auto empty = std::make_shared<const Pattern>();
        return empty;
    }

    // FL's starting rack: four channels and one empty pattern.
    static Project createDefault() {
        Project p;
        p.patterns[0] = emptyPattern();
        p.patternNames[0] = "Pattern 1";
        p.addChannel("Kick", "builtin:kick");
        p.addChannel("Clap", "builtin:clap");
        p.addChannel("Hat", "builtin:hat");
        p.addChannel("Snare", "builtin:snare");
        return p;
    }

    // ---- queries -------------------------------------------------------------
    const Pattern& pattern(int index) const { return *patterns[static_cast<std::size_t>(index)]; }
    bool validPattern(int index) const noexcept { return index >= 0 && index < patternCount; }
    bool validChannel(int index) const noexcept { return index >= 0 && index < channelCount; }
    bool validStep(int pattern, int channel, int step) const noexcept {
        return validPattern(pattern) && validChannel(channel) && step >= 0 && step < maxSteps;
    }
    bool anySolo() const noexcept {
        for (int c = 0; c < channelCount; ++c) if (channels[static_cast<std::size_t>(c)].solo) return true;
        return false;
    }
    // Would the channel sound if the pattern played now (mute and solo applied)?
    bool audible(int channel) const noexcept {
        if (!validChannel(channel)) return false;
        const auto& c = channels[static_cast<std::size_t>(channel)];
        return !c.mute && (!anySolo() || c.solo);
    }

    // ---- pattern edits (each returns true when something changed) --------------
    bool selectPattern(int index) {
        if (!validPattern(index) || index == selectedPattern) return false;
        selectedPattern = index; return true;
    }
    bool setNameColumnWidth(int width) {
        width = std::clamp(width, minNameColumn, maxNameColumn);
        if (width == nameColumnWidth) return false;
        nameColumnWidth = width; return true;
    }
    // Adds an empty pattern, or a copy of `copyFrom`. The new pattern becomes the selected one.
    bool addPattern(int copyFrom = -1) {
        if (patternCount >= maxPatterns) return false;
        const int slot = patternCount++;
        patterns[static_cast<std::size_t>(slot)] = validPattern(copyFrom) && copyFrom != slot
            ? patterns[static_cast<std::size_t>(copyFrom)] : emptyPattern();
        patternNames[static_cast<std::size_t>(slot)] = freshPatternName();
        clips[static_cast<std::size_t>(slot)] = 0;   // a copy is a new, independent pattern
        selectedPattern = slot;
        return true;
    }
    // PARITY-28 "Split by channel": the channels that play something in pattern `index` (a step on, or a piano-roll
    // row with notes), in rack order.
    std::vector<int> playingChannels(int index) const {
        std::vector<int> rows;
        if (!validPattern(index)) return rows;
        const auto& p = pattern(index);
        for (int c = 0; c < channelCount; ++c) {
            const auto row = static_cast<std::size_t>(c);
            const bool plays = p.notes[row] ? !p.notes[row]->notes.empty()
                                            : std::any_of(p.steps[row].begin(), p.steps[row].end(), [](const Step& s) { return s.on; });
            if (plays) rows.push_back(c);
        }
        return rows;
    }
    // Adds one pattern for each channel that plays in pattern `index`: a copy of it in which every other channel is
    // silent (steps, notes, row length and rate cleared), named "<pattern> - <channel>". The pattern itself is
    // kept, and the selection stays where it was. Refuses (changing nothing) when fewer than two channels play, or
    // the new patterns do not fit.
    bool splitPatternByChannel(int index) {
        const auto rows = playingChannels(index);
        if (rows.size() < 2 || patternCount + static_cast<int>(rows.size()) > maxPatterns) return false;
        const auto base = patternNames[static_cast<std::size_t>(index)];
        const auto source = patterns[static_cast<std::size_t>(index)];
        for (const int keep : rows) {
            const int slot = patternCount++;
            auto copy = std::make_shared<Pattern>(*source);
            for (int c = 0; c < maxChannels; ++c) {
                if (c == keep) continue;
                const auto row = static_cast<std::size_t>(c);
                copy->notes[row].reset(); copy->noteRevisions[row] = 0; copy->rowLengths[row] = 0; copy->rowRates[row] = 0;
                for (auto& s : copy->steps[row]) s = Step{};
            }
            patterns[static_cast<std::size_t>(slot)] = std::move(copy);
            auto name = clean(base + " - " + info[static_cast<std::size_t>(keep)].name);
            for (int n = 2; std::find(patternNames.begin(), patternNames.begin() + slot, name) != patternNames.begin() + slot; ++n)
                name = clean(base + " - " + info[static_cast<std::size_t>(keep)].name) + " " + std::to_string(n);
            patternNames[static_cast<std::size_t>(slot)] = std::move(name);
            clips[static_cast<std::size_t>(slot)] = 0;   // each is a new, independent pattern
        }
        return true;
    }
    bool deletePattern(int index) {
        if (!validPattern(index) || patternCount <= 1) return false;
        for (int i = index; i + 1 < patternCount; ++i) {
            patterns[static_cast<std::size_t>(i)] = patterns[static_cast<std::size_t>(i + 1)];
            patternNames[static_cast<std::size_t>(i)] = patternNames[static_cast<std::size_t>(i + 1)];
            clips[static_cast<std::size_t>(i)] = clips[static_cast<std::size_t>(i + 1)];
        }
        --patternCount;
        patterns[static_cast<std::size_t>(patternCount)].reset();
        patternNames[static_cast<std::size_t>(patternCount)].clear();
        clips[static_cast<std::size_t>(patternCount)] = 0;
        if (selectedPattern > index || selectedPattern >= patternCount) selectedPattern = std::max(0, selectedPattern - 1);
        return true;
    }
    bool renamePattern(int index, std::string name) {
        name = clean(std::move(name));
        if (!validPattern(index) || name.empty() || patternNames[static_cast<std::size_t>(index)] == name) return false;
        patternNames[static_cast<std::size_t>(index)] = std::move(name); return true;
    }
    bool setPatternLength(int index, int length) {
        if (!validPattern(index) || !validLength(length) || pattern(index).length == length) return false;
        // Refuse a destructive shortening rather than silently truncating notes.
        for (const auto& sequence : pattern(index).notes) if (sequence)
            for (std::size_t n = 0; n < sequence->notes.size(); ++n)
                if (PianoRollPattern::toTicks(sequence->notes[n].startStep) + PianoRollPattern::toTicks(sequence->notes[n].lengthSteps)
                    > length * PianoRollPattern::ticksPerStep) return false;
        edit(index, [&](Pattern& p) {
            p.length = length;
            for (auto& sequence : p.notes) if (sequence) {
                auto copy = std::make_shared<PianoRollPattern>(*sequence);
                copy->loopSteps = length; sequence = std::move(copy);
            }
            for (std::size_t c = 0; c < p.notes.size(); ++c) if (p.notes[c]) p.noteRevisions[c] = nextNoteRevision();
        });
        return true;
    }
    bool clearPattern(int index) {
        if (!validPattern(index) || (pattern(index).empty() && pattern(index).rowLengths == decltype(Pattern::rowLengths){} && pattern(index).rowRates == decltype(Pattern::rowRates){}
            && std::none_of(pattern(index).notes.begin(), pattern(index).notes.end(), [](const auto& row) { return row != nullptr; }))) return false;
        edit(index, [](Pattern& p) { p.notes = {}; p.noteRevisions = {}; p.rowLengths = {}; p.rowRates = {}; for (auto& row : p.steps) for (auto& s : row) s = Step{}; });
        return true;
    }
    bool clearChannelSteps(int index, int channel) {
        if (!validPattern(index) || !validChannel(channel)) return false;
        const auto& row = pattern(index).steps[static_cast<std::size_t>(channel)];
        if (!pattern(index).notes[static_cast<std::size_t>(channel)]
            && std::none_of(row.begin(), row.end(), [](const Step& s) { return s.on; })) return false;
        edit(index, [&](Pattern& p) { p.notes[static_cast<std::size_t>(channel)].reset(); p.noteRevisions[static_cast<std::size_t>(channel)] = 0; for (auto& s : p.steps[static_cast<std::size_t>(channel)]) s = Step{}; });
        return true;
    }


    bool setChannelNotes(int pat, int channel, const PianoRollPattern& sequence) {
        if (!validPattern(pat) || !validChannel(channel) || !sequence.valid()
            || sequence.loopSteps != pattern(pat).length) return false;
        const auto& previous = pattern(pat).notes[static_cast<std::size_t>(channel)];
        if (previous && Pattern::sameNotes(*previous, sequence)) return false;
        auto stored = std::make_shared<const PianoRollPattern>(sequence);
        edit(pat, [&](Pattern& p) { p.notes[static_cast<std::size_t>(channel)] = std::move(stored); p.noteRevisions[static_cast<std::size_t>(channel)] = nextNoteRevision(); p.rowLengths[static_cast<std::size_t>(channel)] = 0; p.rowRates[static_cast<std::size_t>(channel)] = 0; });
        return true;
    }
    bool isNoteChannel(int pat, int channel) const noexcept {
        return validPattern(pat) && validChannel(channel) && pattern(pat).notes[static_cast<std::size_t>(channel)] != nullptr;
    }
    // PROD-04: a step row's own loop length (1..maxSteps), or 0 for the whole pattern. A length at or past the
    // pattern's is stored as 0, so the row follows the pattern if it later grows.
    bool setRowLength(int pat, int channel, int steps) {
        if (!validPattern(pat) || !validChannel(channel) || steps < 0 || steps > maxSteps) return false;
        if (steps > 0 && isNoteChannel(pat, channel)) return false;
        const auto stored = static_cast<std::uint8_t>(steps >= pattern(pat).length ? 0 : steps);
        if (pattern(pat).rowLengths[static_cast<std::size_t>(channel)] == stored) return false;
        edit(pat, [&](Pattern& p) { p.rowLengths[static_cast<std::size_t>(channel)] = stored; });
        return true;
    }
    int rowLength(int pat, int channel) const noexcept { return validPattern(pat) ? pattern(pat).rowLength(channel) : 0; }
    // PROD-04: a step row's rate (an index into rowRateUp/rowRateDown, 0 the pattern's own).
    bool setRowRate(int pat, int channel, int rate) {
        if (!validPattern(pat) || !validChannel(channel) || rate < 0 || rate >= rowRateCount) return false;
        if (rate > 0 && isNoteChannel(pat, channel)) return false;
        if (pattern(pat).rowRates[static_cast<std::size_t>(channel)] == rate) return false;
        edit(pat, [&](Pattern& p) { p.rowRates[static_cast<std::size_t>(channel)] = static_cast<std::uint8_t>(rate); });
        return true;
    }
    int rowRate(int pat, int channel) const noexcept { return validPattern(pat) ? pattern(pat).rowRate(channel) : 0; }

    // Row tools affect only the row's audible length (PROD-04: its own, when shorter). Hidden steps survive.
    using StepRow = std::array<Step, maxSteps>;
    bool pasteRow(int pat, int channel, const StepRow& source) {
        if (!validPattern(pat) || !validChannel(channel) || isNoteChannel(pat, channel)
            || std::any_of(source.begin(), source.end(), [](const Step& s) { return !s.valid(); })) return false;
        auto row = pattern(pat).steps[static_cast<std::size_t>(channel)];
        std::copy_n(source.begin(), pattern(pat).length, row.begin());
        if (row == pattern(pat).steps[static_cast<std::size_t>(channel)]) return false;
        edit(pat, [&](Pattern& p) { p.steps[static_cast<std::size_t>(channel)] = row; }); return true;
    }
    bool fillEvery(int pat, int channel, int interval) {
        if (!validPattern(pat) || !validChannel(channel) || (interval != 2 && interval != 4 && interval != 8)) return false;
        auto row = pattern(pat).steps[static_cast<std::size_t>(channel)];
        for (int s = 0; s < rowLength(pat, channel); ++s) row[static_cast<std::size_t>(s)].on = s % interval == 0;
        return pasteRow(pat, channel, row);
    }
    bool rotateRow(int pat, int channel, int distance) {
        if (!validPattern(pat) || !validChannel(channel)) return false;
        const int len = rowLength(pat, channel), shift = ((distance % len) + len) % len;
        if (shift == 0) return false;
        auto row = pattern(pat).steps[static_cast<std::size_t>(channel)];
        std::rotate(row.begin(), row.begin() + len - shift, row.begin() + len);
        return pasteRow(pat, channel, row);
    }
    bool reverseRow(int pat, int channel) {
        if (!validPattern(pat) || !validChannel(channel)) return false;
        auto row = pattern(pat).steps[static_cast<std::size_t>(channel)];
        std::reverse(row.begin(), row.begin() + rowLength(pat, channel));
        return pasteRow(pat, channel, row);
    }
    bool repeatRow(int pat, int channel, int period) {
        if (!validPattern(pat) || !validChannel(channel) || period < 1 || period >= rowLength(pat, channel)) return false;
        auto row = pattern(pat).steps[static_cast<std::size_t>(channel)];
        for (int s = period; s < rowLength(pat, channel); ++s) row[static_cast<std::size_t>(s)] = row[static_cast<std::size_t>(s % period)];
        return pasteRow(pat, channel, row);
    }
    // Insert a full channel clone directly below its source, in every pattern.
    bool duplicateChannel(int index) {
        if (!validChannel(index) || channelCount >= maxChannels) return false;
        for (int i = channelCount; i > index + 1; --i) {
            channels[static_cast<std::size_t>(i)] = channels[static_cast<std::size_t>(i - 1)];
            info[static_cast<std::size_t>(i)] = info[static_cast<std::size_t>(i - 1)];
            lanes[static_cast<std::size_t>(i)] = lanes[static_cast<std::size_t>(i - 1)];
        }
        channels[static_cast<std::size_t>(index + 1)] = channels[static_cast<std::size_t>(index)];
        info[static_cast<std::size_t>(index + 1)] = info[static_cast<std::size_t>(index)];
        lanes[static_cast<std::size_t>(index + 1)] = nextLane++;   // the copy's row is a lane of its own
        info[static_cast<std::size_t>(index + 1)].name = clean(info[static_cast<std::size_t>(index)].name + " copy");
        ++channelCount;
        forEachPattern([&](Pattern& p) {
            for (int i = channelCount - 1; i > index + 1; --i) {
                p.steps[static_cast<std::size_t>(i)] = p.steps[static_cast<std::size_t>(i - 1)];
                p.notes[static_cast<std::size_t>(i)] = p.notes[static_cast<std::size_t>(i - 1)];
                p.noteRevisions[static_cast<std::size_t>(i)] = p.noteRevisions[static_cast<std::size_t>(i - 1)];
                p.rowLengths[static_cast<std::size_t>(i)] = p.rowLengths[static_cast<std::size_t>(i - 1)];
                p.rowRates[static_cast<std::size_t>(i)] = p.rowRates[static_cast<std::size_t>(i - 1)];
            }
            p.rowLengths[static_cast<std::size_t>(index + 1)] = p.rowLengths[static_cast<std::size_t>(index)];
            p.rowRates[static_cast<std::size_t>(index + 1)] = p.rowRates[static_cast<std::size_t>(index)];
            p.steps[static_cast<std::size_t>(index + 1)] = p.steps[static_cast<std::size_t>(index)];
            p.notes[static_cast<std::size_t>(index + 1)] = p.notes[static_cast<std::size_t>(index)];
            p.noteRevisions[static_cast<std::size_t>(index + 1)] = p.noteRevisions[static_cast<std::size_t>(index)];
        });
        return true;
    }

    // ---- step edits -----------------------------------------------------------
    bool setStep(int pat, int channel, int step, const Step& value) {
        if (!validStep(pat, channel, step) || isNoteChannel(pat, channel) || !value.valid()) return false;
        if (pattern(pat).steps[static_cast<std::size_t>(channel)][static_cast<std::size_t>(step)] == value) return false;
        edit(pat, [&](Pattern& p) { p.steps[static_cast<std::size_t>(channel)][static_cast<std::size_t>(step)] = value; });
        return true;
    }
    // Turning a step on or off leaves its velocity, pan, pitch, probability, gate, nudge and ratchet alone.
    bool setStepOn(int pat, int channel, int step, bool on) {
        if (!validStep(pat, channel, step)) return false;
        auto s = pattern(pat).steps[static_cast<std::size_t>(channel)][static_cast<std::size_t>(step)];
        if (s.on == on) return false;
        s.on = on;
        return setStep(pat, channel, step, s);
    }
    bool setStepField(int pat, int channel, int step, StepField field, int value) {
        if (!validStep(pat, channel, step)) return false;
        auto s = pattern(pat).steps[static_cast<std::size_t>(channel)][static_cast<std::size_t>(step)];
        setField(s, field, value);
        return setStep(pat, channel, step, s);
    }

    // ---- channel edits --------------------------------------------------------
    bool addChannel(std::string name, std::string sample) {
        if (channelCount >= maxChannels) return false;
        const auto slot = static_cast<std::size_t>(channelCount++);
        channels[slot] = Channel{};
        info[slot] = {clean(std::move(name)), std::move(sample)};
        lanes[slot] = nextLane++;
        if (info[slot].name.empty()) info[slot].name = "Channel " + std::to_string(channelCount);
        return true;
    }
    // Removes the channel and its steps in every pattern; the channels after it move up.
    bool removeChannel(int index) {
        if (!validChannel(index)) return false;
        for (int i = index; i + 1 < channelCount; ++i) {
            channels[static_cast<std::size_t>(i)] = channels[static_cast<std::size_t>(i + 1)];
            info[static_cast<std::size_t>(i)] = std::move(info[static_cast<std::size_t>(i + 1)]);
            lanes[static_cast<std::size_t>(i)] = lanes[static_cast<std::size_t>(i + 1)];
        }
        --channelCount;
        channels[static_cast<std::size_t>(channelCount)] = Channel{};
        info[static_cast<std::size_t>(channelCount)] = {};
        lanes[static_cast<std::size_t>(channelCount)] = 0;
        forEachPattern([&](Pattern& p) {
            for (int i = index; i + 1 < maxChannels; ++i) {
                p.steps[static_cast<std::size_t>(i)] = p.steps[static_cast<std::size_t>(i + 1)];
                p.notes[static_cast<std::size_t>(i)] = p.notes[static_cast<std::size_t>(i + 1)];
                p.noteRevisions[static_cast<std::size_t>(i)] = p.noteRevisions[static_cast<std::size_t>(i + 1)];
                p.rowLengths[static_cast<std::size_t>(i)] = p.rowLengths[static_cast<std::size_t>(i + 1)];
                p.rowRates[static_cast<std::size_t>(i)] = p.rowRates[static_cast<std::size_t>(i + 1)];
            }
            p.steps[maxChannels - 1] = {}; p.notes[maxChannels - 1].reset(); p.noteRevisions[maxChannels - 1] = 0; p.rowLengths[maxChannels - 1] = 0; p.rowRates[maxChannels - 1] = 0;
        });
        return true;
    }
    // Swaps the channel with its neighbour above (delta < 0) or below (delta > 0), steps included.
    bool moveChannel(int index, int delta) {
        const int other = index + (delta < 0 ? -1 : 1);
        if (delta == 0 || !validChannel(index) || !validChannel(other)) return false;
        std::swap(channels[static_cast<std::size_t>(index)], channels[static_cast<std::size_t>(other)]);
        std::swap(info[static_cast<std::size_t>(index)], info[static_cast<std::size_t>(other)]);
        std::swap(lanes[static_cast<std::size_t>(index)], lanes[static_cast<std::size_t>(other)]);
        forEachPattern([&](Pattern& p) { std::swap(p.steps[static_cast<std::size_t>(index)], p.steps[static_cast<std::size_t>(other)]); std::swap(p.notes[static_cast<std::size_t>(index)], p.notes[static_cast<std::size_t>(other)]); std::swap(p.noteRevisions[static_cast<std::size_t>(index)], p.noteRevisions[static_cast<std::size_t>(other)]); std::swap(p.rowLengths[static_cast<std::size_t>(index)], p.rowLengths[static_cast<std::size_t>(other)]); std::swap(p.rowRates[static_cast<std::size_t>(index)], p.rowRates[static_cast<std::size_t>(other)]); });
        return true;
    }
    // The row of the channel on `lane`, or -1.
    int rowOfLane(std::uint64_t lane) const noexcept {
        if (lane != 0) for (int c = 0; c < channelCount; ++c) if (lanes[static_cast<std::size_t>(c)] == lane) return c;
        return -1;
    }
    // The rows layer channel `index` plays: its members still in the rack, not itself and not other layers.
    std::uint64_t layerRows(int index) const noexcept {
        if (!validChannel(index)) return 0;
        std::uint64_t rows = 0;
        for (const auto lane : info[static_cast<std::size_t>(index)].layers) {
            const int row = rowOfLane(lane);
            if (row >= 0 && row != index && !info[static_cast<std::size_t>(row)].isLayer()) rows |= std::uint64_t{1} << row;
        }
        return rows;
    }
    // True when channel `index` is a member of some layer channel.
    bool inLayer(int index) const noexcept {
        if (!validChannel(index)) return false;
        for (int c = 0; c < channelCount; ++c)
            if (c != index && ((layerRows(c) >> index) & 1u) != 0) return true;
        return false;
    }
    // Makes channel `index` a layer of the channels on `rows` (none: an ordinary channel again).
    bool setLayers(int index, const std::vector<int>& rows) {
        if (!validChannel(index) || rows.size() > static_cast<std::size_t>(maxLayers)) return false;
        std::vector<std::uint64_t> layerLanes;
        for (const int row : rows) {
            if (!validChannel(row) || row == index) return false;
            const auto lane = lanes[static_cast<std::size_t>(row)];
            if (std::find(layerLanes.begin(), layerLanes.end(), lane) == layerLanes.end()) layerLanes.push_back(lane);
        }
        auto& current = info[static_cast<std::size_t>(index)].layers;
        if (current == layerLanes) return false;
        current = std::move(layerLanes);
        return true;
    }
    bool setChannel(int index, const Channel& value) {
        if (!validChannel(index) || !value.valid() || channels[static_cast<std::size_t>(index)] == value) return false;
        channels[static_cast<std::size_t>(index)] = value; return true;
    }
    bool renameChannel(int index, std::string name) {
        name = clean(std::move(name));
        if (!validChannel(index) || name.empty() || info[static_cast<std::size_t>(index)].name == name) return false;
        info[static_cast<std::size_t>(index)].name = std::move(name); return true;
    }
    bool setSample(int index, std::string sample) {
        if (!validChannel(index) || sample.size() > maxSampleBytes) return false;
        const auto c = static_cast<std::size_t>(index);
        if (info[c].sample == sample && !channels[c].isInstrument()) return false;
        channels[c].instrumentPreset = -1;
        channels[c].customPatch = {};
        clearPlugin(c);
        info[c].sample = std::move(sample);
        info[c].sliceStart = info[c].sliceEnd = 0;   // a new sound is played whole
        info[c].soundFontPreset = 0;
        channels[c].resynthesis = {};                 // and the old sound's measurement no longer describes it
        info[c].zones.reset();
        return true;
    }
    // Chooses which preset of a SoundFont sample plays; whether the file has that many presets is checked where the file is known.
    bool setSoundFontPreset(int index, int preset) {
        if (!validChannel(index) || preset < 0 || preset > maxSoundFontPreset) return false;
        const auto c = static_cast<std::size_t>(index);
        if (!info[c].isFile() || info[c].soundFontPreset == preset) return false;
        info[c].soundFontPreset = preset;
        return true;
    }
    // Puts parts of the channel's file on keys, or with no zones plays it on every key again.
    bool setKeyZones(int index, std::vector<KeyZone> zones) {
        if (!validChannel(index)) return false;
        const auto c = static_cast<std::size_t>(index);
        if (zones.empty()) {
            if (!info[c].hasZones()) return false;
            info[c].zones.reset(); return true;
        }
        for (auto& z : zones) if (z.file == info[c].sample) z.file.clear();   // the channel's own sample has no name of its own
        if (!info[c].isFile() || channels[c].isInstrument() || !validKeyZones(zones) || (info[c].hasZones() && *info[c].zones == zones)) return false;
        info[c].zones = std::make_shared<const std::vector<KeyZone>>(std::move(zones));
        return true;
    }
    // Points every channel naming `from` (as its sample or a zone's file) at `to`, keeping slices and key zones.
    bool moveFile(const std::string& from, const std::string& to) {
        if (from.empty() || to.empty() || to.size() > maxSampleBytes) return false;
        bool changed = false;
        for (int c = 0; c < channelCount; ++c)
            changed = info[static_cast<std::size_t>(c)].moveFiles([&](const std::string& path) { return path == from ? to : path; }) || changed;
        return changed;
    }
    // Adds a channel after `index` for each slice between consecutive `bounds` (source frames, ascending, at least two
    // slices): each plays that part of the channel's file, with the channel's mix settings and no steps or notes. The
    // channel itself stays. False, and nothing changes, when it cannot.
    bool sliceChannel(int index, const std::vector<std::int64_t>& bounds) {
        if (!validChannel(index) || bounds.size() < 3) return false;
        const auto c = static_cast<std::size_t>(index);
        if (!info[c].isFile() || channels[c].isInstrument() || channelCount + static_cast<int>(bounds.size()) - 1 > maxChannels) return false;
        for (std::size_t i = 0; i + 1 < bounds.size(); ++i) if (bounds[i] < 0 || bounds[i + 1] <= bounds[i]) return false;
        const auto saved = *this;
        const auto base = info[c].name;
        for (std::size_t k = 0; k + 1 < bounds.size(); ++k) {
            const int at = index + static_cast<int>(k);
            if (!duplicateChannel(at)) { *this = saved; return false; }
            const auto made = static_cast<std::size_t>(at + 1);
            info[made].name = clean(base + " " + std::to_string(k + 1));
            info[made].sliceStart = bounds[k]; info[made].sliceEnd = bounds[k + 1];
            info[made].zones.reset();   // a slice channel plays its slice on every key
            forEachPattern([&](Pattern& p) { p.steps[made] = {}; p.notes[made] = nullptr; });
        }
        return true;
    }
    bool setInstrumentPreset(int index, int preset) {
        if (!validChannel(index) || preset < 0 || preset >= alien::presetCount) return false;
        const auto c = static_cast<std::size_t>(index);
        if (channels[c].instrumentPreset == preset && info[c].sample.empty() && !channels[c].customPatch.value) return false;
        clearPlugin(c);
        channels[c].customPatch = {};
        channels[c].instrumentPreset = preset; channels[c].granular.on = false; channels[c].resynthesis.on = false; info[c].sample.clear();
        info[c].sliceStart = info[c].sliceEnd = 0; info[c].zones.reset();   // an instrument has no sample to cut
        return true;
    }
    bool setInstrumentPatch(int index, int preset, const Patch& patch) {
        if (!validChannel(index) || !user_synth::validLive(preset, patch)) return false;
        const auto c = static_cast<std::size_t>(index);
        if (channels[c].instrumentPreset == preset && channels[c].customPatch.value
            && user_synth::sameEditable(*channels[c].customPatch.value, patch)) return false;
        auto canonical = alien::presets[static_cast<std::size_t>(preset)];
        for (const auto& control : user_synth::controls) canonical.*control.field = patch.*control.field;
        auto custom = std::make_shared<const Patch>(canonical);
        setInstrumentPreset(index, preset);
        channels[c].customPatch.value = std::move(custom);
        return true;
    }
    static constexpr std::size_t maxPluginDescriptionBytes = 65536, maxPluginStateBytes = 64u * 1024u * 1024u;
    // Gives a channel a plugin instrument (a fresh one: no saved state yet). instance must be non-zero and is
    // the new instance's identity.
    bool setPlugin(int index, std::string description, std::uint64_t instance) {
        if (!validChannel(index) || description.empty() || description.size() > maxPluginDescriptionBytes || instance == 0) return false;
        const auto c = static_cast<std::size_t>(index);
        channels[c].customPatch = {};
        channels[c].instrumentPreset = -1; channels[c].plugin = true; channels[c].granular.on = false; channels[c].resynthesis.on = false;
        info[c].sample.clear();
        info[c].sliceStart = info[c].sliceEnd = 0; info[c].zones.reset();
        info[c].plugin = std::make_shared<const ChannelInfo::Plugin>(ChannelInfo::Plugin{std::move(description), {}, instance});
        return true;
    }
    // Gives a channel's plugin a new identity (a duplicate is a second instance of the same sound).
    bool renewPluginInstance(int index, std::uint64_t instance) {
        if (!validChannel(index) || instance == 0 || !info[static_cast<std::size_t>(index)].hasPlugin()) return false;
        auto& i = info[static_cast<std::size_t>(index)];
        i.plugin = std::make_shared<const ChannelInfo::Plugin>(ChannelInfo::Plugin{i.plugin->description, i.plugin->state, instance});
        return true;
    }
    // Keeps what the plugin instance `instance` last reported as its state (a snapshot, not an edit of the sound).
    bool setPluginState(std::uint64_t instance, std::string state) {
        if (instance == 0 || state.size() > maxPluginStateBytes) return false;
        for (int c = 0; c < channelCount; ++c) {
            auto& i = info[static_cast<std::size_t>(c)];
            if (i.pluginInstance() != instance || !i.hasPlugin()) continue;
            if (i.pluginState() == state) return false;
            i.plugin = std::make_shared<const ChannelInfo::Plugin>(ChannelInfo::Plugin{i.plugin->description, std::move(state), instance});
            return true;
        }
        return false;
    }
    bool setSwing(float value) {
        if (!std::isfinite(value)) return false;
        value = std::clamp(value, 0.0f, 1.0f);
        if (value == swing) return false;
        swing = value; return true;
    }

    // ---- Session track bookkeeping ------------------------------------------
    // A channel routed to a track that no longer exists falls back to the master bus.
    void trackDeleted(int track) {
        for (int c = 0; c < channelCount; ++c) {
            auto& out = channels[static_cast<std::size_t>(c)].output;
            if (out == track) out = masterOutput;
            else if (out > track) --out;
        }
    }
    void tracksSwapped(int a, int b) {
        for (int c = 0; c < channelCount; ++c) {
            auto& out = channels[static_cast<std::size_t>(c)].output;
            if (out == a) out = static_cast<std::int8_t>(b);
            else if (out == b) out = static_cast<std::int8_t>(a);
        }
    }

    // ---- whole-project rules --------------------------------------------------
    bool valid() const noexcept {
        if (channelCount < 0 || channelCount > maxChannels || patternCount < 1 || patternCount > maxPatterns
            || selectedPattern < 0 || selectedPattern >= patternCount || !std::isfinite(swing) || swing < 0.0f || swing > 1.0f
            || nameColumnWidth < minNameColumn || nameColumnWidth > maxNameColumn)
            return false;
        for (int c = 0; c < maxChannels; ++c) {
            const auto i = static_cast<std::size_t>(c);
            if (!channels[i].valid() || info[i].name.size() > maxNameBytes || info[i].sample.size() > maxSampleBytes) return false;
            if (channels[i].isSynth() && !info[i].sample.empty()) return false;
            if (!info[i].wholeSample() && (!info[i].isFile() || info[i].sliceStart < 0 || info[i].sliceEnd <= info[i].sliceStart)) return false;
            if (info[i].zones != nullptr && (!info[i].isFile() || channels[i].isInstrument() || !validKeyZones(*info[i].zones))) return false;
            if (channels[i].plugin != info[i].hasPlugin() || (info[i].hasPlugin() && (!info[i].sample.empty() || info[i].pluginInstance() == 0))
                || (!info[i].hasPlugin() && info[i].plugin != nullptr)
                || info[i].pluginDescription().size() > maxPluginDescriptionBytes || info[i].pluginState().size() > maxPluginStateBytes) return false;
            if (c >= channelCount && !(channels[i] == Channel{} && info[i] == ChannelInfo{})) return false;
            if (c < channelCount ? lanes[i] == 0 || lanes[i] >= nextLane : lanes[i] != 0) return false;
            for (int d = 0; d < c && c < channelCount; ++d) if (lanes[static_cast<std::size_t>(d)] == lanes[i]) return false;
        }
        for (int p = 0; p < maxPatterns; ++p) {
            const auto i = static_cast<std::size_t>(p);
            if (p < patternCount) {
                if (patterns[i] == nullptr || !patterns[i]->valid() || patternNames[i].size() > maxNameBytes) return false;
                for (int c = channelCount; c < maxChannels; ++c) if (patterns[i]->notes[static_cast<std::size_t>(c)]) return false;
                for (int q = 0; q < p && clips[i] != 0; ++q) if (clips[static_cast<std::size_t>(q)] == clips[i]) return false;
            } else if (patterns[i] != nullptr || !patternNames[i].empty() || clips[i] != 0) return false;
        }
        return true;
    }
    // Identity-cheap comparison: patterns are compared by pointer first, so two
    // projects that share their patterns compare in a few microseconds.
    bool operator==(const Project& o) const {
        return selectedPattern == o.selectedPattern && nameColumnWidth == o.nameColumnWidth && sameContent(o);
    }
    // Everything except which pattern is selected and how wide the name column is, which are view settings like
    // the selected track or scene: choosing a different pattern or resizing the column is not an undoable edit.
    // Lane and clip ids are bookkeeping for the clip library, not content (a saved project gets new ones).
    bool sameContent(const Project& o) const {
        if (channelCount != o.channelCount || patternCount != o.patternCount
            || swing != o.swing || channels != o.channels || info != o.info || patternNames != o.patternNames)
            return false;
        for (int p = 0; p < patternCount; ++p) {
            const auto& a = patterns[static_cast<std::size_t>(p)];
            const auto& b = o.patterns[static_cast<std::size_t>(p)];
            if (a != b && !(*a == *b)) return false;
        }
        return true;
    }

    // The plugin instance identities by channel (0: no plugin), so the owner can tell when the instruments it
    // hosts no longer match (a channel added, removed, moved or given another instrument).
    std::array<std::uint64_t, maxChannels> pluginInstances() const {
        std::array<std::uint64_t, maxChannels> ids{};
        for (int c = 0; c < channelCount; ++c) ids[static_cast<std::size_t>(c)] = info[static_cast<std::size_t>(c)].pluginInstance();
        return ids;
    }
    // The channel played by the plugin instrument with this identity, or -1 (it was removed, or its sound changed).
    // Follows the instrument when channels move.
    int channelWithPlugin(std::uint64_t instance) const noexcept {
        if (instance == 0) return -1;
        for (int c = 0; c < channelCount; ++c)
            if (channels[static_cast<std::size_t>(c)].plugin && info[static_cast<std::size_t>(c)].pluginInstance() == instance) return c;
        return -1;
    }
    std::shared_ptr<const Snapshot> snapshot() const {
        auto s = std::make_shared<Snapshot>();
        s->channelCount = channelCount; s->channels = channels; s->selectedPattern = selectedPattern; s->swing = swing;
        s->patterns = patterns; s->clips = clips; s->anySolo = anySolo();
        for (int c = 0; c < channelCount; ++c) s->layerRows[static_cast<std::size_t>(c)] = layerRows(c);
        // Standalone legacy rack models have no document library (offline tools and tests).
        // Their immutable snapshots still need distinct local identities for latched playback.
        for (int p = 0; p < patternCount; ++p)
            if (s->clips[static_cast<std::size_t>(p)] == 0) s->clips[static_cast<std::size_t>(p)] = static_cast<std::uint64_t>(p + 1);
        return s;
    }

    static std::string clean(std::string text) {
        const auto first = text.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return {};
        text = text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
        if (text.size() > maxNameBytes) {
            std::size_t cut = maxNameBytes;
            while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut; // never split a UTF-8 character
            text.resize(cut);
        }
        return text;
    }

private:
    void clearPlugin(std::size_t c) {
        channels[c].plugin = false;
        info[c].plugin.reset();
    }
    std::string freshPatternName() const {
        for (int n = patternCount;; ++n) {
            const auto candidate = "Pattern " + std::to_string(n);
            bool used = false;
            for (int p = 0; p < patternCount - 1; ++p) used = used || patternNames[static_cast<std::size_t>(p)] == candidate;
            if (!used) return candidate;
        }
    }
    template <class Fn> void edit(int index, Fn&& fn) {
        auto copy = std::make_shared<Pattern>(*patterns[static_cast<std::size_t>(index)]);
        fn(*copy);
        patterns[static_cast<std::size_t>(index)] = std::move(copy);
    }
    template <class Fn> void forEachPattern(Fn&& fn) {
        for (int p = 0; p < patternCount; ++p) edit(p, fn);
    }
};

// Hands complete, immutable snapshots from the message thread to the audio
// thread (a RetiringMailbox): only a pointer ever crosses threads, and an old
// snapshot is released on the message thread once the audio thread has begun a
// block after leaving it (T1-04 D6).
class SnapshotMailbox {
public:
    SnapshotMailbox() : box(Project::createDefault().snapshot()) {}
    // Message thread (producers are serialised by a mutex the audio thread never takes).
    bool publish(std::shared_ptr<const Snapshot> value) { return box.publish(std::move(value)); }
    // Audio thread. The newest snapshot if one arrived since the last call, else nullptr.
    // The pointer stays valid until a later consume() returns non-null and one more has begun.
    const Snapshot* consume() noexcept { return box.consume(); }
    const Snapshot* current() const noexcept { return box.current(); }
    // Message thread: releases snapshots the audio thread has finished with.
    std::size_t collect() { return box.collect(); }
private:
    alien::RetiringMailbox<Snapshot> box;
};

} // namespace alien::rack

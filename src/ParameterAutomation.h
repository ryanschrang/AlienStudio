#pragma once
#include "Automation.h"
#include "MacroFollower.h"
#include "MacroEnvelope.h"
#include "MacroFormula.h"
#include "MacroShaper.h"
#include "MacroLfo.h"
#include <string>
#include <string_view>
namespace alien::automation {
// Persistent instance ID, never an FX slot index. Owners assign a fresh ID on
// insertion/replacement/duplication and preserve it on reorder, save/load and undo.
struct ParameterTarget {
    std::uint64_t instance{};
    std::string parameterId;
    bool operator==(const ParameterTarget&) const = default;
    bool valid() const noexcept {
        return instance != 0 && !parameterId.empty() && parameterId.size() <= 1024
            && parameterId.find('\0') == std::string::npos;
    }
};
// PARITY-33: the parameter ID under which a plugin lane automates the slot's own bypass switch instead of a parameter.
// A stepped lane: 1 bypasses the plugin, 0 lets it play.
inline constexpr const char* bypassParameterId = "alien:bypass";
inline bool isBypass(const ParameterTarget& t) noexcept { return t.parameterId == bypassParameterId; }
// P0 WS-5: what the person is doing to a loaded plugin's parameter, as the host heard it, for recording its lane.
// `current` is the parameter's value now (which a playing lane moves too); `edited` is the last value the person set
// from the plugin's own window, `moves` counts those changes, and `held` is true while they hold the control (between
// the plugin's change-gesture begin and end). Only changes made inside a gesture count, so the host's own settings,
// a loaded preset and the lane's playback never do.
struct ParameterTouch {
    float current{};
    float edited{};
    std::uint64_t moves{};
    bool held{};
};
// Lanes of normalized (0 to 1) values: a plugin parameter's and a rack macro's. No allocation except put(), no
// locks, no calls into plugins or listeners.
namespace normalized {
inline bool validPoint(const Point& p) noexcept {
    return std::isfinite(p.value) && p.value >= 0 && p.value <= 1
        && validShape(p);
}
inline bool validPoints(const std::vector<Point>& points, std::int64_t length) noexcept {
    if (length < 0 || points.size() > maxPoints) return false;
    std::int64_t previous = -1;
    for (const auto& p : points) {
        if (p.tick < 0 || p.tick > length || p.tick <= previous || !validPoint(p)) return false;
        previous = p.tick;
    }
    return true;
}
inline bool put(std::vector<Point>& points, Point point) {
    if (point.tick < 0 || !validPoint(point)) return false;
    auto at = std::lower_bound(points.begin(), points.end(), point.tick,
        [](const Point& p, std::int64_t tick) { return p.tick < tick; });
    if (at != points.end() && at->tick == point.tick) {
        if (*at == point) return false;
        *at = point; return true;
    }
    if (points.size() >= maxPoints) return false;
    points.insert(at, point); return true;
}
inline float valueAt(const std::vector<Point>& points, bool enabled, double tick, float manual, bool stepped = false) noexcept {
    if (!enabled || points.empty() || !std::isfinite(tick) || tick < 0) return manual;
    const auto right = std::upper_bound(points.begin(), points.end(), tick,
        [](double at, const Point& p) { return at < static_cast<double>(p.tick); });
    if (right == points.begin()) return right->value;
    const auto& left = *(right - 1);
    if (right == points.end() || left.curve == Curve::hold || stepped) return left.value;
    const auto f = (tick - static_cast<double>(left.tick)) / static_cast<double>(right->tick - left.tick);
    return static_cast<float>(interpolate(left.value, right->value, f, left.curve, left.handle1, left.handle2));
}
} // namespace normalized
struct ParameterLane {
    ParameterTarget target;
    bool enabled{true};
    std::vector<Point> points;
    WriteMode mode{WriteMode::read};   // P0 WS-5
    bool operator==(const ParameterLane&) const = default;
    bool valid(std::int64_t length) const noexcept {
        return target.valid() && validMode(mode) && normalized::validPoints(points, length)
            && (!isBypass(target) || std::all_of(points.begin(), points.end(), [](const Point& p) { return p.value == 0.0f || p.value == 1.0f; }));
    }
    bool put(Point point) { return (!isBypass(target) || point.value == 0.0f || point.value == 1.0f) && normalized::put(points, point); }
    float valueAt(double tick, float manual) const noexcept { return normalized::valueAt(points, enabled, tick, manual, isBypass(target)); }
};
// A rack macro's lane (RACK-01 part 2, T2-02, format 41): the macro's value over the Song, 0 to 1. The rack is named
// by its universal track identity (TrackRegistry), which follows a track when it moves and is never given to another
// track, so a lane whose rack is deleted keeps its points and moves nothing.
inline constexpr int macrosPerRack = 8;
struct MacroLane {
    std::uint64_t track{};   // the rack's TrackId
    int macro{-1};           // 0 to 7
    bool enabled{true};
    std::vector<Point> points;
    WriteMode mode{WriteMode::read};   // P0 WS-5
    bool operator==(const MacroLane&) const = default;
    bool valid(std::int64_t length) const noexcept {
        return track != 0 && macro >= 0 && macro < macrosPerRack && validMode(mode) && normalized::validPoints(points, length);
    }
    bool put(Point point) { return normalized::put(points, point); }
    float valueAt(double tick, float manual) const noexcept { return normalized::valueAt(points, enabled, tick, manual); }
};
// A MIDI FX device's parameter over the Song (PARITY-09): the value 0 to 1 spans the parameter's range. The device is
// named by the id its chain gave it, so the lane follows it when the chain is reordered; a lane whose device is
// removed is dropped with it. `track` is the Session track's index, kept right when tracks are deleted or swapped.
// midifx::paramCount (MidiFx.h), which SessionProject.cpp checks stays equal.
inline constexpr int midiFxParamsPerDevice = 4;
struct MidiFxLane {
    int track{-1};
    std::uint16_t device{};
    int param{-1};
    bool enabled{true};
    std::vector<Point> points;
    WriteMode mode{WriteMode::read};
    bool operator==(const MidiFxLane&) const = default;
    bool valid(int tracks, std::int64_t length) const noexcept {
        return track >= 0 && track < tracks && device != 0 && param >= 0 && param < midiFxParamsPerDevice && validMode(mode)
            && normalized::validPoints(points, length);
    }
    bool put(Point point) { return normalized::put(points, point); }
    float valueAt(double tick, float manual) const noexcept { return normalized::valueAt(points, enabled, tick, manual); }
};
// PARITY-33 part 5: the master's volume and mute, and a return's or a group bus's volume, pan or mute, over the Song. These strips
// are not Session tracks, so they have lanes of their own: `stage` names the strip, `index` the return slot or bus (0 for the
// master). The values are the strip's own: volume 0 to 2 (the master 0 to 4, the same limit as its fader), pan -1 to 1, mute 0 or 1.
// A lane of a return or bus that is gone keeps its points and moves nothing.
// A Channel Rack channel's volume (0 to 1), pan and mute are lanes of the same kind (stage `channel`). Channel rows move and are
// removed, so such a lane names its channel by track identity (MixLane::channel) and `index` stays 0.
enum class MixStage : int { master = 0, returnTrack = 1, bus = 2, channel = 3 };
inline constexpr float maxMasterVolume = 4.0f;   // TrackMixer.h's maxMasterGain, which the engine checks stays equal
inline constexpr int maxChannelStrips = 64;      // rack::maxChannels, which the engine checks stays equal
inline int mixStrips(MixStage stage) noexcept {
    return stage == MixStage::master || stage == MixStage::channel ? 1 : stage == MixStage::returnTrack ? maxReturns : maxBuses;
}
inline bool validMixTarget(MixStage stage, int index, Parameter parameter) noexcept {
    const bool known = stage == MixStage::master || stage == MixStage::returnTrack || stage == MixStage::bus || stage == MixStage::channel;
    if (!known || index < 0 || index >= mixStrips(stage)) return false;
    return parameter == Parameter::volume || parameter == Parameter::mute || (parameter == Parameter::pan && stage != MixStage::master);
}
inline float mixMinimum(Parameter parameter) noexcept { return parameter == Parameter::pan ? -1.0f : 0.0f; }
inline float mixMaximum(MixStage stage, Parameter parameter) noexcept {
    return parameter != Parameter::volume ? 1.0f : stage == MixStage::master ? maxMasterVolume : stage == MixStage::channel ? 1.0f : 2.0f;
}
// The bit a mixer lane has in the mask of lanes being written (AutomationWriter::mixWriting): the master's volume 0, then each
// return's volume and pan, then each bus's, then the mutes (master, returns, buses). Channels have masks of their own.
inline int mixSlot(MixStage stage, int index, Parameter parameter) noexcept {
    if (parameter == Parameter::mute) {
        const int base = 1 + 2 * maxReturns + 2 * maxBuses;
        return base + (stage == MixStage::master ? 0 : stage == MixStage::returnTrack ? 1 + index : 1 + maxReturns + index);
    }
    const int base = stage == MixStage::master ? 0 : stage == MixStage::returnTrack ? 1 : 1 + 2 * maxReturns;
    return base + (stage == MixStage::master ? 0 : 2 * index + (parameter == Parameter::pan ? 1 : 0));
}
static_assert(2 + 3 * maxReturns + 3 * maxBuses <= 64, "the strips' lanes are a 64-bit mask");
// The index of a channel lane's parameter among a channel's three (volume, pan, mute), for the engine's write masks.
inline constexpr int channelParameters = 3;
inline int channelParameter(Parameter p) noexcept { return p == Parameter::pan ? 1 : p == Parameter::mute ? 2 : 0; }
struct MixLane {
    MixStage stage{MixStage::master};
    int index{0};
    Parameter parameter{Parameter::volume};
    bool enabled{true};
    std::vector<Point> points;
    WriteMode mode{WriteMode::read};
    std::uint64_t channel{};   // a channel lane's channel, by TrackId; 0 for the other strips
    bool operator==(const MixLane&) const = default;
    bool validValue(float value) const noexcept {
        return std::isfinite(value) && value >= mixMinimum(parameter) && value <= mixMaximum(stage, parameter)
            && (!stepped(parameter) || value == 0.0f || value == 1.0f);
    }
    bool valid(std::int64_t length) const noexcept {
        if (!validMixTarget(stage, index, parameter) || (stage == MixStage::channel) != (channel != 0)
            || !validMode(mode) || points.size() > maxPoints || length < 0) return false;
        std::int64_t previous = -1;
        for (const auto& p : points) {
            if (p.tick < 0 || p.tick > length || p.tick <= previous || !validValue(p.value) || !validShape(p)) return false;
            previous = p.tick;
        }
        return true;
    }
    bool put(Point point) {
        if (point.tick < 0 || !validValue(point.value) || !validShape(point)) return false;
        auto at = std::lower_bound(points.begin(), points.end(), point.tick, [](const Point& p, std::int64_t tick) { return p.tick < tick; });
        if (at != points.end() && at->tick == point.tick) {
            if (*at == point) return false;
            *at = point; return true;
        }
        if (points.size() >= maxPoints) return false;
        points.insert(at, point); return true;
    }
    float valueAt(double tick, float manual) const noexcept { return normalized::valueAt(points, enabled, tick, manual, stepped(parameter)); }
};
// What the audio thread plays for one channel lane: the lane, and the row its channel is on now (the message thread
// resolves it when it publishes the Song, as for macro lanes).
struct ChannelPlayback {
    int slot{-1};
    MixLane lane;
    bool operator==(const ChannelPlayback&) const = default;
};
// What the audio thread plays for one macro lane: its points, and the parameters the macro moves with their ranges,
// copied from the rack when the Song is published, so a changed mapping is published like a changed lane.
struct MacroPlayback {
    struct Target {
        ParameterTarget parameter;
        float from{0}, to{1};
        bool operator==(const Target&) const = default;
        float valueAt(float macro) const noexcept { return from + std::clamp(macro, 0.0f, 1.0f) * (to - from); }
    };
    MacroLane lane;
    std::vector<Target> targets;
    bool operator==(const MacroPlayback&) const = default;
};
// What the audio thread plays for one macro that has its LFO or envelope follower on (PARITY-34): the knob's value when the Song was
// published, the LFO, and the parameters the macro moves. `track` and `macro` name the macro like a lane does, so a
// Song lane that plays the same macro takes it over while it plays.
struct MacroLfoPlayback {
    std::uint64_t track{};
    int macro{-1};
    float base{};
    MacroLfo lfo;
    MacroFollower follower;   // PARITY-34 part 2
    int source{-1};           // the Session track the follower listens to now, or -1 when it is gone
    MacroEnvelope envelope;   // REQ-29
    int envelopeSource{-1};   // the Session track whose notes start the envelope, or -1 when it is gone
    MacroShaper shaper;       // PARITY-34, format 153
    MacroFormula formula;     // PARITY-34, format 153
    MacroFormula::Program formulaProgram;   // the formula, compiled off the audio thread
    std::vector<MacroPlayback::Target> targets;
    bool operator==(const MacroLfoPlayback&) const = default;
};
// A binding's slot: -1 for an instrument, 0 to 7 for an FX slot, 8 to 10 for a track's instrument layers
// (PluginRuntime::layerSlotBase), 11 to 22 for the layers' own FX (layerEffectSlotBase), 23 to 46 for FX slots 9 to 32
// (PluginRuntime::extraEffectSlotBase; format 103). The first eight keep their numbers so older bindings still point at
// the same plugin. Anything else binds nothing.
inline constexpr int maxBoundSlot = 47;
// Rebuilt off the audio thread. Own IDs so snapshots survive metadata reloads.
struct ParameterBinding {
    std::uint64_t instance{};
    std::string parameterId;
    int rack{-1}, slot{-1}, parameter{-1};
};
// The audio thread finds a lane's parameter by binary search, so bindings are kept sorted by instance, then ID.
inline bool bindingBefore(const ParameterBinding& b, const ParameterTarget& t) noexcept {
    return b.instance != t.instance ? b.instance < t.instance : std::string_view(b.parameterId) < std::string_view(t.parameterId);
}
inline void sortBindings(std::vector<ParameterBinding>& bindings) {
    std::sort(bindings.begin(), bindings.end(), [](const ParameterBinding& a, const ParameterBinding& b) {
        return a.instance != b.instance ? a.instance < b.instance : a.parameterId < b.parameterId;
    });
}
// Audio thread: the one binding for target in sorted bindings, or nullptr (none, or an ambiguous ID).
// No allocation.
inline const ParameterBinding* findSorted(const ParameterTarget& target, const std::vector<ParameterBinding>& sorted) noexcept {
    if (!target.valid()) return nullptr;
    const auto at = std::lower_bound(sorted.begin(), sorted.end(), target, bindingBefore);
    if (at == sorted.end() || at->instance != target.instance || at->parameterId != target.parameterId) return nullptr;
    const auto next = at + 1;
    if (next != sorted.end() && next->instance == target.instance && next->parameterId == target.parameterId) return nullptr;
    if (at->rack < 0 || at->slot < -1 || at->slot >= maxBoundSlot || at->parameter < 0) return nullptr;
    return &*at;
}
inline const ParameterBinding* resolve(const ParameterTarget& target,
    const std::vector<ParameterBinding>& bindings) noexcept {
    if (!target.valid()) return nullptr;
    const ParameterBinding* result = nullptr;
    for (const auto& b : bindings) {
        if (b.instance != target.instance || b.parameterId != target.parameterId) continue;
        if (result != nullptr || b.rack < 0 || b.slot < -1 || b.slot >= maxBoundSlot || b.parameter < 0) return nullptr;
        result = &b;
    }
    return result;
}
} // namespace alien::automation

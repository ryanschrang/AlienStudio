#pragma once
#include "ProjectDocument.h"
#include "SidechainCommands.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

// Pure document edits for the Song's automation lanes: a track's volume, pan or send lane, a plugin parameter's
// lane, or a rack macro's lane. The controller and command Preview share them, so what Preview predicts is what the
// live edit does. Adding the first point of a lane makes the lane; removing its last point keeps the lane, empty.
namespace alien::automation_edit {
// Which lane: a rack macro's when `macro` is 0 or more (macro `macro` of the rack that `stage` and `rack` name, as
// for the macro commands), a plugin parameter's when `plugin` names one (its instance is not 0), otherwise track
// `track`'s `parameter` lane.
struct LaneRef {
    int track{-1};
    automation::Parameter parameter{automation::Parameter::volume};
    automation::ParameterTarget plugin;
    RackStage stage{RackStage::track};
    int rack{-1}, macro{-1};
    // A MIDI FX device's parameter (PARITY-09) when `fxDevice` is not 0: parameter `fxParam` of the device that id
    // names in track `track`'s chain. Its value is 0 to 1 across the parameter's range.
    int fxDevice{0}, fxParam{-1};
    // The master's volume, or a return's or group bus's volume or pan (PARITY-33 part 5) when `mixStage` is 0 or more: a
    // MixStage (0 master, 1 return, 2 bus, 3 Channel Rack channel), strip `mixIndex` (the return slot, bus or channel row; 0 for
    // the master) and `parameter` (volume, pan or mute).
    int mixStage{-1}, mixIndex{0};
    bool isPlugin() const noexcept { return plugin.instance != 0; }
    bool isMacro() const noexcept { return macro >= 0; }
    bool isMidiFx() const noexcept { return fxDevice != 0; }
    bool isMix() const noexcept { return mixStage >= 0; }
    bool operator==(const LaneRef&) const = default;
};
inline LaneRef macroLaneRef(RackStage stage, int rack, int macro) { LaneRef r; r.stage = stage; r.rack = rack; r.macro = macro; return r; }
inline TrackRole roleOf(RackStage stage) noexcept {
    if (stage == RackStage::channel) return TrackRole::rack;
    return stage == RackStage::master ? TrackRole::master : stage == RackStage::returnTrack ? TrackRole::returnTrack
         : stage == RackStage::bus ? TrackRole::bus : TrackRole::session;
}
// PARITY-34 part 5: where a follower's source sits in the engine's list of levels: a Session track's slot, then
// maxSessionTracks + a return's slot, then the master last. -1 when the source is gone.
inline int followedSlot(const ProjectDocument& d, std::uint64_t source) {
    const TrackId id{source};
    if (const int session = d.trackSlot(id, TrackRole::session); session >= 0) return session;
    if (const int ret = d.trackSlot(id, TrackRole::returnTrack); ret >= 0 && ret < maxReturns) return maxSessionTracks + ret;
    if (d.trackSlot(id, TrackRole::master) == 0) return maxSessionTracks + maxReturns;
    return -1;
}
// The universal track identity of a macro lane's rack, or 0 when there is no such rack.
inline std::uint64_t macroTrack(const ProjectDocument& d, const LaneRef& r) {
    if (sidechain_edit::rackOf(d, r.stage, r.rack) == nullptr) return 0;
    return d.trackId(roleOf(r.stage), r.rack).value;
}

enum class Kind { setRead, addPoint, movePoint, removePoint, setMode, writeRange };
struct Edit {
    Kind kind{Kind::setRead};
    LaneRef lane;
    bool enabled{};            // setRead
    std::int64_t from{};       // movePoint, removePoint: the tick of the point it acts on
    automation::Point point;   // addPoint, movePoint: the point as it ends up
    automation::WriteMode mode{};   // setMode
    // writeRange (P0 WS-5, recorded automation): the points from tick `from` to tick `to`, both included, become
    // `written`, in tick order, each inside that range. What the lane held there is replaced; the rest is kept.
    std::int64_t to{};
    std::shared_ptr<const std::vector<automation::Point>> written;
};
inline std::size_t writtenCount(const Edit& e) noexcept { return e.written != nullptr ? e.written->size() : 0; }

inline constexpr std::array<const char*, automation::parametersPerTrack> parameterNames{
    "volume", "pan", "sendA", "sendB", "sendC", "sendD", "sendE", "sendF", "sendG", "sendH",
    "synthCutoff", "synthResonance", "synthFilterEnv", "synthDrive", "synthCrush", "synthChorus", "mute"};
inline const char* parameterName(automation::Parameter p) noexcept {
    return automation::validParameter(p) ? parameterNames[static_cast<std::size_t>(p)] : "";
}
inline std::optional<automation::Parameter> parameterNamed(const juce::String& name) {
    for (std::size_t i = 0; i < parameterNames.size(); ++i)
        if (name == parameterNames[i]) return static_cast<automation::Parameter>(i);
    return std::nullopt;
}

inline const automation::Lane* trackLane(const timeline::Timeline& song, const LaneRef& r) {
    for (const auto& lane : song.automationLanes) if (lane.track == r.track && lane.parameter == r.parameter) return &lane;
    return nullptr;
}
inline const automation::ParameterLane* pluginLane(const timeline::Timeline& song, const LaneRef& r) {
    for (const auto& lane : song.parameterLanes) if (lane.target == r.plugin) return &lane;
    return nullptr;
}
inline const automation::MidiFxLane* midiFxLane(const timeline::Timeline& song, const LaneRef& r) {
    for (const auto& lane : song.midiFxLanes)
        if (lane.track == r.track && lane.device == r.fxDevice && lane.param == r.fxParam) return &lane;
    return nullptr;
}
// Whether `lane` is the one `r` names. A channel lane is found by its channel's identity, wherever its row is now.
inline bool isMixLane(const ProjectDocument& d, const automation::MixLane& lane, const LaneRef& r) {
    if (static_cast<int>(lane.stage) != r.mixStage || lane.parameter != r.parameter) return false;
    if (lane.stage != automation::MixStage::channel) return lane.index == r.mixIndex;
    return d.channelRack.validChannel(r.mixIndex) && lane.channel == d.trackId(TrackRole::rack, r.mixIndex).value;
}
inline const automation::MixLane* mixLane(const ProjectDocument& d, const LaneRef& r) {
    for (const auto& lane : d.timeline.mixLanes) if (isMixLane(d, lane, r)) return &lane;
    return nullptr;
}
inline const automation::MacroLane* macroLane(const ProjectDocument& d, const LaneRef& r) {
    const auto track = macroTrack(d, r);
    if (track == 0) return nullptr;
    for (const auto& lane : d.timeline.macroLanes) if (lane.track == track && lane.macro == r.macro) return &lane;
    return nullptr;
}
inline bool laneExists(const ProjectDocument& d, const LaneRef& r) {
    if (r.isMix()) return mixLane(d, r) != nullptr;
    if (r.isMidiFx()) return midiFxLane(d.timeline, r) != nullptr;
    return r.isMacro() ? macroLane(d, r) != nullptr : r.isPlugin() ? pluginLane(d.timeline, r) != nullptr : trackLane(d.timeline, r) != nullptr;
}
// The points of the lane, or none when it does not exist yet.
inline const std::vector<automation::Point>* pointsOf(const ProjectDocument& d, const LaneRef& r) {
    if (r.isMix()) { const auto* lane = mixLane(d, r); return lane != nullptr ? &lane->points : nullptr; }
    if (r.isMidiFx()) { const auto* lane = midiFxLane(d.timeline, r); return lane != nullptr ? &lane->points : nullptr; }
    if (r.isMacro()) { const auto* lane = macroLane(d, r); return lane != nullptr ? &lane->points : nullptr; }
    if (r.isPlugin()) { const auto* lane = pluginLane(d.timeline, r); return lane != nullptr ? &lane->points : nullptr; }
    const auto* lane = trackLane(d.timeline, r); return lane != nullptr ? &lane->points : nullptr;
}
// Whether the lane plays (its read switch), or nullopt when it does not exist yet.
inline std::optional<bool> laneEnabled(const ProjectDocument& d, const LaneRef& r) {
    if (r.isMix()) { const auto* lane = mixLane(d, r); return lane != nullptr ? std::optional<bool>(lane->enabled) : std::nullopt; }
    if (r.isMidiFx()) { const auto* lane = midiFxLane(d.timeline, r); return lane != nullptr ? std::optional<bool>(lane->enabled) : std::nullopt; }
    if (r.isMacro()) { const auto* lane = macroLane(d, r); return lane != nullptr ? std::optional<bool>(lane->enabled) : std::nullopt; }
    if (r.isPlugin()) { const auto* lane = pluginLane(d.timeline, r); return lane != nullptr ? std::optional<bool>(lane->enabled) : std::nullopt; }
    const auto* lane = trackLane(d.timeline, r); return lane != nullptr ? std::optional<bool>(lane->enabled) : std::nullopt;
}
// The lane's write mode; a lane that does not exist yet reads.
inline automation::WriteMode laneMode(const ProjectDocument& d, const LaneRef& r) {
    if (r.isMix()) { const auto* lane = mixLane(d, r); return lane != nullptr ? lane->mode : automation::WriteMode::read; }
    if (r.isMidiFx()) { const auto* lane = midiFxLane(d.timeline, r); return lane != nullptr ? lane->mode : automation::WriteMode::read; }
    if (r.isMacro()) { const auto* lane = macroLane(d, r); return lane != nullptr ? lane->mode : automation::WriteMode::read; }
    if (r.isPlugin()) { const auto* lane = pluginLane(d.timeline, r); return lane != nullptr ? lane->mode : automation::WriteMode::read; }
    const auto* lane = trackLane(d.timeline, r); return lane != nullptr ? lane->mode : automation::WriteMode::read;
}
inline const automation::Point* pointAt(const ProjectDocument& d, const LaneRef& r, std::int64_t tick) {
    if (const auto* points = pointsOf(d, r))
        for (const auto& p : *points) if (p.tick == tick) return &p;
    return nullptr;
}

// True when the edit would leave the document as it is. Only meaningful for an edit with valid arguments.
inline bool changesNothing(const ProjectDocument& d, const Edit& e) {
    switch (e.kind) {
    case Kind::setRead: { const auto enabled = laneEnabled(d, e.lane); return enabled.has_value() && *enabled == e.enabled; }
    case Kind::addPoint: { const auto* p = pointAt(d, e.lane, e.point.tick); return p != nullptr && *p == e.point; }
    case Kind::movePoint: { const auto* p = pointAt(d, e.lane, e.from); return p != nullptr && e.from == e.point.tick && *p == e.point; }
    case Kind::removePoint: break;
    case Kind::setMode: return laneMode(d, e.lane) == e.mode;   // reading a lane that is not there yet makes none
    case Kind::writeRange: {
        const auto* points = pointsOf(d, e.lane);
        if (points == nullptr) return writtenCount(e) == 0;   // writing nothing where there is no lane makes none
        std::vector<automation::Point> held;
        for (const auto& p : *points) if (p.tick >= e.from && p.tick <= e.to) held.push_back(p);
        return e.written != nullptr && held == *e.written;
    }
    }
    return false;
}

inline juce::String laneRefusal(const ProjectDocument& d, const LaneRef& r) {
    if (r.isMix()) {
        if (r.isMidiFx() || r.isMacro() || r.isPlugin()) return "A lane is a mixer strip's, a MIDI effect's, a macro's or a plugin parameter's, not more than one.";
        const auto stage = static_cast<automation::MixStage>(r.mixStage);
        if (r.mixStage == static_cast<int>(automation::MixStage::channel)) {
            if (!automation::validMixTarget(stage, 0, r.parameter)) return "A Channel Rack lane is a volume, a pan or a mute.";
            if (!d.channelRack.validChannel(r.mixIndex)) return "There is no channel " + juce::String(r.mixIndex + 1) + " in the Channel Rack.";
            if (d.trackId(TrackRole::rack, r.mixIndex).value == 0) return "The project cannot resolve that channel's track identity.";
            return {};
        }
        if (r.mixStage > 3 || !automation::validMixTarget(stage, r.mixIndex, r.parameter))
            return r.mixStage > 3 ? juce::String("A mixer lane is the master's, a return's, a bus's or a channel's.")
                 : stage == automation::MixStage::master && r.parameter == automation::Parameter::pan ? juce::String("The master has volume and mute lanes only.")
                 : r.parameter != automation::Parameter::volume && r.parameter != automation::Parameter::pan && r.parameter != automation::Parameter::mute
                     ? juce::String("A mixer lane is a volume, a pan or a mute.")
                 : "There is no " + juce::String(stage == automation::MixStage::returnTrack ? "return " : "bus ") + juce::String(r.mixIndex + 1) + " slot.";
        if (stage == automation::MixStage::returnTrack && !d.returns[static_cast<std::size_t>(r.mixIndex)].used)
            return "Return " + juce::String::charToString(static_cast<juce::juce_wchar>('A' + r.mixIndex)) + " does not exist.";
        if (stage == automation::MixStage::bus && !d.buses[static_cast<std::size_t>(r.mixIndex)].used)
            return "Bus " + juce::String(r.mixIndex + 1) + " does not exist.";
        return {};
    }
    if (r.isMidiFx()) {
        if (r.isMacro() || r.isPlugin()) return "A lane is a MIDI effect's, a macro's or a plugin parameter's, not more than one.";
        if (r.track < 0 || r.track >= d.trackCount()) return "There is no track " + juce::String(r.track) + ".";
        const auto& chain = d.tracks[static_cast<std::size_t>(r.track)].settings.midiFx;
        const int index = r.fxDevice > 0 && r.fxDevice <= 65535 ? chain.indexOfId(static_cast<std::uint16_t>(r.fxDevice)) : -1;
        if (index < 0) return "Track " + juce::String(r.track + 1) + "'s MIDI effects have no effect with id " + juce::String(r.fxDevice) + ".";
        const auto& kind = midifx::info(chain.devices[static_cast<std::size_t>(index)].kind);
        if (r.fxParam < 0 || r.fxParam >= kind.params)
            return juce::String(kind.title) + " has parameters 0 to " + juce::String(kind.params - 1) + ".";
        return {};
    }
    if (r.isMacro()) {
        if (r.isPlugin()) return "A lane is a macro's or a plugin parameter's, not both.";
        if (r.macro >= automation::macrosPerRack) return "Macros are numbered 0 to " + juce::String(automation::macrosPerRack - 1) + ".";
        if (sidechain_edit::rackOf(d, r.stage, r.rack) == nullptr) return "There is no plugin rack " + juce::String(r.rack) + " of that kind.";
        if (macroTrack(d, r) == 0) return "The project cannot resolve that rack's track identity.";
        return {};
    }
    if (r.isPlugin()) return r.plugin.valid() ? juce::String{} : juce::String("A plugin lane needs a plugin instance and a parameter id.");
    if (r.track < 0 || r.track >= d.trackCount()) return "There is no track " + juce::String(r.track) + ".";
    if (!automation::validParameter(r.parameter)) return "That is not a track automation parameter.";
    if (const int send = automation::sendIndex(r.parameter); send >= 0 && !d.returns[static_cast<std::size_t>(send)].used)
        return "Send " + juce::String::charToString(static_cast<juce::juce_wchar>('A' + send)) + " automation needs return "
            + juce::String::charToString(static_cast<juce::juce_wchar>('A' + send)) + ".";
    return {};
}

inline juce::String refusal(const ProjectDocument& d, const Edit& e) {
    if (const auto why = laneRefusal(d, e.lane); why.isNotEmpty()) return why;
    const auto& song = d.timeline;
    const bool exists = laneExists(d, e.lane);
    if (e.kind == Kind::setRead) return exists ? juce::String{} : juce::String("That lane has no automation yet.");
    if (e.kind == Kind::setMode) {   // a lane may be armed before it has a point, so this can make the lane
        if (!automation::validMode(e.mode)) return "An automation mode is read, write, latch or touch.";
        if (!exists && e.mode != automation::WriteMode::read && e.lane.isPlugin() && song.parameterLanes.size() >= timeline::Timeline::maxParameterLanes)
            return "The song already has " + juce::String(static_cast<int>(timeline::Timeline::maxParameterLanes)) + " plugin automation lanes, the most it can hold.";
        if (!exists && e.mode != automation::WriteMode::read && e.lane.isMidiFx() && song.midiFxLanes.size() >= timeline::Timeline::maxMidiFxLanes)
            return "The song already has " + juce::String(static_cast<int>(timeline::Timeline::maxMidiFxLanes)) + " MIDI effect automation lanes, the most it can hold.";
        if (!exists && e.mode != automation::WriteMode::read && e.lane.isMacro() && song.macroLanes.size() >= timeline::Timeline::maxMacroLanes)
            return "The song already has " + juce::String(static_cast<int>(timeline::Timeline::maxMacroLanes)) + " macro automation lanes, the most it can hold.";
        return {};
    }
    const bool normalized = e.lane.isPlugin() || e.lane.isMacro() || e.lane.isMidiFx();
    const auto valueRefusal = [&](float value) -> juce::String {
        const bool bypass = e.lane.isPlugin() && automation::isBypass(e.lane.plugin);
        if ((bypass || (!e.lane.isPlugin() && !e.lane.isMacro() && !e.lane.isMidiFx() && automation::stepped(e.lane.parameter)))
            && value != 0.0f && value != 1.0f) return juce::String("A ") + (bypass ? "bypass" : "mute") + " automation value is 0 or 1.";
        if (e.lane.isMix()) {
            const auto stage = static_cast<automation::MixStage>(e.lane.mixStage);
            if (std::isfinite(value) && value >= automation::mixMinimum(e.lane.parameter) && value <= automation::mixMaximum(stage, e.lane.parameter)) return {};
            return "A mixer " + juce::String(parameterName(e.lane.parameter)) + " automation value must be from " + juce::String(automation::mixMinimum(e.lane.parameter), 1)
                + " to " + juce::String(automation::mixMaximum(stage, e.lane.parameter), 1) + ".";
        }
        if (normalized ? std::isfinite(value) && value >= 0.0f && value <= 1.0f : automation::validValue(e.lane.parameter, value)) return {};
        if (e.lane.isMacro()) return "A macro automation value must be from 0 to 1.";
        if (e.lane.isMidiFx()) return "A MIDI effect automation value must be from 0 to 1.";
        if (e.lane.isPlugin()) return "A plugin automation value must be from 0 to 1.";
        return "A " + juce::String(parameterName(e.lane.parameter)) + " automation value must be from "
            + juce::String(automation::minimum(e.lane.parameter), 1) + " to " + juce::String(automation::maximum(e.lane.parameter), 1) + ".";
    };
    const auto shapeRefusal = [](const automation::Point& p) -> juce::String {
        if (!automation::validCurve(p.curve)) return "An automation point's curve is linear (0), hold (1), exponential (2) or bezier (3).";
        if (!automation::validShape(p)) return p.curve == automation::Curve::bezier ? "A bezier point's handles must each be from 0 to 1."
                                                                                    : "Only a bezier point has handles.";
        return {};
    };
    const auto laneRoomRefusal = [&]() -> juce::String {
        if (!exists && e.lane.isPlugin() && song.parameterLanes.size() >= timeline::Timeline::maxParameterLanes)
            return "The song already has " + juce::String(static_cast<int>(timeline::Timeline::maxParameterLanes)) + " plugin automation lanes, the most it can hold.";
        if (!exists && e.lane.isMacro() && song.macroLanes.size() >= timeline::Timeline::maxMacroLanes)
            return "The song already has " + juce::String(static_cast<int>(timeline::Timeline::maxMacroLanes)) + " macro automation lanes, the most it can hold.";
        if (!exists && e.lane.isMidiFx() && song.midiFxLanes.size() >= timeline::Timeline::maxMidiFxLanes)
            return "The song already has " + juce::String(static_cast<int>(timeline::Timeline::maxMidiFxLanes)) + " MIDI effect automation lanes, the most it can hold.";
        return {};
    };
    if (e.kind == Kind::writeRange) {
        if (e.from < 0 || e.to < e.from || e.to > song.length()) return "Recorded automation must be inside the song.";
        if (e.written == nullptr) return "Recorded automation needs its points.";
        std::int64_t last = e.from - 1;
        for (const auto& p : *e.written) {
            if (p.tick < e.from || p.tick > e.to) return "Each recorded point must be inside the recorded range.";
            if (p.tick <= last) return "Recorded points must be in tick order, one per tick.";
            last = p.tick;
            if (const auto why = shapeRefusal(p); why.isNotEmpty()) return why;
            if (const auto why = valueRefusal(p.value); why.isNotEmpty()) return why;
        }
        std::size_t kept = 0;
        if (const auto* points = pointsOf(d, e.lane))
            for (const auto& p : *points) if (p.tick < e.from || p.tick > e.to) ++kept;
        if (kept + e.written->size() > automation::maxPoints)
            return "A lane holds at most " + juce::String(static_cast<int>(automation::maxPoints)) + " automation points.";
        return laneRoomRefusal();
    }
    if (e.kind == Kind::movePoint || e.kind == Kind::removePoint) {
        if (pointAt(d, e.lane, e.from) == nullptr) return "There is no automation point at tick " + juce::String(e.from) + " on that lane.";
        if (e.kind == Kind::removePoint) return {};
    }
    const auto& p = e.point;
    if (p.tick < 0 || p.tick > song.length()) return "An automation point must be inside the song.";
    if (const auto why = shapeRefusal(p); why.isNotEmpty()) return why;
    if (const auto why = valueRefusal(p.value); why.isNotEmpty()) return why;
    // A point at a tick that already has one replaces it, so only a point at a new tick needs room.
    const auto* points = pointsOf(d, e.lane);
    const bool replaces = pointAt(d, e.lane, p.tick) != nullptr && !(e.kind == Kind::movePoint && p.tick == e.from);
    const std::size_t count = points != nullptr ? points->size() : 0;
    const std::size_t after = e.kind == Kind::movePoint ? count - (replaces ? 1 : 0) : count + (replaces ? 0 : 1);
    if (after > automation::maxPoints) return "A lane holds at most " + juce::String(static_cast<int>(automation::maxPoints)) + " automation points.";
    return laneRoomRefusal();
}

inline juce::String apply(ProjectDocument& d, const Edit& e) {
    if (const auto why = refusal(d, e); why.isNotEmpty()) return why;
    if (changesNothing(d, e)) return {};
    auto& song = d.timeline;
    const auto edit = [&](auto& lane) {
        switch (e.kind) {
        case Kind::setRead: lane.enabled = e.enabled; break;
        case Kind::addPoint: lane.put(e.point); break;
        case Kind::movePoint:
            std::erase_if(lane.points, [&](const automation::Point& p) { return p.tick == e.from; });
            lane.put(e.point);
            break;
        case Kind::removePoint: std::erase_if(lane.points, [&](const automation::Point& p) { return p.tick == e.from; }); break;
        case Kind::setMode: lane.mode = e.mode; break;
        case Kind::writeRange:
            std::erase_if(lane.points, [&](const automation::Point& p) { return p.tick >= e.from && p.tick <= e.to; });
            for (const auto& p : *e.written) lane.put(p);
            break;
        }
    };
    if (e.lane.isMix()) {
        for (auto& lane : song.mixLanes) if (isMixLane(d, lane, e.lane)) { edit(lane); return {}; }
        const auto stage = static_cast<automation::MixStage>(e.lane.mixStage);
        const bool channel = stage == automation::MixStage::channel;
        song.mixLanes.push_back({stage, channel ? 0 : e.lane.mixIndex, e.lane.parameter, true, {}});
        if (channel) song.mixLanes.back().channel = d.trackId(TrackRole::rack, e.lane.mixIndex).value;
        edit(song.mixLanes.back());
        return {};
    }
    if (e.lane.isMidiFx()) {
        for (auto& lane : song.midiFxLanes)
            if (lane.track == e.lane.track && lane.device == e.lane.fxDevice && lane.param == e.lane.fxParam) { edit(lane); return {}; }
        song.midiFxLanes.push_back({e.lane.track, static_cast<std::uint16_t>(e.lane.fxDevice), e.lane.fxParam, true, {}});
        edit(song.midiFxLanes.back());
        return {};
    }
    if (e.lane.isMacro()) {
        const auto track = macroTrack(d, e.lane);
        for (auto& lane : song.macroLanes) if (lane.track == track && lane.macro == e.lane.macro) { edit(lane); return {}; }
        song.macroLanes.push_back({track, e.lane.macro, true, {}});
        edit(song.macroLanes.back());
        return {};
    }
    if (e.lane.isPlugin()) {
        for (auto& lane : song.parameterLanes) if (lane.target == e.lane.plugin) { edit(lane); return {}; }
        song.parameterLanes.push_back({e.lane.plugin, true, {}});
        edit(song.parameterLanes.back());
        return {};
    }
    for (auto& lane : song.automationLanes) if (lane.track == e.lane.track && lane.parameter == e.lane.parameter) { edit(lane); return {}; }
    song.automationLanes.push_back({e.lane.track, e.lane.parameter, true, {}});
    edit(song.automationLanes.back());
    return {};
}
// The lane reference of a macro lane named by its rack's track identity, or nullopt when that rack is gone.
inline std::optional<LaneRef> macroLaneOf(const ProjectDocument& d, std::uint64_t track, int macro) {
    if (macro < 0 || macro >= rackMacroCount) return std::nullopt;
    const auto binding = d.trackRegistry.resolve(TrackId{track});
    if (!binding || binding->role == TrackRole::rack) return std::nullopt;
    const auto stage = binding->role == TrackRole::master ? RackStage::master : binding->role == TrackRole::returnTrack ? RackStage::returnTrack
                     : binding->role == TrackRole::bus ? RackStage::bus : RackStage::track;
    const int slot = d.trackSlot(TrackId{track}, binding->role);
    if (sidechain_edit::rackOf(d, stage, slot) == nullptr) return std::nullopt;
    return macroLaneRef(stage, slot, macro);
}
// What the audio thread plays for the Song's channel lanes (ArrangementPlayback::channelLanes): each lane with points whose
// channel is still in the rack, with the row it is on now. Message thread.
inline std::vector<automation::ChannelPlayback> channelPlayback(const ProjectDocument& d) {
    std::vector<automation::ChannelPlayback> result;
    for (const auto& lane : d.timeline.mixLanes) {
        if (lane.stage != automation::MixStage::channel || lane.points.empty()) continue;
        if (const int slot = d.trackSlot(TrackId{lane.channel}, TrackRole::rack); slot >= 0) result.push_back({slot, lane});
    }
    return result;
}
// What the audio thread plays for the Song's macro lanes (ArrangementPlayback::macros): each lane with points whose
// rack exists, with the parameters its macro moves now. A lane whose rack was deleted, or whose macro moves nothing,
// is left out. Message thread.
inline std::vector<automation::MacroPlayback> macroPlayback(const ProjectDocument& d) {
    std::vector<automation::MacroPlayback> result;
    for (const auto& lane : d.timeline.macroLanes) {
        if (lane.points.empty()) continue;
        const auto ref = macroLaneOf(d, lane.track, lane.macro);
        if (!ref) continue;
        const auto* rack = sidechain_edit::rackOf(d, ref->stage, ref->rack);
        const auto& macro = rack->macros[static_cast<std::size_t>(lane.macro)];
        if (macro.targets.empty()) continue;
        automation::MacroPlayback playback{lane, {}};
        for (const auto& t : macro.targets) playback.targets.push_back({{t.instance, t.parameterId.toStdString()}, t.from, t.to});
        result.push_back(std::move(playback));
    }
    return result;
}
// What the audio thread plays for macros whose LFO is on (ArrangementPlayback::lfos): every rack's macros with the LFO
// on that move something. Message thread.
inline std::vector<automation::MacroLfoPlayback> macroLfoPlayback(const ProjectDocument& d) {
    std::vector<automation::MacroLfoPlayback> result;
    const auto collect = [&](RackStage stage, int index) {
        const auto* rack = sidechain_edit::macroRackOf(d, stage, index);
        if (rack == nullptr || !rack->macros.touched()) return;
        for (int m = 0; m < rackMacroCount; ++m) {
            const auto& macro = rack->macros[static_cast<std::size_t>(m)];
            if ((!macro.lfo.on && !macro.follower.on && !macro.envelope.on && !macro.shaper.on && !macro.formula.on) || macro.targets.empty()) continue;
            automation::MacroLfoPlayback playback;
            playback.track = d.trackId(roleOf(stage), index).value; playback.macro = m; playback.base = macro.value; playback.lfo = macro.lfo; playback.follower = macro.follower;
            if (macro.follower.on) playback.source = followedSlot(d, macro.follower.source);
            playback.envelope = macro.envelope;
            playback.shaper = macro.shaper; playback.formula = macro.formula;
            if (macro.formula.on) playback.formulaProgram = MacroFormula::compile(macro.formula.text);
            if (macro.envelope.on) playback.envelopeSource = d.trackSlot(TrackId{macro.envelope.source}, TrackRole::session);
            for (const auto& t : macro.targets) playback.targets.push_back({{t.instance, t.parameterId.toStdString()}, t.from, t.to});
            result.push_back(std::move(playback));
        }
    };
    for (int t = 0; t < d.trackCount(); ++t) collect(RackStage::track, t);
    for (int r = 0; r < maxReturns; ++r) collect(RackStage::returnTrack, r);
    for (int b = 0; b < maxBuses; ++b) collect(RackStage::bus, b);
    collect(RackStage::master, 0);
    for (int c = 0; c < d.channelRack.channelCount; ++c) collect(RackStage::channel, c);
    return result;
}
// A track's chain changed: lanes of devices it no longer has go with them. Shared by the controller and the command
// preview, so the preview predicts what the edit does.
inline void pruneMidiFxLanes(ProjectDocument& d, int track) {
    if (track < 0 || track >= d.trackCount()) return;
    const auto& chain = d.tracks[static_cast<std::size_t>(track)].settings.midiFx;
    std::erase_if(d.timeline.midiFxLanes, [&](const automation::MidiFxLane& lane) {
        if (lane.track != track) return false;
        const int index = chain.indexOfId(lane.device);
        return index < 0 || lane.param >= midifx::info(chain.devices[static_cast<std::size_t>(index)].kind).params;
    });
}
} // namespace alien::automation_edit

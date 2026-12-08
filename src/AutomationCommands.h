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
    bool isPlugin() const noexcept { return plugin.instance != 0; }
    bool isMacro() const noexcept { return macro >= 0; }
    bool operator==(const LaneRef&) const = default;
};
inline LaneRef macroLaneRef(RackStage stage, int rack, int macro) { LaneRef r; r.stage = stage; r.rack = rack; r.macro = macro; return r; }
inline TrackRole roleOf(RackStage stage) noexcept {
    return stage == RackStage::master ? TrackRole::master : stage == RackStage::returnTrack ? TrackRole::returnTrack
         : stage == RackStage::bus ? TrackRole::bus : TrackRole::session;
}
// The universal track identity of a macro lane's rack, or 0 when there is no such rack.
inline std::uint64_t macroTrack(const ProjectDocument& d, const LaneRef& r) {
    if (sidechain_edit::rackOf(d, r.stage, r.rack) == nullptr) return 0;
    return d.trackId(roleOf(r.stage), r.rack).value;
}

// A prepared take replaces the points in the inclusive tick range.
struct RecordedRange {
    std::int64_t fromTick{}, toTick{};
    std::vector<automation::Point> points;
};

enum class Kind { setRead, addPoint, movePoint, removePoint, setMode, writeRange };
struct Edit {
    Kind kind{Kind::setRead};
    LaneRef lane;
    bool enabled{};            // setRead
    std::int64_t from{};       // movePoint, removePoint: the tick of the point it acts on
    automation::Point point;   // addPoint, movePoint: the point as it ends up
    automation::WriteMode mode{};   // setMode
    std::shared_ptr<const RecordedRange> recorded;   // writeRange
};

inline constexpr std::array<const char*, automation::parametersPerTrack> parameterNames{
    "volume", "pan", "sendA", "sendB", "sendC", "sendD", "sendE", "sendF", "sendG", "sendH"};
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
inline const automation::MacroLane* macroLane(const ProjectDocument& d, const LaneRef& r) {
    const auto track = macroTrack(d, r);
    if (track == 0) return nullptr;
    for (const auto& lane : d.timeline.macroLanes) if (lane.track == track && lane.macro == r.macro) return &lane;
    return nullptr;
}
inline bool laneExists(const ProjectDocument& d, const LaneRef& r) {
    return r.isMacro() ? macroLane(d, r) != nullptr : r.isPlugin() ? pluginLane(d.timeline, r) != nullptr : trackLane(d.timeline, r) != nullptr;
}
// The points of the lane, or none when it does not exist yet.
inline const std::vector<automation::Point>* pointsOf(const ProjectDocument& d, const LaneRef& r) {
    if (r.isMacro()) { const auto* lane = macroLane(d, r); return lane != nullptr ? &lane->points : nullptr; }
    if (r.isPlugin()) { const auto* lane = pluginLane(d.timeline, r); return lane != nullptr ? &lane->points : nullptr; }
    const auto* lane = trackLane(d.timeline, r); return lane != nullptr ? &lane->points : nullptr;
}
// Whether the lane plays (its read switch), or nullopt when it does not exist yet.
inline std::optional<bool> laneEnabled(const ProjectDocument& d, const LaneRef& r) {
    if (r.isMacro()) { const auto* lane = macroLane(d, r); return lane != nullptr ? std::optional<bool>(lane->enabled) : std::nullopt; }
    if (r.isPlugin()) { const auto* lane = pluginLane(d.timeline, r); return lane != nullptr ? std::optional<bool>(lane->enabled) : std::nullopt; }
    const auto* lane = trackLane(d.timeline, r); return lane != nullptr ? std::optional<bool>(lane->enabled) : std::nullopt;
}
// The lane's write mode; a lane that does not exist yet reads.
inline automation::WriteMode laneMode(const ProjectDocument& d, const LaneRef& r) {
    if (r.isMacro()) { const auto* lane = macroLane(d, r); return lane != nullptr ? lane->mode : automation::WriteMode::read; }
    if (r.isPlugin()) { const auto* lane = pluginLane(d.timeline, r); return lane != nullptr ? lane->mode : automation::WriteMode::read; }
    const auto* lane = trackLane(d.timeline, r); return lane != nullptr ? lane->mode : automation::WriteMode::read;
}
inline const automation::Point* pointAt(const ProjectDocument& d, const LaneRef& r, std::int64_t tick) {
    if (const auto* points = pointsOf(d, r))
        for (const auto& p : *points) if (p.tick == tick) return &p;
    return nullptr;
}

inline auto recordedRange(const std::vector<automation::Point>& points, const RecordedRange& recording) {
    const auto first = std::lower_bound(points.begin(), points.end(), recording.fromTick,
        [](const auto& point, auto tick) { return point.tick < tick; });
    const auto last = std::upper_bound(first, points.end(), recording.toTick,
        [](auto tick, const auto& point) { return tick < point.tick; });
    return std::pair{first, last};
}

// True when the edit would leave the document as it is. Only meaningful for an edit with valid arguments.
inline bool changesNothing(const ProjectDocument& d, const Edit& e) {
    switch (e.kind) {
    case Kind::setRead: { const auto enabled = laneEnabled(d, e.lane); return enabled.has_value() && *enabled == e.enabled; }
    case Kind::addPoint: { const auto* p = pointAt(d, e.lane, e.point.tick); return p != nullptr && *p == e.point; }
    case Kind::movePoint: { const auto* p = pointAt(d, e.lane, e.from); return p != nullptr && e.from == e.point.tick && *p == e.point; }
    case Kind::removePoint: break;
    case Kind::writeRange: {
        const auto* points = pointsOf(d, e.lane);
        if (!points || !e.recorded) return false;
        const auto [first, last] = recordedRange(*points, *e.recorded);
        return std::equal(first, last, e.recorded->points.begin(), e.recorded->points.end());
    }
    case Kind::setMode: return laneMode(d, e.lane) == e.mode;   // reading a lane that is not there yet makes none
    }
    return false;
}

inline juce::String laneRefusal(const ProjectDocument& d, const LaneRef& r) {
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
        if (!exists && e.mode != automation::WriteMode::read && e.lane.isMacro() && song.macroLanes.size() >= timeline::Timeline::maxMacroLanes)
            return "The song already has " + juce::String(static_cast<int>(timeline::Timeline::maxMacroLanes)) + " macro automation lanes, the most it can hold.";
        return {};
    }
    if (e.kind == Kind::writeRange) {
        const auto* existing = pointsOf(d, e.lane);
        if (!existing) return "That automation lane no longer exists.";
        if (!e.recorded || e.recorded->points.empty()) return "There are no recorded automation points.";
        const auto& recording = *e.recorded;
        if (recording.fromTick < 0 || recording.toTick < recording.fromTick || recording.toTick > song.length())
            return "The recorded automation range must be inside the song.";
        const auto [first, last] = recordedRange(*existing, recording);
        const auto retained = existing->size() - static_cast<std::size_t>(last - first);
        if (recording.points.size() > automation::maxPoints - retained)
            return "The recorded take would exceed the automation lane's point limit.";
        const bool normalized = e.lane.isPlugin() || e.lane.isMacro();
        auto previous = recording.fromTick - 1;
        for (const auto& point : recording.points) {
            if (point.tick <= previous || point.tick > recording.toTick)
                return "Recorded automation points must be ordered and inside the take's range.";
            if (!automation::validCurve(point.curve) || !automation::validShape(point))
                return "The recorded automation contains an invalid curve.";
            if (normalized ? !automation::normalized::validPoint(point)
                           : !automation::validValue(e.lane.parameter, point.value))
                return "A recorded value is outside the automation lane's range.";
            previous = point.tick;
        }
        return {};
    }
    if (e.kind == Kind::movePoint || e.kind == Kind::removePoint) {
        if (pointAt(d, e.lane, e.from) == nullptr) return "There is no automation point at tick " + juce::String(e.from) + " on that lane.";
        if (e.kind == Kind::removePoint) return {};
    }
    const auto& p = e.point;
    if (p.tick < 0 || p.tick > song.length()) return "An automation point must be inside the song.";
    if (!automation::validCurve(p.curve)) return "An automation point's curve is linear (0), hold (1), exponential (2) or bezier (3).";
    if (!automation::validShape(p)) return p.curve == automation::Curve::bezier ? "A bezier point's handles must each be from 0 to 1."
                                                                                : "Only a bezier point has handles.";
    const bool normalized = e.lane.isPlugin() || e.lane.isMacro();
    if (normalized ? !(std::isfinite(p.value) && p.value >= 0.0f && p.value <= 1.0f) : !automation::validValue(e.lane.parameter, p.value)) {
        if (e.lane.isMacro()) return "A macro automation value must be from 0 to 1.";
        if (e.lane.isPlugin()) return "A plugin automation value must be from 0 to 1.";
        return "A " + juce::String(parameterName(e.lane.parameter)) + " automation value must be from "
            + juce::String(automation::minimum(e.lane.parameter), 1) + " to " + juce::String(automation::maximum(e.lane.parameter), 1) + ".";
    }
    // A point at a tick that already has one replaces it, so only a point at a new tick needs room.
    const auto* points = pointsOf(d, e.lane);
    const bool replaces = pointAt(d, e.lane, p.tick) != nullptr && !(e.kind == Kind::movePoint && p.tick == e.from);
    const std::size_t count = points != nullptr ? points->size() : 0;
    const std::size_t after = e.kind == Kind::movePoint ? count - (replaces ? 1 : 0) : count + (replaces ? 0 : 1);
    if (after > automation::maxPoints) return "A lane holds at most " + juce::String(static_cast<int>(automation::maxPoints)) + " automation points.";
    if (!exists && e.lane.isPlugin() && song.parameterLanes.size() >= timeline::Timeline::maxParameterLanes)
        return "The song already has " + juce::String(static_cast<int>(timeline::Timeline::maxParameterLanes)) + " plugin automation lanes, the most it can hold.";
    if (!exists && e.lane.isMacro() && song.macroLanes.size() >= timeline::Timeline::maxMacroLanes)
        return "The song already has " + juce::String(static_cast<int>(timeline::Timeline::maxMacroLanes)) + " macro automation lanes, the most it can hold.";
    return {};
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
        case Kind::writeRange: {
            const auto [first, last] = recordedRange(lane.points, *e.recorded);
            const auto position = lane.points.erase(first, last);
            lane.points.insert(position, e.recorded->points.begin(), e.recorded->points.end());
            break;
        }
        }
    };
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
// What the audio thread plays for the Song's macro lanes (ArrangementPlayback::macros): each lane with points whose
// rack exists, with the parameters its macro moves now. A lane whose rack was deleted, or whose macro moves nothing,
// is left out. Message thread.
inline std::vector<automation::MacroPlayback> macroPlayback(const ProjectDocument& d) {
    std::vector<automation::MacroPlayback> result;
    for (const auto& lane : d.timeline.macroLanes) {
        if (lane.points.empty()) continue;
        const auto binding = d.trackRegistry.resolve(TrackId{lane.track});
        if (!binding || binding->role == TrackRole::rack) continue;
        const auto stage = binding->role == TrackRole::master ? RackStage::master : binding->role == TrackRole::returnTrack ? RackStage::returnTrack
                         : binding->role == TrackRole::bus ? RackStage::bus : RackStage::track;
        const auto* rack = sidechain_edit::rackOf(d, stage, d.trackSlot(TrackId{lane.track}, binding->role));
        if (rack == nullptr || lane.macro < 0 || lane.macro >= rackMacroCount) continue;
        const auto& macro = rack->macros[static_cast<std::size_t>(lane.macro)];
        if (macro.targets.empty()) continue;
        automation::MacroPlayback playback{lane, {}};
        for (const auto& t : macro.targets) playback.targets.push_back({{t.instance, t.parameterId.toStdString()}, t.from, t.to});
        result.push_back(std::move(playback));
    }
    return result;
}
} // namespace alien::automation_edit

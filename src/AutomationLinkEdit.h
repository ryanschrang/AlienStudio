#pragma once
#include "AutomationCommands.h"
#include "AutomationLinks.h"
#include <memory>
#include <optional>

// T1-07 / PARITY-18: the edits behind linked automation stamps (see AutomationLinks.h). One edit is one Undo step:
// a stamp writes the clip and remembers it, editing a pooled clip rewrites every stamp made from it, and unlinking
// forgets the stamps on a lane (the points stay).
namespace alien::automation_link {
using automation_edit::LaneRef;

enum class Kind { stamp, editClip, unlink };
struct Edit {
    Kind kind{Kind::stamp};
    LaneRef lane;                  // stamp, unlink
    automation_clips::Clip clip;   // stamp, editClip
    std::int64_t start{}, span{1}; // stamp
    int repeats{1};
    float low{0.0f}, high{1.0f};
};

// The stamp record for a lane, or nothing for a lane that cannot be linked (macro, MIDI effect, missing track).
inline std::optional<automation_links::Stamp> stampOf(const ProjectDocument& d, const LaneRef& r) {
    if (r.isMacro() || r.isMidiFx()) return std::nullopt;
    automation_links::Stamp s;
    if (r.isPlugin()) { s.instance = r.plugin.instance; s.parameterId = r.plugin.parameterId; return s; }
    const auto id = d.trackId(TrackRole::session, r.track);
    if (!id) return std::nullopt;
    s.track = id.value; s.parameter = r.parameter;
    return s;
}
inline bool sameLane(const automation_links::Stamp& a, const automation_links::Stamp& b) noexcept {
    return a.track == b.track && a.parameter == b.parameter && a.instance == b.instance && a.parameterId == b.parameterId;
}
// The lane a stamp writes to; nothing once its track has been deleted.
inline std::optional<LaneRef> laneOf(const ProjectDocument& d, const automation_links::Stamp& s) {
    LaneRef r;
    if (s.onPlugin()) { r.plugin.instance = s.instance; r.plugin.parameterId = s.parameterId; return r; }
    const int slot = d.trackSlot(TrackId{s.track}, TrackRole::session);
    if (slot < 0) return std::nullopt;
    r.track = slot; r.parameter = s.parameter;
    return r;
}

// The write that puts `clip` where `stamp` says; false when it cannot be placed.
inline bool writeOf(const ProjectDocument& d, const automation_links::Stamp& s, const automation_clips::Clip& clip, automation_edit::Edit& out) {
    const auto lane = laneOf(d, s);
    if (!lane) return false;
    const auto placed = automation_clips::place(clip, s.start, s.span, s.repeats, s.low, s.high);
    if (placed.empty()) return false;
    out = {};
    out.kind = automation_edit::Kind::writeRange;
    out.lane = *lane; out.from = s.start; out.to = s.start + s.span;
    out.written = std::make_shared<const std::vector<automation::Point>>(placed);
    return true;
}

inline juce::String rewrite(ProjectDocument& d, const automation_links::Stamp& s, const automation_clips::Clip& clip) {
    if (!laneOf(d, s)) return {};   // its track is gone: there is nothing left to write
    automation_edit::Edit write;
    if (!writeOf(d, s, clip, write)) return "The linked clip \"" + juce::String(clip.name) + "\" no longer fits where it was stamped.";
    return automation_edit::apply(d, write);
}

inline juce::String refusal(const ProjectDocument& d, const Edit& e) {
    const auto& links = d.automationLinks;
    if (e.kind == Kind::unlink) return automation_edit::laneRefusal(d, e.lane);
    if (!automation_clips::valid(e.clip)) return "A linked clip needs a name, a length and points from 0 to 1.";
    if (e.kind == Kind::editClip) {
        if (links.find(e.clip.name) == nullptr) return "There is no linked clip named \"" + juce::String(e.clip.name) + "\".";
        auto copy = d;   // a dry run, so a clip that no longer fits one of its stamps changes nothing
        for (const auto& s : links.stamps)
            if (s.clip == e.clip.name)
                if (const auto why = rewrite(copy, s, e.clip); why.isNotEmpty()) return why;
        return {};
    }
    if (e.lane.isMacro() || e.lane.isMidiFx()) return "Linked stamps work on track and plugin parameter lanes.";
    if (const auto why = automation_edit::laneRefusal(d, e.lane); why.isNotEmpty()) return why;
    const auto stamp = stampOf(d, e.lane);
    if (!stamp) return "That lane cannot be linked.";
    if (e.start < 0 || e.span < 1 || e.repeats < 1 || e.repeats > automation_links::maxRepeats) return "A stamp needs a start, a length and 1 to 64 repeats.";
    if (const auto* held = links.find(e.clip.name); held != nullptr && !(*held == e.clip))
        return "A different linked clip is already named \"" + juce::String(e.clip.name) + "\": edit it, or pick another name.";
    if (links.find(e.clip.name) == nullptr && links.pool.size() >= automation_links::maxClips)
        return "A project holds at most " + juce::String(static_cast<int>(automation_links::maxClips)) + " linked clips.";
    auto s = *stamp;
    s.clip = e.clip.name; s.start = e.start; s.span = e.span; s.repeats = e.repeats; s.low = e.low; s.high = e.high;
    if (!s.valid()) return "A stamp needs a name, a length and values that rise from low to high.";
    std::size_t kept = 0;
    for (const auto& other : links.stamps) if (!(sameLane(other, s) && other.start < s.start + s.span && s.start < other.start + other.span)) ++kept;
    if (kept >= automation_links::maxStamps) return "A project holds at most " + juce::String(static_cast<int>(automation_links::maxStamps)) + " linked stamps.";
    automation_edit::Edit write;
    if (!writeOf(d, s, e.clip, write)) return "That automation clip does not fit there.";
    return automation_edit::refusal(d, write);
}

inline juce::String applyEdit(ProjectDocument& d, const Edit& e) {
    if (const auto why = refusal(d, e); why.isNotEmpty()) return why;
    auto& links = d.automationLinks;
    if (e.kind == Kind::unlink) {
        const auto stamp = stampOf(d, e.lane);
        if (stamp) std::erase_if(links.stamps, [&](const automation_links::Stamp& s) { return sameLane(s, *stamp); });
        return {};
    }
    if (e.kind == Kind::editClip) {
        for (auto& clip : links.pool) if (clip.name == e.clip.name) clip = e.clip;
        for (const auto& s : links.stamps)
            if (s.clip == e.clip.name)
                if (const auto why = rewrite(d, s, e.clip); why.isNotEmpty()) return why;
        return {};
    }
    auto s = *stampOf(d, e.lane);
    s.clip = e.clip.name; s.start = e.start; s.span = e.span; s.repeats = e.repeats; s.low = e.low; s.high = e.high;
    if (links.find(s.clip) == nullptr) links.pool.push_back(e.clip);
    // A newer stamp over the same range of the same lane replaces the older one it writes over.
    std::erase_if(links.stamps, [&](const automation_links::Stamp& o) { return sameLane(o, s) && o.start < s.start + s.span && s.start < o.start + o.span; });
    links.stamps.push_back(s);
    return rewrite(d, s, e.clip);
}

// Stamps whose track has been deleted can never write again: they are forgotten after every edit.
inline juce::String apply(ProjectDocument& d, const Edit& e) {
    const auto why = applyEdit(d, e);
    if (why.isEmpty()) std::erase_if(d.automationLinks.stamps, [&](const automation_links::Stamp& s) { return !laneOf(d, s).has_value(); });
    return why;
}
} // namespace alien::automation_link

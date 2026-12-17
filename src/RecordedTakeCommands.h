#pragma once
#include "ProjectDocument.h"
#include "SceneCommands.h"
#include "SongRecording.h"
#include <set>
#include <limits>

namespace alien::recorded_take {
struct Take {
    int track{-1}; // index in the captured target, not a current document slot
    juce::File file;
    std::shared_ptr<SessionAudioClip> clip;
    TakePlacement placement;
    std::vector<TakePlacement> passes;
    std::size_t activePass{};
    // REQ-01: a MIDI take instead of audio: the notes of each pass in `passes`, relative to its start.
    std::vector<std::shared_ptr<const PianoRollPattern>> patterns;
};
struct Target { std::uint32_t scope{}; std::vector<std::uint32_t> tracks; };
struct Prepared { Target target; std::vector<Take> takes; };
inline Target capture(const ProjectDocument& d) {
    Target target{d.identityScope,{}};
    for (const auto& track : d.tracks) target.tracks.push_back(track.id);
    return target;
}
inline int resolve(const ProjectDocument& d, const Target& target, int track) {
    if (target.scope != d.identityScope || track < 0 || track >= static_cast<int>(target.tracks.size())) return -1;
    const auto id=target.tracks[static_cast<std::size_t>(track)];
    for (int t=0;t<d.trackCount();++t) if (d.tracks[static_cast<std::size_t>(t)].id==id) return t;
    return -1;
}
// A take needs an unallocated cell named by no Song placement or original take.
inline int freeScene(const ProjectDocument& d, int row) {
    for (int s=0;s<d.sceneCount();++s) {
        if (d.cellClip(row,s)) continue;
        const auto uses=[=](const auto& r) { return r.row==row && r.source==s; };
        if (std::none_of(d.timeline.regions.begin(),d.timeline.regions.end(),uses)
            && std::none_of(d.timeline.takes.begin(),d.timeline.takes.end(),uses)
            && std::none_of(d.timeline.parked.begin(),d.timeline.parked.end(),uses)) return s;
    }
    return -1;
}
inline std::size_t audioBytes(const Prepared& p) {
    std::set<const SessionAudioClip*> seen;
    std::size_t bytes=0;
    for (const auto& take : p.takes) if (take.clip && seen.insert(take.clip.get()).second) {
        const auto size=take.clip->decodedBytes();
        if (size>std::numeric_limits<std::size_t>::max()-bytes) return std::numeric_limits<std::size_t>::max();
        bytes+=size;
    }
    return bytes;
}
// Pure, atomic document reduction. No retention, file access, host or history calls.
inline juce::String apply(ProjectDocument& d, const Prepared& p) {
    if (p.target.scope!=d.identityScope) return "The recorded takes belong to another project.";
    if (p.takes.empty()) return "There are no recorded takes to install.";
    std::set<int> rows;
    for (const auto& take : p.takes) {
        const int row=resolve(d,p.target,take.track);
        if (row<0) return "A recorded track no longer exists.";
        if (!rows.insert(row).second) return "A recording contains the same track more than once.";
        if (d.tracks[static_cast<std::size_t>(row)].settings.frozen()) return "Unfreeze the recorded track before installing its take.";
        if (!take.patterns.empty()) {
            if (take.patterns.size()!=take.passes.size()) return "A recorded pass has no notes or no placement.";
        }
        else if (!take.clip || !take.clip->valid() || take.file==juce::File{} || !take.placement.valid)
            return "A recorded take has no valid audio or placement.";
    }
    auto next=d;
    next.timeline.tempo=next.bpm;
    int firstTrack=-1, firstScene=-1;
    for (const auto& take : p.takes) {
        const int row=resolve(next,p.target,take.track);
        if (!take.patterns.empty()) {
            std::vector<timeline::Region> passes;
            for (std::size_t i=0;i<take.patterns.size();++i) {
                const auto clip=next.addPlacementClip(take.patterns[i],"MIDI take");
                if (!clip) return "The project has no room for another clip.";
                timeline::Region r;
                r.row=row; r.source=-1; r.clip=clip.value; r.start=take.passes[i].start; r.length=take.passes[i].length;
                passes.push_back(r);
            }
            const auto active=std::min(take.activePass,passes.size()-1);
            if (!next.timeline.recordTakes(std::move(passes),active)) return "The recorded passes do not fit in the Song or take list.";
            if (firstTrack<0) { firstTrack=row; firstScene=std::max(0,next.selectedScene); }
            continue;
        }
        int scene=freeScene(next,row);
        if (scene<0) {
            if (const auto why=scene_edit::apply(next,{scene_edit::Kind::create}); why.isNotEmpty()) return why;
            scene=next.sceneCount()-1;
        }
        auto clip=next.clip(row,scene);
        clip.audio=take.clip; clip.audioFileName=take.file.getFileName(); clip.audioFilePath=take.file.getFullPathName();
        next.setClip(row,scene,clip);
        const auto& placements=take.passes.empty() ? std::vector<TakePlacement>{take.placement} : take.passes;
        std::vector<timeline::Region> passes;
        for (const auto& placement : placements) {
            if (!placement.valid || !std::isfinite(placement.audioOffset) || placement.audioOffset<0)
                return "A recorded pass has an invalid placement.";
            timeline::Region r;
            r.row=row; r.source=scene; r.start=placement.start; r.length=placement.length; r.audioOffset=placement.audioOffset;
            passes.push_back(r);
        }
        auto active=take.passes.empty() ? std::size_t{} : std::min(take.activePass,passes.size()-1);
        const auto room=timeline::maxTakes-std::min(timeline::maxTakes,next.timeline.takes.size());
        if (passes.size()>room && room>0) {
            const auto drop=passes.size()-room;
            passes.erase(passes.begin(),passes.begin()+static_cast<std::ptrdiff_t>(drop));
            active=active>=drop ? active-drop : passes.size()-1;
        }
        if (!next.timeline.recordTakes(std::move(passes),active)) return "The recorded passes do not fit in the Song or take list.";
        if (firstTrack<0) { firstTrack=row; firstScene=scene; }
    }
    if (!next.timeline.valid(next.trackCount(),next.sceneCount(),next.channelRack.patternCount)) return "The recorded takes do not form a valid Song.";
    next.selectedTrack=firstTrack; next.selectedScene=firstScene;
    d=std::move(next);
    return {};
}
} // namespace alien::recorded_take

#pragma once
#include "SceneCommands.h"
#include "TrackStructureCommands.h"
#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <vector>

// REQ-08: copies chosen Session tracks of another project into this one. A pure reducer: the other project is
// already loaded, with its audio attached; playback, plugins and audio retention are the controller's business.
namespace alien::project_import {
struct Request {
    std::shared_ptr<const ProjectDocument> source;
    std::vector<int> tracks;   // source Session track slots, in the order they are added
    std::vector<std::shared_ptr<SessionAudioClip>> streams;   // the source's audio, for streaming registration
};

inline juce::String refusal(const ProjectDocument& d, const Request& request) {
    if (request.source == nullptr || request.tracks.empty()) return "Choose at least one track to import.";
    const auto& source = *request.source;
    std::set<int> seen;
    for (const int t : request.tracks) {
        if (t < 0 || t >= source.trackCount() || !seen.insert(t).second) return "That track is not in the other project.";
        if (source.tracks[static_cast<std::size_t>(t)].settings.frozen())
            return "Unfreeze \"" + source.tracks[static_cast<std::size_t>(t)].name + "\" in its own project before importing it.";
    }
    if (d.trackCount() + static_cast<int>(request.tracks.size()) > maxSessionTracks)
        return "The project has room for " + juce::String(maxSessionTracks - d.trackCount()) + " more tracks.";
    return {};
}

inline std::vector<const PluginState*> devices(const PluginRackState& rack) {
    std::vector<const PluginState*> all{&rack.instrument};
    for (const auto& e : rack.effects) all.push_back(&e);
    for (const auto& layer : rack.layers) { all.push_back(&layer.instrument); for (const auto& e : layer.effects) all.push_back(&e); }
    for (const auto& pad : rack.padInserts) all.push_back(&pad.plugin);
    for (const auto& midi : rack.midiEffect) all.push_back(&midi);
    return all;
}

// Every device gets a new identity (saved ones may already be in use here) and loses its sidechain key, which
// names a track, bus or return of the other project.
inline PluginRackState adopted(PluginRackState rack, bool& droppedSidechain) {
    std::map<std::uint64_t, std::uint64_t> ids;
    const auto renew = [&](PluginState& p) {
        if (p.sidechain >= 0) droppedSidechain = true;
        p.sidechain = -1;
        p.sidechainFrom = KeySource::track;
        if (p.instanceId == 0) return;
        const auto id = newObjectId();
        ids[p.instanceId] = id;
        p.instanceId = id;
    };
    renew(rack.instrument);
    for (auto& e : rack.effects) renew(e);
    for (auto& layer : rack.layers) { renew(layer.instrument); for (auto& e : layer.effects) renew(e); }
    for (auto& pad : rack.padInserts) renew(pad.plugin);
    for (auto& midi : rack.midiEffect) renew(midi);
    for (auto& macro : rack.macros)
        for (auto& target : macro.targets)
            if (const auto found = ids.find(target.instance); found != ids.end()) target.instance = found->second;
    return rack;
}

// The audio the chosen tracks would bring, each object once.
inline std::vector<std::shared_ptr<const SessionAudioClip>> audio(const Request& request) {
    std::vector<std::shared_ptr<const SessionAudioClip>> all;
    std::set<const SessionAudioClip*> seen;
    const auto add = [&](const std::shared_ptr<const SessionAudioClip>& clip) {
        if (clip != nullptr && seen.insert(clip.get()).second) all.push_back(clip);
    };
    for (const int t : request.tracks) {
        for (int s = 0; s < request.source->sceneCount(); ++s) {
            const auto clip = request.source->clip(t, s);
            add(clip.audio);
            if (clip.audioPitchRender != nullptr) add(clip.audioPitchRender->playback);
        }
        for (int p = 0; p < drumPadCount; ++p) add(request.source->tracks[static_cast<std::size_t>(t)].drumAssets[static_cast<std::size_t>(p)]);
    }
    return all;
}

// `notes` says, in words for the person, what did not come across.
inline juce::String apply(ProjectDocument& d, const Request& request, juce::StringArray* notes = nullptr) {
    if (const auto why = refusal(d, request); why.isNotEmpty()) return why;
    const auto& source = *request.source;
    auto next = d;
    juce::StringArray said;
    const auto say = [&](const juce::String& text) { said.addIfNotAlreadyThere(text); };

    const auto usesScene = [&](int t, int s) {
        if (source.cellClip(t, s)) return true;
        return std::any_of(source.timeline.regions.begin(), source.timeline.regions.end(),
                           [&](const timeline::Region& r) { return r.playsCell() && r.row == t && r.source == s; });
    };
    int scenesNeeded = 0;
    for (const int t : request.tracks)
        for (int s = 0; s < source.sceneCount(); ++s) if (usesScene(t, s)) scenesNeeded = std::max(scenesNeeded, s + 1);
    while (next.sceneCount() < scenesNeeded)
        if (const auto why = scene_edit::apply(next, {scene_edit::Kind::create}); why.isNotEmpty()) return why;

    std::map<int, int> buses;   // source bus slot -> destination slot, or -1 for the master
    std::vector<timeline::Region> regions;
    for (const int t : request.tracks) {
        if (const auto why = track_structure::apply(next, {track_structure::Kind::create}); why.isNotEmpty()) return why;
        const int row = next.trackCount() - 1;
        const auto& from = source.tracks[static_cast<std::size_t>(t)];
        auto& to = next.tracks[static_cast<std::size_t>(row)];
        to.name = from.name;
        to.colour = from.colour;
        to.settings = from.settings;
        to.drumPaths = from.drumPaths;
        to.drumSlices = from.drumSlices;
        to.drumAssets = from.drumAssets;
        to.drumPads = from.drumPads;
        bool droppedSidechain = false;
        to.plugins = adopted(from.plugins, droppedSidechain);

        auto& settings = to.settings;
        settings.armed = settings.solo = false;
        settings.vca = -1;
        if (settings.auxInput.source) { settings.auxInput = {}; say("Track inputs taken from other tracks were cleared."); }
        if (std::any_of(settings.send.begin(), settings.send.end(), [](float level) { return level > 0.0f; })) {
            settings.send = {};
            settings.sendPre = {};
            say("Sends were set to zero: returns are not imported.");
        }
        if (settings.output >= 0 && settings.output < maxBuses) {
            const int wanted = settings.output;
            if (const auto found = buses.find(wanted); found != buses.end()) settings.output = found->second;
            else {
                const auto& bus = source.buses[static_cast<std::size_t>(wanted)];
                int free = -1;
                for (int b = 0; b < maxBuses && free < 0; ++b) if (!next.buses[static_cast<std::size_t>(b)].used) free = b;
                if (bus.used && free >= 0) {
                    auto& copy = next.buses[static_cast<std::size_t>(free)];
                    copy = bus;
                    copy.settings.output = -1;
                    copy.plugins = adopted(bus.plugins, droppedSidechain);
                } else {
                    if (bus.used) say("No group bus was free, so some tracks now go to the master.");
                    free = -1;
                }
                buses[wanted] = settings.output = free;
            }
        }
        if (droppedSidechain) say("Sidechain inputs were cleared.");

        for (int s = 0; s < source.sceneCount(); ++s) {
            const auto id = source.cellClip(t, s);
            if (!id) continue;
            if (source.rackPatternForClip(id.value) >= 0) { say("Channel Rack clips were left out."); continue; }
            next.setClip(row, s, source.clip(t, s), true);
            if (const auto follow = source.clipFollow(t, s); !follow.isDefault()) next.setClipFollow(row, s, follow);
            if (const auto launch = source.clipLaunch(t, s); !launch.isDefault()) next.setClipLaunch(row, s, launch);
        }
        for (const auto& region : source.timeline.regions) {
            if (region.row != t) continue;
            auto copy = region;
            copy.row = row;
            copy.group = 0;
            if (copy.rackClip != 0 || (copy.playsCell() && !next.cellClip(row, copy.source))) {
                say("Channel Rack clips were left out.");
                continue;
            }
            if (copy.ownsClip()) {
                const auto content = source.placementContent(region);
                const auto made = next.addPlacementClip(content.pattern, source.placementName(region.clip));
                if (!made) return "The project has no room for another clip.";
                copy.clip = made.value;
            }
            regions.push_back(copy);
        }
    }
    if (!regions.empty() && !next.timeline.importRegions(std::move(regions))) return "The tracks' Song clips do not fit in this Song.";
    if (!next.synchronizeTrackRegistry()) return "The project cannot resolve its track identities.";
    if (!next.timeline.valid(next.trackCount(), next.sceneCount(), next.channelRack.patternCount))
        return "The tracks' Song clips do not fit in this Song.";
    next.selectedTrack = d.trackCount();
    d = std::move(next);
    if (notes != nullptr) *notes = said;
    return {};
}
} // namespace alien::project_import

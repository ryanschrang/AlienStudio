#pragma once
#include "ProjectDocument.h"
#include "TrackStructureCommands.h"
#include <juce_core/juce_core.h>
#include <array>
#include <memory>

// PARITY-35: a Song audio clip becomes four tracks (Drums, Bass, Other, Vocals), each with a copy of the clip that
// plays one stem, and the original clip is muted. A stem file lasts exactly as long as the clip's own file, so the
// copy keeps the clip's start, length, trim, warp, pitch, fades and envelopes and stays in time with it.
namespace alien::stem_tracks {
inline constexpr std::array<const char*, 4> names{"Drums", "Bass", "Other", "Vocals"};

struct Request {
    std::uint32_t region{};
    std::array<juce::File, 4> files;
    std::array<std::shared_ptr<SessionAudioClip>, 4> clips;
};

inline juce::String refusal(const ProjectDocument& d, std::uint32_t id) {
    const auto* r = d.timeline.find(id);
    if (!r || r->row < 0 || r->row >= d.trackCount()) return "Choose an audio clip on a track.";
    if (d.tracks[static_cast<std::size_t>(r->row)].settings.frozen()) return "Unfreeze the track before separating its clip.";
    const auto content = d.placementContent(*r);
    if (content.audioOffline()) return "The clip's audio file is missing.";
    if (!content.hasAudio() || content.audioFilePath.isEmpty()) return "Only audio clips can be separated into stems.";
    if (content.audioPitch.active()) return "Bounce the clip's pitch edits first: stems are made from the clip's audio file.";
    if (d.trackCount() + static_cast<int>(names.size()) > maxSessionTracks) return "Separating needs four free tracks.";
    return {};
}

// Pure: adds the four tracks and their clips to `d`, or leaves it untouched and says why.
inline juce::String apply(ProjectDocument& d, const Request& request) {
    if (const auto why = refusal(d, request.region); why.isNotEmpty()) return why;
    for (const auto& clip : request.clips)
        if (!clip) return "There is no stem audio.";
    auto next = d;
    const auto original = *next.timeline.find(request.region);
    const auto from = static_cast<std::size_t>(original.row);
    const auto content = next.placementContent(original);
    const int scene = next.isValidCell(original.row, original.source) ? original.source : 0;
    for (std::size_t stem = 0; stem < names.size(); ++stem) {
        if (const auto why = track_structure::apply(next, {track_structure::Kind::create}); why.isNotEmpty()) return why;
        const int row = next.trackCount() - 1;
        auto& track = next.tracks[static_cast<std::size_t>(row)];
        track.name = next.tracks[from].name + " " + names[stem];
        track.settings = next.tracks[from].settings;
        track.settings.solo = false;
        track.settings.armed = false;

        auto cell = content;
        cell.audio = request.clips[stem];
        cell.audioFileName = request.files[stem].getFileName();
        cell.audioFilePath = request.files[stem].getFullPathName();
        next.setClip(row, scene, cell);

        auto region = original;
        region.row = row; region.source = scene; region.clip = 0; region.group = 0; region.muted = false;
        auto song = next.timeline;
        song.tempo = next.bpm;
        if (!song.place(region) || !song.valid(next.trackCount(), next.sceneCount(), next.channelRack.patternCount))
            return "The stem clips could not be placed.";
        next.timeline = std::move(song);
    }
    next.timeline.find(request.region)->muted = true;
    d = std::move(next);
    return {};
}
} // namespace alien::stem_tracks

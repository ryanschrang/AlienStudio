#pragma once
#include "ChordDetectAudio.h"
#include "ClipMono.h"
#include "SampleKeyDetect.h"
#include "SessionPlayersPanel.h"

// REQ-36: from an audio loop on the Song to a backing in one step. The loop's key becomes the project's key, its chords
// go to the chord track, and drums, bass, keys and a pad are added on new tracks under it. One Undo step.
namespace alien::loop_parts {
inline constexpr double maxKeySeconds = 60.0;   // as the sample browser's Detect key

struct Plan {
    std::vector<command::Command> commands;   // the key and the chord track
    timeline::Timeline song;                  // the Song as it will be after them
    std::int64_t from{}, to{};
    std::optional<KeyEstimate> key;
    int chords{};
};

// The key of what a forward, unwarped audio region plays, or nothing when it is not clear.
inline std::optional<KeyEstimate> keyOfRegion(const timeline::Region& region, const SessionAudioClip& clip, const timeline::Timeline& song) {
    if (!(clip.sampleRate > 0.0) || region.audioOffset < 0.0) return {};
    const auto first = static_cast<std::size_t>(region.audioOffset * clip.sampleRate);
    if (first >= clip.frames) return {};
    double seconds = std::min(maxKeySeconds, song.secondsBetween(static_cast<double>(region.start), static_cast<double>(region.end())));
    const auto count = std::min(clip.frames - first, static_cast<std::size_t>(std::max(0.0, seconds) * clip.sampleRate));
    ClipMono source(clip);
    if (count == 0 || !source.ok()) return {};
    std::vector<float> mono(count);
    if (!source.read(first, mono.data(), count)) return {};
    return estimateKey(mono.data(), mono.size(), clip.sampleRate);
}

// Reads audio region `id` and plans the key and chord edits. Returns why not, or nothing. Message thread.
inline juce::String plan(const ProjectDocument& d, std::uint32_t id, Plan& out) {
    const auto* region = d.timeline.find(id);
    if (region == nullptr || region->isPattern()) return "Choose an audio loop on a Song track.";
    const auto content = d.placementContent(*region);
    if (!content.isAudioClip()) return "Choose an audio loop: this clip holds notes.";
    if (!content.audio) return "This clip's audio is not loaded.";
    if (region->reversed || !region->warp.empty()) return "Loops are read when they play forward and unwarped.";
    out = {};
    out.song = d.timeline;
    out.from = region->start;
    out.to = std::min(region->end(), out.song.length());
    const auto heard = chord_detect::audioRegionNotes(*region, *content.audio, d.timeline);
    if (!heard) return "Nothing clear enough was heard in this audio to read chords from.";
    const std::vector<chord_detect::Range> covered{{out.from, out.to}};
    const auto detected = chord_detect::detectRange(*heard, out.from, out.to, d.timeline.meterMap());
    if (detected.empty()) return "No chords found: no bar of this loop clearly names one.";
    out.chords = static_cast<int>(detected.size());
    out.key = keyOfRegion(*region, *content.audio, d.timeline);
    if (out.key) out.commands.push_back(command::SetProjectScale{out.key->root, static_cast<int>(out.key->minor ? ScaleType::naturalMinor : ScaleType::major)});
    const auto change = chord_detect::planSelection(d.timeline.chords, covered, detected);
    for (const auto removed : change.removed) {
        out.commands.push_back(command::RemoveSongChord{removed});
        out.song.removeChord(removed);
    }
    for (const auto& c : change.edited) {
        out.commands.push_back(command::EditSongChord{c.id, c.start, c.end, c.root, c.quality, c.shape});
        out.song.setChord(c);
    }
    for (const auto& c : change.added) {
        const command::AddSongChord add{c.start, c.end, c.root, c.quality};
        out.commands.push_back(add);
        out.song.addChordWithId(add.chord, c.start, c.end, c.root, c.quality);
    }
    if (out.song.chords.size() > timeline::maxChords) return "The chord track cannot hold that many chords.";
    return {};
}

// What was done, for the status line.
inline juce::String summary(const Plan& p) {
    juce::String text = "Added drums, bass, keys and a pad under the loop, with " + juce::String(p.chords) + (p.chords == 1 ? " chord" : " chords");
    if (p.key) text << " in " << timeline::chordRootName(p.key->root) << (p.key->minor ? " minor" : " major");
    else text << "; no clear key was found, so the project key is unchanged";
    return text + ". Check them by ear.";
}

// Plans and builds. The drum sounds are read off the message thread first; `done` gets the summary, or why not.
inline void build(ProjectController& controller, std::uint32_t region, const juce::File& starterFolder,
                  std::function<bool()> blocked, std::function<void(bool ok, juce::String)> done) {
    const auto project = controller.document().identityScope;
    session_player::withKit(controller, starterFolder, session_player::Style::pop,
        [&controller, region, project, blocked = std::move(blocked), done = std::move(done)](const session_player::KitSounds& kit) {
            if (controller.document().identityScope != project) return;
            if (controller.isBusy() || (blocked && blocked())) { done(false, "Wait for the save, import or export to finish first."); return; }
            Plan p;
            if (const auto why = plan(controller.document(), region, p); why.isNotEmpty()) { done(false, why); return; }
            const auto error = session_player::addBacking(controller, p.commands, p.song, p.from, p.to, kit,
                                                          session_player::Style::pop, true, "Make backing from loop");
            done(error.isEmpty(), error.isEmpty() ? summary(p) : error);
        });
}
} // namespace alien::loop_parts

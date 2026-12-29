#pragma once
// INTEL-01: connects the chord assistant's window to the open project. Chords are placed through the same commands the
// chord track uses, as one Undo step, and previews play on a track's own instrument like the Piano Roll's keys.
#include "AssistantKeyStore.h"
#include "AssistantPanel.h"
#include "ChordDetect.h"
#include "CommandEngine.h"
#include "SessionPlayersPanel.h"
#include "ToneEngine.h"

namespace alien::assistant {

// The pitch classes the Song's note clips play in each bar. Muted clips and drum tracks are left out: a drum's note
// number is not a pitch.
inline std::vector<std::uint16_t> melodyByBar(const ProjectDocument& d, int startBar, int bars) {
    const auto& song = d.timeline;
    std::vector<std::uint16_t> out(static_cast<std::size_t>(std::max(0, bars)), 0);
    const auto from = song.tickOfBar(startBar), to = song.tickOfBar(startBar + bars);
    for (const auto& region : song.regions) {
        if (region.muted || region.isPattern() || region.start >= to || region.end() <= from || region.row < 0 || region.row >= d.trackCount()
            || d.tracks[static_cast<std::size_t>(region.row)].settings.instrument == 1) continue;
        const auto content = d.placementContent(region);
        if (content.isAudioClip()) continue;
        for (const auto& note : chord_detect::regionNotes(region, content.notes()))
            for (int bar = 0; bar < bars; ++bar)
                if (note.start < song.tickOfBar(startBar + bar + 1) && note.end > song.tickOfBar(startBar + bar))
                    out[static_cast<std::size_t>(bar)] |= static_cast<std::uint16_t>(1u << (note.pitch % 12));
    }
    return out;
}

// `blocked` is true while the app must not change the Song, such as during an export.
inline Panel::Host projectHost(ProjectController& controller, ToneEngine& engine, std::function<void()> changed, std::function<bool()> blocked = {}) {
    const auto canSound = [&controller](int row) {
        const auto& d = controller.document();
        if (row < 0 || row >= d.trackCount()) return false;
        const auto& settings = d.tracks[static_cast<std::size_t>(row)].settings;
        return settings.instrument != 1 && !settings.frozen();
    };
    Panel::Host host;
    host.project = [&controller] { return controller.document().identityScope; };
    host.starts = [&controller] {
        const auto& song = controller.timeline();
        const auto meters = song.meterMap();
        const auto barAt = [&](std::int64_t tick) { return static_cast<int>(meters.barAt(static_cast<double>(tick)).index); };
        const auto named = [](const juce::String& name, int bar) { return name + " (bar " + juce::String(bar + 1) + ")"; };
        const int loop = barAt(song.loopStart);
        std::vector<StartChoice> out{{"loop", named("Song loop", loop), loop}};
        if (!song.chords.empty()) {
            const auto end = song.chords.back().end;
            const int bar = barAt(end) + (song.tickOfBar(barAt(end)) < end ? 1 : 0);
            if (bar < song.lengthBars) out.push_back({"after", named("After the last chord", bar), bar});
        }
        for (const auto& s : song.sections)
            out.push_back({"section" + juce::String(static_cast<juce::int64>(s.id)), named(juce::String::fromUTF8(s.name.c_str()), barAt(s.start)), barAt(s.start)});
        return out;
    };
    host.ideas = [&controller](int startBar, int bars) {
        const auto& d = controller.document();
        return music::IdeaContext{d.musicalScale, d.timeline.chords, d.timeline.tickOfBar(startBar), melodyByBar(d, startBar, bars)};
    };
    host.summary = [&controller](const juce::String& ask, int startBar, int bars) {
        const auto& d = controller.document();
        return summary(d.musicalScale, d.timeline, startBar, ask, melodyByBar(d, startBar, bars));
    };
    host.plan = [&controller](const std::vector<ProposedChord>& chords, int startBar) { return planChords(controller.timeline(), startBar, chords); };
    // REQ-42: a drum track's sounds are read off the message thread, then everything goes in as one Undo step.
    host.backing = [&controller, changed, blocked](const Plan& plan, int startBar, int bars, std::function<void(juce::String)> done) {
        const auto project = controller.document().identityScope;
        auto finish = [&controller, changed, blocked, plan, startBar, bars, done, project](const session_player::KitSounds& kit) {
            if (controller.document().identityScope != project) { done({}); return; }
            if (blocked && blocked()) { done("Wait for the save, import or export to finish first."); return; }
            auto song = controller.timeline();
            const auto from = song.tickOfBar(startBar), to = song.tickOfBar(startBar + bars);
            std::erase_if(song.chords, [&](const auto& c) { return std::find(plan.removed.begin(), plan.removed.end(), c.id) != plan.removed.end(); });
            song.chords.insert(song.chords.end(), plan.added.begin(), plan.added.end());
            std::sort(song.chords.begin(), song.chords.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
            std::vector<command::Command> commands;
            for (const auto id : plan.removed) commands.push_back(command::RemoveSongChord{id});
            for (const auto& c : plan.added) commands.push_back(command::AddSongChord{c.start, c.end, c.root, c.quality});
            const auto error = session_player::addBacking(controller, std::move(commands), song, from, to, kit);
            if (error.isEmpty() && changed) changed();
            done(error);
        };
        session_player::KitSounds kit;
        kit.pads = session_player::kitFor(session_player::Style::pop);
        for (const auto& pad : kit.pads) kit.files.push_back(session_player::kitFile(starterPack::folder(), pad));
        if (controller.isBusy() || !std::all_of(kit.files.begin(), kit.files.end(), [](const juce::File& f) { return f.existsAsFile(); })) {
            finish({});
            return;
        }
        const auto files = kit.files;
        controller.decodeRackSamples(files, [finish, kit = std::move(kit)](const std::vector<AudioClipImportResult>& results) mutable {
            for (const auto& r : results) if (r.clip) kit.clips.push_back(r.clip);
            finish(kit);
        });
    };
    host.apply = [&controller, changed = std::move(changed), blocked](const Plan& plan) -> juce::String {
        if (controller.isBusy() || (blocked && blocked())) return "Wait for the save, import or export to finish first.";
        std::vector<command::Command> commands;
        for (const auto id : plan.removed) commands.push_back(command::RemoveSongChord{id});
        for (const auto& c : plan.added) commands.push_back(command::AddSongChord{c.start, c.end, c.root, c.quality});
        const auto result = command::CommandEngine(controller).batch(commands, "Add assistant chords");
        if (!result.ok) return result.error;
        if (result.changed && changed) changed();
        return {};
    };
    host.tracks = [&controller, canSound] {
        const auto& d = controller.document();
        std::vector<HearChoice> out;
        for (int row = 0; row < d.trackCount(); ++row)
            if (canSound(row)) out.push_back({d.trackId(TrackRole::session, row), juce::String(row + 1) + ". " + d.tracks[static_cast<std::size_t>(row)].name});
        // The selected track is the usual one; the list keeps the tracks' order after it.
        const auto usual = std::find_if(out.begin(), out.end(), [&](const auto& c) { return d.trackSlot(c.track, TrackRole::session) == d.selectedTrack; });
        if (usual != out.end()) std::rotate(out.begin(), usual, usual + 1);
        return out;
    };
    host.trackRow = [&controller, canSound](TrackId id) {
        const int row = controller.document().trackSlot(id, TrackRole::session);
        return canSound(row) ? row : -1;
    };
    host.canPlay = [&engine, &controller, blocked] { return !engine.playing.load() && !controller.isRecording() && !(blocked && blocked()); };
    host.play = [&engine](int row, int note, float velocity) { engine.trackAuditions.push(ToneEngine::trackAuditionEvent(row, note), velocity); };
    host.silence = [&engine] { engine.trackAuditions.panic.store(true); };
    host.milliseconds = [&controller](int startBar, int bar, int bars) {
        const auto& song = controller.timeline();
        const auto first = startBar + bar - 1;
        return 1000.0 * song.secondsBetween(static_cast<double>(song.tickOfBar(first)), static_cast<double>(song.tickOfBar(first + bars)));
    };
    host.loadKey = [](Provider p) { return loadKey(p); };
    host.saveKey = [](Provider p, const juce::String& k) { return saveKey(p, k); };
    return host;
}

} // namespace alien::assistant

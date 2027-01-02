#pragma once
#include "ProjectChanges.h"
#include "ProjectDocument.h"

// UISCALE-07: which kinds of change lie between two states of the project.
//
// ProjectController calls this at each finished edit and at each undo or redo, so no edit path has to say
// what it touched. It follows sameContent() (ProjectDocument.h) field by field; a difference sameContent
// sees that no kind here claims is reported as every kind, so a view is never left stale by a field added
// to the document and not to this file. The selection is not compared: the controller tracks it itself.
namespace alien::project_changes {

inline bool sameMix(const TrackSettings& x, const TrackSettings& y) {
    return x.gain == y.gain && x.pan == y.pan && x.stereoWidth == y.stereoWidth && x.invertPolarity == y.invertPolarity
        && x.splitPan == y.splitPan && x.delayMs == y.delayMs && x.crossfade == y.crossfade && x.mute == y.mute && x.solo == y.solo
        && x.armed == y.armed && x.input == y.input && x.stereoInput == y.stereoInput && x.monitor == y.monitor && x.recordMode == y.recordMode
        && x.midiInputSource == y.midiInputSource && x.midiInputChannel == y.midiInputChannel
        && x.send == y.send && x.sendPre == y.sendPre && x.freezeScene == y.freezeScene && x.output == y.output && x.vca == y.vca;
}

inline bool sameSound(const TrackSettings& x, const TrackSettings& y) {
    return x.preset == y.preset && x.instrument == y.instrument && x.auxInput == y.auxInput && x.midiOut == y.midiOut
        && x.drum == y.drum && x.strings == y.strings && x.midiFx == y.midiFx && x.sameGroove(y) && x.sameFollow(y)
        && x.usesCustomPatch == y.usesCustomPatch && (!x.usesCustomPatch || user_synth::sameEditable(x.customPatch, y.customPatch));
}

inline ChangeSet between(const ProjectDocument& a, const ProjectDocument& b) {
    ChangeSet out;

    // Mixer: everything outside the tracks' own strips.
    if (a.masterGain != b.masterGain || a.crossfadePosition != b.crossfadePosition || a.vcas != b.vcas) out |= Change::mixer;
    // A return or a bus is a strip and an FX rack in one value.
    if (a.returns != b.returns || a.buses != b.buses) out |= Change::mixer | Change::devices;
    if (a.masterPlugins != b.masterPlugins || a.channelRacks != b.channelRacks) out |= Change::devices;
    if (a.livePreset != b.livePreset || a.liveUsesCustom != b.liveUsesCustom
        || (a.liveUsesCustom && !user_synth::sameEditable(a.liveCustomPatch, b.liveCustomPatch))
        || !(a.liveDrum == b.liveDrum) || !(a.liveStrings == b.liveStrings)) out |= Change::devices;

    if (a.bpm != b.bpm) out |= Change::tempo;
    if (!(a.recording == b.recording) || a.musicalScale != b.musicalScale || !(a.tuning == b.tuning)
        || !(a.exportSettings == b.exportSettings) || !(a.mastering == b.mastering) || !(a.scoring == b.scoring)
        || a.playerParts != b.playerParts || !(a.fileNaming == b.fileNaming) || !(a.sync == b.sync)
        || a.controllerMappings != b.controllerMappings || a.legacyRackSceneLaunch != b.legacyRackSceneLaunch
        || a.launchQuantizationSteps != b.launchQuantizationSteps) out |= Change::settings;

    if (!(a.timeline == b.timeline) || !(a.automationLinks == b.automationLinks)) out |= Change::song;
    if (!a.channelRack.sameContent(b.channelRack)) out |= Change::rack;
    if (a.steps.on != b.steps.on || a.steps.pitch != b.steps.pitch || a.steps.velocity != b.steps.velocity) out |= Change::steps;

    // Tracks and scenes. When the rows or columns themselves differ (added, removed, reordered), everything
    // that is shown by row or column has moved with them.
    bool sameTracks = a.tracks.size() == b.tracks.size();
    for (std::size_t t = 0; sameTracks && t < a.tracks.size(); ++t) sameTracks = a.tracks[t].id == b.tracks[t].id;
    bool sameScenes = a.scenes.size() == b.scenes.size();
    for (std::size_t s = 0; sameScenes && s < a.scenes.size(); ++s) sameScenes = a.scenes[s].id == b.scenes[s].id;
    if (!sameTracks) out |= Change::tracks | Change::clips | Change::notes | Change::mixer | Change::devices;
    if (!sameScenes) out |= Change::scenes | Change::clips | Change::notes;
    if (!a.trackRegistry.sameOwners(b.trackRegistry)) out |= Change::tracks | Change::mixer;
    if (!(a.trackFolders == b.trackFolders)) out |= Change::tracks;

    if (sameTracks)
        for (std::size_t t = 0; t < a.tracks.size(); ++t) {
            const auto& x = a.tracks[t]; const auto& y = b.tracks[t];
            if (x.name != y.name || x.colour != y.colour || x.notes != y.notes) out |= Change::tracks;
            if (!sameMix(x.settings, y.settings)) out |= Change::mixer;
            if (!sameSound(x.settings, y.settings) || x.plugins != y.plugins || x.drumAssets != y.drumAssets
                || x.drumSlices != y.drumSlices || x.drumPaths != y.drumPaths || x.drumPads != y.drumPads
                || x.articulations != y.articulations) out |= Change::devices;
        }
    if (sameScenes)
        for (std::size_t s = 0; s < a.scenes.size(); ++s)
            if (a.scenes[s].name != b.scenes[s].name || a.scenes[s].follow != b.scenes[s].follow
                || a.scenes[s].trigger != b.scenes[s].trigger) out |= Change::scenes;

    if (sameTracks && sameScenes)
        for (int s = 0; s < a.sceneCount(); ++s)
            for (int t = 0; t < a.trackCount(); ++t) {
                const auto x = a.clip(t, s);
                const auto y = b.clip(t, s);
                if (static_cast<bool>(a.cellClip(t, s)) != static_cast<bool>(b.cellClip(t, s))) out |= Change::clips | Change::notes;
                if (x.pattern != y.pattern) out |= Change::notes;
                if (x.audio != y.audio || x.audioLoop != y.audioLoop || x.audioPitch != y.audioPitch
                    || a.clipFollow(t, s) != b.clipFollow(t, s) || a.clipLaunch(t, s) != b.clipLaunch(t, s)
                    || a.linkOf(t, s) != b.linkOf(t, s)) out |= Change::clips;
            }

    // Playlists: a track's parked columns.
    bool samePlaylists = a.sessionPlaylists.size() == b.sessionPlaylists.size();
    for (std::size_t i = 0; samePlaylists && i < a.sessionPlaylists.size(); ++i) {
        const auto& x = a.sessionPlaylists[i]; const auto& y = b.sessionPlaylists[i];
        samePlaylists = x.track == y.track && x.name == y.name && x.active == y.active && x.column.size() == y.column.size();
        for (std::size_t s = 0; samePlaylists && s < x.column.size(); ++s) {
            samePlaylists = static_cast<bool>(x.column[s]) == static_cast<bool>(y.column[s]);
            if (!samePlaylists || !x.column[s]) continue;
            const auto cx = a.contentOf(x.column[s]), cy = b.contentOf(y.column[s]);
            const auto* ix = a.library.clip(x.column[s]); const auto* iy = b.library.clip(y.column[s]);
            samePlaylists = cx.pattern == cy.pattern && cx.audio == cy.audio && cx.audioLoop == cy.audioLoop && cx.audioPitch == cy.audioPitch && ix != nullptr && iy != nullptr
                && ix->info.follow == iy->info.follow && ix->info.launch == iy->info.launch;
        }
    }
    if (!samePlaylists) out |= Change::tracks | Change::clips;

    // A Song clip's notes. With equal timelines both name the same placement clips; with different ones the
    // notes are reported too, since which clips to compare is no longer known.
    if (out.has(Change::song)) out |= Change::notes;
    else
        for (const auto id : a.placementClips())
            if (a.contentOf(library::ClipId{id}).pattern != b.contentOf(library::ClipId{id}).pattern) { out |= Change::notes; break; }

    if (out.empty() && !sameContent(a, b)) return ChangeSet::content();   // a field this file does not know yet
    return out;
}

} // namespace alien::project_changes

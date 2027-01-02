#pragma once
#include "CommandRegistry.h"
#include "UiLocale.h"
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

// UISCALE-10: the Song timeline's commands, each written once: id, number, label, menu, default shortcut.
// The timeline's right-click menus are built from this list, and so are its rows in the command palette and
// the shortcut list. What a command acts on (the clip or track that was clicked, or what is selected when
// nothing was) is the timeline's business: it answers `item` and `perform` for its current target
// (commands::Target in CommandRegistry.h). To add a command: give it a number in SongIds, a line in
// registerSongCommands, a case where TimelineCanvas answers songItem and performSong, and a place in the
// menu that shows it. Message thread only.
namespace alien::commands {

// The number a Song command's menu item carries. Values are kept as they always were. Ranges that follow a
// list the project or the audio device owns (inputs, taps, grooves, notes) are menu rows, not commands.
struct SongIds {
    enum Command { cmdSplit = 1, cmdMute, cmdDuplicate, cmdCopy, cmdCut, cmdDelete, cmdGroup, cmdUngroup, cmdOpen, cmdPaste, cmdSelectAll, cmdAddMarker,
                   cmdSlipLeft, cmdSlipRight, cmdSourceLoop, cmdReverse, cmdNormalize, cmdFade, cmdCrossfade,
                   cmdRename, cmdRemoveMarker, cmdJump, cmdLoopSelection, cmdRemoveFades, cmdTempo, cmdRampTempo, cmdRemoveTempo, cmdMeter, cmdRemoveMeter, cmdMakeUnique, cmdSplitStereo, cmdDetectChords, cmdFitChords, cmdDetectSelectedChords, cmdConsolidate, cmdSeparateRange, cmdEditInPlugin, cmdNotesFromPlugin, cmdColourBase = 100, cmdFadeShapeBase = 500,
                   cmdToggleLoop = 39,   // UISCALE-10: the loop strip's "Loop on / Loop off", which used to borrow cmdJump
                   cmdWarp = 40, cmdAddWarp, cmdRemoveWarp, cmdDetectTransients, cmdQuantizeAudio, cmdDisableWarp, cmdRebuildWarp, cmdLiveRepitch, cmdCachedWarp, cmdLiveStretch, cmdStretch, cmdStretchHalf, cmdQuickSampleSource, cmdQuickGranularSource, cmdQuickResynthesisSource, cmdClipPitch, cmdExtractAudioGroove, cmdLiveBeats, cmdLiveTexture, cmdLiveComplex = 60 /* WARP-04: 59 is cmdLockMarker */, cmdLiveSlices = 61, cmdLiveCycles = 62, cmdLoopParts = 90, cmdSeparateClip = 91,
                   cmdQuickSliceBase = 6000, cmdGrooveAudioBase = 9000, cmdGrooveStrengthBase = 9100, cmdGrooveHumanizeBase = 9200,   // PARITY-29: one item per Groove Pool entry
                   cmdArm = 200, cmdFreeze = 201, cmdUnfreeze = 202, cmdTakeLanes = 203, cmdPlayTake = 204, cmdPlayTakeLoop = 205, cmdForgetTake = 206, cmdFlatten = 207, cmdFollowChords = 208,
                   cmdFolderNew = 220, cmdFolderAddAbove, cmdFolderLeave, cmdFolderToggle, cmdFolderRename, cmdFolderLink, cmdFolderDissolve,
                   cmdVersionNew = 230, cmdVersionRename, cmdVersionDelete, cmdPlaylistLanes = 234, cmdVersionBase = 240,
                   cmdEnvelopeVolume = 260, cmdEnvelopePan, cmdEnvelopeVelocity, cmdEnvelopeCc, cmdEnvelopeRemove,
                   cmdTrackNotes = 290, cmdMarkerNote, cmdNoteListBase = 12000, cmdLockMarker = 59 /* UISCALE-12: was 291, the same as cmdMarkerNote */, cmdShowTimecode = 292, cmdStartTimecode, cmdLoadVideo, cmdVideoHere, cmdShowVideo, cmdRemoveVideo, cmdExportVideo, cmdAddHitPoint, cmdFrameRateBase = 310,
                   cmdEnvelopeLoopBase = 270,   // five repeat lengths each for volume, pan, velocity, cc (20 ids)
                   cmdRecordModeBase = 213,   // three menu rows: automatic, notes, audio (MIDI-02)
                   cmdMonitorBase = 210, cmdInputMonoBase = 300, cmdInputStereoBase = 400,
                   cmdMidiSourceBase = 600, cmdMidiChannelBase = 620, cmdInternalBase = 1000,
                   cmdRampShapeBase = 11000,   // PARITY-24 part 3: one per tempo_ramp::Shape
                   cmdEnvelopeCcBase = 20000, cmdEnvelopeCcOther = 20200 };   // PARITY-18: one per controller number
};

// Where the Song commands sit in a list shared with the application's own commands (the shortcut catalog,
// the palette's rows): their number plus this. The timeline's own registry uses the plain numbers.
inline constexpr int songNumberBase = 200000;
inline constexpr bool isSongNumber(int number) noexcept { return number > songNumberBase && number < songNumberBase + 30000; }

// The choices some menus list, with the text each shows.
inline constexpr std::array<std::pair<std::int64_t, const char*>, 5> songEnvelopeLoops{{{0, "Follow the clip"},
    {960, "Every beat"}, {3840, "Every bar"}, {7680, "Every 2 bars"}, {15360, "Every 4 bars"}}};   // ticks; a bar is 3840
inline constexpr std::array<std::pair<int, const char*>, 8> songEnvelopeControllers{{{1, "Mod wheel"}, {2, "Breath"}, {7, "Volume"},
    {10, "Pan"}, {11, "Expression"}, {64, "Sustain"}, {71, "Resonance"}, {74, "Brightness"}}};
inline constexpr std::array<int, 5> songGrooveLevels{0, 25, 50, 75, 100};   // the Strength and Humanize choices
inline constexpr std::array<int, 4> songQuickSlices{4, 8, 16, 99};          // 99 is "at attacks"
inline constexpr std::array<const char*, 4> songEnvelopeLoopMenus{"Volume envelope loop", "Pan envelope loop", "Velocity envelope loop", "CC envelope loop"};
inline constexpr std::array<const char*, 3> songFadeShapeMenus{"Fade-in shape", "Fade-out shape", "Crossfade shape"};
// The model's sizes, repeated here so this file needs none of it; TimelineView.h checks they still agree.
inline constexpr std::array<std::pair<const char*, const char*>, 5> songFadeCurves{{{"linear", "Linear"}, {"equalPower", "Equal power"},
    {"slow", "Slow (exponential)"}, {"fast", "Fast (logarithmic)"}, {"sCurve", "S-curve"}}};   // timeline::FadeCurve, in order
inline constexpr int songMidiPorts = 16;        // MidiInputPipe::maxSources
inline constexpr int songPlaylists = 16;        // timeline::maxVersionsPerTrack
inline constexpr int songFadeShapeNumber(int edge, int curve) noexcept { return SongIds::cmdFadeShapeBase + edge * 10 + curve; }

// What a Song command says and allows now, for whatever it would act on.
struct SongItem {
    juce::String label;                          // empty keeps the command's own label
    bool enabled{true}, ticked{false}, shown{true};
};

// The timeline behind the commands. With nothing behind them they keep their labels and do nothing.
struct SongHost {
    std::function<SongItem(int number)> item;
    std::function<void(int number)> perform;
};

// `offset` is added to every number (see songNumberBase).
inline void registerSongCommands(Registry& registry, SongHost songHost = {}, int offset = 0) {
    using N = SongIds;
    const auto host = std::make_shared<const SongHost>(std::move(songHost));
    const auto ctrl = [](int key, bool shift = false) { return Chord{key, true, shift, false}; };
    const auto plainKey = [](int key, bool shift = false) { return Chord{key, false, shift, false}; };
    const juce::String clip = "Clip", track = "Track";

    // The menu a command is under: "Song", "Song > Clip", "Song > Clip > Warp mode".
    const auto under = [](juce::String path) -> std::function<juce::String()> {
        return [path] { return path.isEmpty() ? locale::tr(locale::Id::viewSong) : locale::tr(locale::Id::viewSong) + " > " + path; };
    };
    const auto add = [&](const juce::String& name, int number, const juce::String& label, const juce::String& menu, std::vector<Chord> chords = {}) {
        Command c;
        c.id = "song." + name;
        c.number = number + offset;
        c.scope = Scope::song;
        c.label = [host, number, label] {
            if (host->item) { const auto now = host->item(number).label; if (now.isNotEmpty()) return now; }
            return label;
        };
        c.title = [label] { return label; };
        c.category = under(menu);
        c.isEnabled = [host, number] { return !host->item || host->item(number).enabled; };
        c.isTicked = [host, number] { return host->item && host->item(number).ticked; };
        c.isVisible = [host, number] { return !host->item || host->item(number).shown; };
        c.action = [host, number] { if (host->perform) host->perform(number); };
        // These keys always reached the timeline, which refuses by itself (with a hint) when it has to.
        c.keyIgnoresEnabled = !chords.empty();
        c.shortcuts = std::move(chords);
        registry.add(std::move(c));
    };

    // Song: what the play position and the selection are enough for
    add("paste", N::cmdPaste, "Paste", {}, {ctrl('V')});
    add("selectAll", N::cmdSelectAll, "Select all", {}, {ctrl('A')});
    add("addMarker", N::cmdAddMarker, "Add marker here", {}, {plainKey('K')});
    add("toggleLoop", N::cmdToggleLoop, "Loop on or off", {}, {plainKey('L')});
    add("loopSelection", N::cmdLoopSelection, "Loop the selected clips", {}, {plainKey('L', true)});

    // Clip
    add("split", N::cmdSplit, "Split at play position", clip, {plainKey('S'), ctrl('E')});
    add("mute", N::cmdMute, "Mute", clip, {plainKey('M')});
    add("slipLeft", N::cmdSlipLeft, "Slip source left", clip);
    add("slipRight", N::cmdSlipRight, "Slip source right", clip);
    add("loopSource", N::cmdSourceLoop, "Loop source", clip);
    add("reverse", N::cmdReverse, "Reverse", clip);
    add("normalize", N::cmdNormalize, "Normalize", clip);
    add("envelope.volume", N::cmdEnvelopeVolume, "Edit volume envelope", clip);
    add("envelope.pan", N::cmdEnvelopePan, "Edit pan envelope", clip);
    add("envelope.velocity", N::cmdEnvelopeVelocity, "Edit velocity envelope", clip);
    for (const auto& [controller, name] : songEnvelopeControllers)
        add("envelope.cc." + juce::String(controller), N::cmdEnvelopeCcBase + controller, "CC" + juce::String(controller) + " " + name, clip + " > Edit CC envelope");
    add("envelope.cc.other", N::cmdEnvelopeCcOther, "Other controller...", clip + " > Edit CC envelope");
    static constexpr std::array<const char*, 4> envelopeNames{"volume", "pan", "velocity", "cc"};
    for (std::size_t which = 0; which < envelopeNames.size(); ++which)
        for (std::size_t i = 0; i < songEnvelopeLoops.size(); ++i)
            add(juce::String("envelope.") + envelopeNames[which] + ".loop." + juce::String(static_cast<int>(i)),
                N::cmdEnvelopeLoopBase + static_cast<int>(which * songEnvelopeLoops.size() + i), songEnvelopeLoops[i].second,
                clip + " > " + songEnvelopeLoopMenus[which]);
    add("envelope.remove", N::cmdEnvelopeRemove, "Remove envelopes", clip);
    add("quickSample", N::cmdQuickSampleSource, "Quick sample source to Channel Rack", clip);
    add("quickGranular", N::cmdQuickGranularSource, "Quick granular sample source to Channel Rack", clip);
    add("quickResynthesis", N::cmdQuickResynthesisSource, "Quick resynthesis of source to Channel Rack", clip);
    for (const int slices : songQuickSlices)
        add("quickSlice." + juce::String(slices), N::cmdQuickSliceBase + slices,
            slices == 99 ? juce::String("At attacks (finds them first)") : "Into " + juce::String(slices) + " channels",
            clip + " > Quick slice source to Channel Rack");
    add("multisample", N::cmdQuickSliceBase, "Multisample the selected clips to Channel Rack", clip);
    add("pitch", N::cmdClipPitch, "Transpose and detune...", clip);
    add("stretchDouble", N::cmdStretch, "Stretch to double length", clip);
    add("stretchHalf", N::cmdStretchHalf, "Stretch to half length", clip);
    add("warp.enable", N::cmdWarp, "Enable warp (fit source to region)", clip);
    const auto warpMode = clip + " > Warp mode";
    add("warp.pitchPreserving", N::cmdCachedWarp, "Pitch-preserving", warpMode);
    add("warp.repitch", N::cmdLiveRepitch, "Live Re-Pitch", warpMode);
    add("warp.tones", N::cmdLiveStretch, "Live Stretch: Tones (keeps pitch, follows tempo live)", warpMode);
    add("warp.beats", N::cmdLiveBeats, "Live Stretch: Beats (keeps attacks sharp)", warpMode);
    add("warp.texture", N::cmdLiveTexture, "Live Stretch: Texture (smooth, for pads and ambience)", warpMode);
    add("warp.complex", N::cmdLiveComplex, "Live Stretch: Complex (full mixes, keeps voices natural)", warpMode);
    add("warp.slices", N::cmdLiveSlices, "Live Slices (drums: every attack left untouched)", warpMode);
    add("warp.cycles", N::cmdLiveCycles, "Live Cycles (the grainy stretch of a hardware sampler)", warpMode);
    add("warp.addMarker", N::cmdAddWarp, "Add warp marker here", clip);
    add("warp.removeMarker", N::cmdRemoveWarp, "Remove warp marker", clip);
    add("warp.detectTransients", N::cmdDetectTransients, "Detect transients as warp markers", clip);
    add("warp.quantize", N::cmdQuantizeAudio, "Quantize audio to grid (from transients)", clip);
    for (std::size_t i = 0; i < songGrooveLevels.size(); ++i) {
        const auto percent = juce::String(songGrooveLevels[i]);
        add("groove.strength." + percent, N::cmdGrooveStrengthBase + static_cast<int>(i), percent + "%",
            clip + " > Groove audio (from transients) > Strength (how far transients move to the groove)");
        add("groove.humanize." + percent, N::cmdGrooveHumanizeBase + static_cast<int>(i), percent + "%",
            clip + " > Groove audio (from transients) > Humanize (random shift, up to 30 ticks)");
    }
    add("groove.extract", N::cmdExtractAudioGroove, "Extract groove from audio to Groove Pool", clip);
    add("warp.disable", N::cmdDisableWarp, "Disable warp", clip);
    add("warp.rebuild", N::cmdRebuildWarp, "Rebuild edited audio", clip);
    add("fade", N::cmdFade, "Fade in and out", clip);
    add("crossfade", N::cmdCrossfade, "Crossfade", clip);
    add("removeFades", N::cmdRemoveFades, "Remove fades", clip);
    static constexpr std::array<const char*, 3> edgeNames{"in", "out", "crossfade"};
    for (int edge = 0; edge < static_cast<int>(edgeNames.size()); ++edge)
        for (int curve = 0; curve < static_cast<int>(songFadeCurves.size()); ++curve)
            add(juce::String("fadeShape.") + edgeNames[static_cast<std::size_t>(edge)] + "." + songFadeCurves[static_cast<std::size_t>(curve)].first,
                songFadeShapeNumber(edge, curve), songFadeCurves[static_cast<std::size_t>(curve)].second,
                clip + " > " + songFadeShapeMenus[static_cast<std::size_t>(edge)]);
    add("consolidate", N::cmdConsolidate, "Consolidate clips (Ctrl+J)", clip);
    add("splitStereo", N::cmdSplitStereo, "Split stereo into two mono tracks", clip);
    add("separateStems", N::cmdSeparateClip, "Separate stems into tracks", clip);
    add("duplicate", N::cmdDuplicate, "Duplicate", clip, {ctrl('D')});
    add("copy", N::cmdCopy, "Copy", clip, {ctrl('C')});
    add("cut", N::cmdCut, "Cut", clip, {ctrl('X')});
    add("delete", N::cmdDelete, "Delete", clip);
    add("group", N::cmdGroup, "Group", clip, {ctrl('G')});
    add("ungroup", N::cmdUngroup, "Ungroup", clip, {ctrl('G', true)});
    add("open", N::cmdOpen, "Open clip", clip);
    add("editInPlugin", N::cmdEditInPlugin, "Edit in ARA plug-in", clip);
    add("notesFromPlugin", N::cmdNotesFromPlugin, "Notes from the plug-in to a new MIDI track", clip);
    add("makeUnique", N::cmdMakeUnique, "Make this placement unique", clip);
    add("detectChords", N::cmdDetectChords, "Detect chords into the chord track", clip);
    add("fitChords", N::cmdFitChords, "Fit notes to the chord track", clip);
    add("loopParts", N::cmdLoopParts, "Make backing from this loop", clip);
    add("detectSelectedChords", N::cmdDetectSelectedChords, "Detect chords from selected clips", clip);

    // Track
    add("track.arm", N::cmdArm, "Arm for recording", track);
    add("track.freeze", N::cmdFreeze, "Freeze track (render audio)", track);
    add("track.unfreeze", N::cmdUnfreeze, "Unfreeze track", track);
    add("track.flatten", N::cmdFlatten, "Flatten frozen track", track);
    const auto monitor = track + " > Monitor input";
    add("track.monitor.auto", N::cmdMonitorBase + 0, "Auto (while armed)", monitor);
    add("track.monitor.in", N::cmdMonitorBase + 1, "In (always)", monitor);
    add("track.monitor.off", N::cmdMonitorBase + 2, "Off", monitor);
    add("track.midiPort.any", N::cmdMidiSourceBase, "Any enabled port", track + " > MIDI input port");
    for (int source = 0; source < songMidiPorts; ++source)
        add("track.midiPort." + juce::String(source + 1), N::cmdMidiSourceBase + source + 1, "Enabled port " + juce::String(source + 1), track + " > MIDI input port");
    add("track.midiChannel.any", N::cmdMidiChannelBase, "Any channel", track + " > MIDI input channel");
    for (int channel = 1; channel <= 16; ++channel)
        add("track.midiChannel." + juce::String(channel), N::cmdMidiChannelBase + channel, "Channel " + juce::String(channel), track + " > MIDI input channel");
    add("track.folder.new", N::cmdFolderNew, "Start a folder with this track", track);
    add("track.folder.addAbove", N::cmdFolderAddAbove, "Add this track to the folder above", track);
    add("track.folder.toggle", N::cmdFolderToggle, "Collapse folder", track);
    add("track.folder.rename", N::cmdFolderRename, "Rename folder...", track);
    add("track.folder.leave", N::cmdFolderLeave, "Take this track out of its folder", track);
    add("track.folder.link", N::cmdFolderLink, "Link plugin parameters", track);
    add("track.folder.dissolve", N::cmdFolderDissolve, "Dissolve folder", track);
    for (int playlist = 0; playlist < songPlaylists; ++playlist)
        add("track.playlist." + juce::String(playlist + 1), N::cmdVersionBase + playlist, "Play playlist " + juce::String(playlist + 1), track);
    add("track.playlist.new", N::cmdVersionNew, "New playlist of this track", track);
    add("track.playlist.rename", N::cmdVersionRename, "Rename playlist...", track);
    add("track.playlist.delete", N::cmdVersionDelete, "Delete this playlist", track);
    add("track.playlistLanes", N::cmdPlaylistLanes, "Show playlist lanes", track);
    add("track.notes", N::cmdTrackNotes, "Notes...", track);
    add("track.followChords", N::cmdFollowChords, "Follow the chord track", track);
    add("track.takeLanes", N::cmdTakeLanes, "Show take lanes", track);
}

} // namespace alien::commands

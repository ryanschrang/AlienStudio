# Alien Studio: what is finished in code

*Generated 2026-12-22 by `python tools/roadmap_status.py`. Do not edit by hand; edit the docs it reads, or `docs/roadmap_status_overrides.json`, and run the tool again.*

**Finished in code** means the implementation and its automated tests exist. A listening, hardware or display check that is still waiting on you is shown as an *owner check*, never as unfinished code. 52 change notes that are not yet folded into ROADMAP.md are already counted here.

## At a glance

| Area | Finished in code | Partly done | Not started |
| --- | --- | --- | --- |
| Tier 1 workstreams (12) | 12 | 0 | 0 |
| Tier 2 workstreams (5) | 5 | 0 | 0 |
| Feature checklist (116) | 100 | 11 | 5 |
| FL / Ableton parity backlog (43) | 36 | 6 | 1 |

## Tier 1: DAW foundation

| Workstream | State | Code still to do | Owner checks waiting |
| --- | --- | --- | --- |
| T1-01 Tempo and time-signature map | Finished in code | a Session scene tempo trigger is still a whole number; a tempo ramp can be curved (PARITY-24 slice 3): "Ramp tempo from the cursor to here" on the Song ruler is a submenu of Straight, Ease in, Ease out and S-curve, still...; the dialog is not tried by hand and a real model is still not run | Windows listening pending; no listening check yet; no listening check yet; +1 more in the full status |
| T1-02 Command Engine | Finished in code | None (TIER1_CODE_AUDIT.md (2026-11-30) records Tier 1's audited code work as done) | CommandEngineTests build and physical MIDI hardware checks remain pending; multi-port MIDI input delivery and undoable per-track source/channel filters, saved in format 74 (multi-track take capture and physical controller checks pending) |
| T1-03 One clip/pattern model shared by Create, Perform and Arrange | Finished in code | None listed | Windows cross-view acceptance remains |
| T1-04 Universal tracks and higher limits | Finished in code | supported limits still 16 tracks / 32 scenes until E releases a profile | Audio interface (ASIO), a second machine and hands-on use of a 32-track grid pending; releasing the 32/64 profile is a decision |
| T1-05 Mixer routing: groups, buses, sidechain, flexible returns | Finished in code | None (direct track outputs and track Cue/PFL are merged (#726, #770, #725); the roadmap text still lists them as pending) | Windows listening checks remain; Windows listening pending |
| T1-06 Piano Roll V1 completion | Finished in code | a note-off under the pedal (value 64 or more) keeps sounding until it lifts, and a key still held when the pedal lifts is not cut | Windows listening and manual checks pending |
| T1-07 Recording completion | Finished in code | None (loop-pass recording (#107), take lanes (#121), audio clip envelopes (#837), MIDI volume/pan + envelope loops (#844), Song MIDI velocity and CC1 envelopes (#881, format 124), Session MIDI clip envelopes (#913, format 129) and linked automation stamps (this PR, format 135: a clip pool in the project, a stamp that remembers where it was written, one clip edit rewriting every stamp; CommandEngineTests and SessionProjectTests). The Windows listening checks are the owner's and do not count against the code.) | Windows listening checks pending |
| T1-08 Audio editing completion | Finished in code | None listed | Windows listening/quality checks pending; no listening check yet |
| T1-09 Plugin reliability and coverage | Finished in code | CLAP/ARA still open under PARITY-38; Device UMP I/O, SysEx7/8, clip events and high-res plugin delivery remain pending; Clip events, general SysEx and MIDI 2.0 UMP remain pending; +9 more in the full status | Windows and commercial-plugin checks NOT RUN; Hardware MIDI 2.0 checks NOT RUN; Hardware and VST3 checks pending; +2 more in the full status |
| T1-10 Browser for samples, presets and plugins | Finished in code | a tempo change while a matched preview is rendering or still sounding now renders it again at the new tempo (it restarts from the sample's start, on the next beat while...; REX still not covered | tested against the real test VST3, a Windows check with real plugins pending; stopped/unmatched previews remain immediate (claim #373), with Windows listening pending; Sample browser, drag/drop, preview and audio analysis accept FLAC, AIFF, AIF and OGG alongside WAV and MP3 through src/AudioImportFormats.h (Windows checks pending); +1 more in the full status |
| T1-11 UI and workspace | Finished in code | editors and most panels still English; collapsible track folders, per-track heights and track playlists are not done; project format 123 saves them as `playlists` (format 110–122 `versions` still open); +3 more in the full status | physical multi-monitor/DPI checks pending; Windows visual check pending); Windows 11 visual/DPI check pending); +1 more in the full status |
| T1-12 Windows hardware verification | Finished in code | None (this is the owner-run hardware qualification track, not unimplemented code) | This is the testing workstream: needs people with audio interfaces, MIDI controllers and plugins |

## Tier 2: what makes Alien Studio competitive

| Workstream | State | Code still to do | Owner checks waiting |
| --- | --- | --- | --- |
| T2-01 Integrated sampler: audio clip -> quick sample -> slice -> multisample -> granular/resynthesis, one audio object throughout (Milestone G) | Finished in code | None (PR 784 adds quick slice, slice at attacks and multisample from clips; SessionViewTests, ChannelRackViewTests, TimelineViewTests and CommandEngineTests pass) | frames no format change, Windows listening pending); granular playback of a sample channel: windowed grains from a chosen position while a note is held, with grain length, density and spray (format 42, Windows listening...; Additive resynthesis of a sample channel: the pitch and first 32 harmonics measured at a chosen position, played as sine waves at any note while it is held (format 46,...; +5 more in the full status |
| T2-02 Instrument and effect racks with macros; remaining stock effects | Finished in code | None (Beat Repeat (beatrepeat) and Grain Delay (graindelay) stock effects are in code (StockDspTests + StockEffectsTests). SF2: reader and player (src/Sf2.h, Sf2Tests), and a Channel Rack channel plays a loaded .sf2's first preset (RackEngineTests, AudioClipImportTests; docs/SF2_DESIGN.md); the preset is chosen per channel (SetRackChannelSoundFontPreset, format 136, channel menu picker; CommandEngineTests). Racks and macros are in code, Windows listening pending.) | eight macros per track, bus, return and master rack, each moving mapped plugin parameters across their own ranges (RACK-01 part 1, format 40, Windows listening pending); a Song automation lane per macro, played by moving the mapped parameters (RACK-01 part 2, format 41, Windows listening pending); FX rack presets save a rack's effects and macros to a file and load them in place of another rack's in one Undo step (no format change, Windows check pending); +22 more in the full status |
| T2-03 Mixing and mastering environment | Finished in code | None (mastering chain, Analyse and master, reference track, meters and loudness-target export (#990, #1006, #1008); CommandEngineTests, SessionProjectTests, PluginPanelTests, ExportFormatTests. Windows listening and display checks are the owner's.) | **Add mastering chain** on Master FX appends a gentle, editable EQ, compressor and limiter preset as one Undo step (#298, no format change, Windows listening pending); **Analyse and master** renders the Song without Master FX, measures integrated loudness, true peak and a four-band tonal balance, and adds the same chain with small...; a target chooser beside it picks the loudness and balance: streaming -14, pop and electronic -9, hip-hop -10, rock -11, acoustic -18 or speech -16 LUFS, each a broad...; +10 more in the full status |
| T2-04 Chord and arrangement system: chord track, project-wide scale, arrangement sections (Milestone H foundation) | Finished in code | None (Project key and scale (format 34), Song sections (format 35) and the chord track (format 36), plus later arrangement commands with no format change, are in code. SongSectionMoveCommandTests, SongSectionCopyCommandTests, SongSectionSwapCommandTests, SongChordViewTests, TimelineViewTests, SessionProjectTests and PianoRollProcessingTests cover them. Windows listening and DPI checks do not keep this at part. The global row-height sentence on the roadmap row is PARITY-32.) | a section moves with its clips to the playhead (#309, no format change, Windows check pending); a section is copied with its clips to the playhead (`CopySongSection`, no format change, Windows check pending); two sections swap places with their clips (`SwapSongSections`, no format change, Windows check pending); +5 more in the full status |
| T2-05 Live performance: follow actions, scene capture, record performance to the Song, controller mapping, crossfader, live looping (Milestone F) | Finished in code | None (Crossfader persistence (#791, format 101), crossfader MIDI Learn (#792) and probabilistic A/B scene follow actions (PR #812, format 102) complete T2-05 in code; CommandEngineTests, SessionProjectTests, MixerRoutingTests, ControlSurfaceTests and SessionViewTests pass) | Record performance to the Song: Record to Song in Session notes what each track plays and, when stopped, places each stretch as a Song clip of its Session cell after...; Scene follow actions: after 1 to 64 bars a scene launches the next, previous, first, last or any other scene, or stops every clip, starting exactly on the bar (format...; no Windows check yet; +10 more in the full status |

## Professional-adoption gaps (P0, from the competitive audit)

| Workstream | State | Where it lives |
| --- | --- | --- |
| WS-1: MIDI output and external instruments | Finished in code | MidiOutputTarget.h, MidiOutputEngine.h (pipe), MidiOutputDeviceManager.h, MidiOutputPanel.h; SetTrackMidiOutput, SetTrackMidiOutputOptions |
| WS-2: Synchronisation | Finished in code | ExternalSyncEngine.h, MidiClockSync.h (in and out), MtcSync.h, OscRemote.h, OscControl.h, Ableton Link in MainComponent.h; SyncSettings.h and SetSyncSource (format 132) save the source |
| WS-3: Control surfaces | Finished in code | ControllerMapping.h, ControllerDispatcher.h, MackieHui.h, ControlSurfacePanel.h; MapController, ClearControllerMapping |
| WS-4: Export options | Finished in code | ExportSettings.h, WavExport.h; SetExportSettings |
| WS-5: Automation write, latch and touch | Finished in code | Automation.h (curves, WriteMode), AutomationWriter.h; SetAutomationMode, WriteAutomationLane |

## FL Studio / Ableton parity backlog

| ID | Feature | Priority | Effort | State |
| --- | --- | --- | --- | --- |
| PARITY-01 | Recent Projects List & Custom/Default Project Templates | High | Low | #708 |
| PARITY-02 | Audio Input Auto-Enable Edge Case ((0, 2) Startup Fix) | High | Low | #724 |
| PARITY-03 | Broader Audio Import Formats (FLAC, AIFF, OGG, M4A/AAC, REX) | High | Low–Medium | FLAC, AIFF, OGG, M4A/AAC and REX1/uncompressed RX2 import (#710, #832); RexImportTests. Compressed REX2 and .rcy are refused (licensed library needed). Hand check pending. |
| PARITY-04 | Piano Roll Vertical Zoom, Triplet/Fine/Free Snap & High-Res Expression | High | Low–Medium | #712 |
| PARITY-05 | Inline Arrangement Automation Lanes & Automation-Follows-Clips | High | Medium | #779, #776, #772 |
| PARITY-06 | Arbitrary MIDI CC Lanes in Piano Roll (CC1, CC64, CC11, Pitch Bend) | High | Medium | CC, pitch-bend, pressure and program lanes, line and step drawing (#1011), points follow note edits (#1007), CC 7/11 ramp (#1013); PianoRollSequenceTests, PianoRollPitchViewTests, SynthEngineTests. Listening check pending. |
| PARITY-07 | Consolidate Selection / Render-in-Place & Freeze-to-Flatten | High | Medium | #732, #733 |
| PARITY-08 | Non-Destructive Per-Clip Pitch Transpose, Fine Detune & Formants | High | Medium | #730, #734 |
| PARITY-09 | Per-Track Real-Time MIDI Effect Chains (MIDI FX Rack) | High | Medium | #738, #741, #742 |
| PARITY-10 | Simultaneous Multi-Device MIDI Input & Per-Track MIDI Input Routing | High | Medium | #718 |
| PARITY-11 | Arbitrary Bus-to-Bus / Track Routing, Resampling & VCA / Link Faders | High | Medium | #755, #756, #757 |
| PARITY-12 | Sample Library Collections, Tags, Multi-Folder Watch & Similarity | High | Medium–High | #727 |
| PARITY-13 | Multi-Output Audio Interface Routing & Cue / Headphone Bus | High | Medium | #725, #726 |
| PARITY-14 | Raising Project Caps (16 Tracks, 32 Scenes, 1,024 Notes, 1,024 Regions) | High | Medium–High | #752 (32 tracks, 64 scenes), #748 (4,096 regions); notes capped at 2,048 in source |
| PARITY-15 | Interactive Patch Editor for Built-In Synths & User Synth Presets | High | High | Filter resonance and envelope, two LFOs, a modulation matrix, drive, bit crush and chorus, MIDI learn and automation of synth settings (cutoff, resonance, filter envelope, drive, bit crush, chorus) are in (SynthEngineTests, PresetBrowserTests, ProjectSettingCommandTests, CommandEngineTests, SessionViewTests, AutomationWriterTests, TimelineViewTests). Not heard in the app or tried with hardware; Windows hand check pending. |
| PARITY-16 | Real-Time Elastic Audio Warping, Stretch Modes & Edge-Drag Stretch | High | High | #834 drag a Song clip's edge to stretch it; #921 Live Stretch (WARP-04, format 128) plays decoded audio pitch-preserving in real time, following tempo and marker edits; this change adds the Beats (short windows) and Texture (long windows) modes beside Tones, and Live Stretch of streamed audio through a disk window the engine keeps loaded (LiveStretchTests, StreamWindowTests, SessionProjectTests, TimelinePlaybackTests, CommandEngineTests). How each mode sounds, and long streamed files at full load, are not yet checked by ear. |
| PARITY-17 | Multi-Pad Drum Rack (16–128 Pads, Per-Pad FX/Sends/Choke/Vel Layers) | High | High | #750, #754, #762, #765, #773, #781; #788 (VST3 effects in pad slots) is open |
| PARITY-18 | Reusable Automation Clips (FL) & Per-Clip Modulation Envelopes (Live) | High | High | reusable automation clips, Song and Session clip envelopes, linked stamps with a clip pool (#974), CC envelope controller picker (#992); CommandEngineTests, SessionProjectTests. Hand check pending. |
| PARITY-19 | External Clock & Network Sync (Ableton Link, MIDI Clock In/Out, MTC, OSC) | High | High | #827 and #877 OSC in/out and settings; #892 OSC clock; #905 and #1001 custom addresses; #1014 and #1016 Ableton Link; #1019 MIDI Time Code output; #1023 clock and timecode switches and a stopped timecode locate (ExternalSyncTests, CommandEngineTests, ToneEngineTests, MidiOutputTests, OscControlTests). Not tried with a real Link peer, OSC app or MTC hardware. |
| PARITY-20 | Multi-Output Instrument Plugin Routing (Separate Mixer Channels) | High | High | #758 |
| PARITY-21 | Bidirectional Control Surfaces (MCU/HUI/Push/FLkey) & Curve/Relative Learn | High | High | #707, #720, #722, #774, #775, #1025: MCU, HUI, FLkey, Launchpad X, Push 2 (clips and scenes), learn; Windows hardware checks pending, Push 1 and 3 not supported |
| PARITY-22 | Standard MIDI File Export (.mid) | Medium | Low | #711, #759 |
| PARITY-23 | Persistent Contextual Hint Bar & Global Command Palette (Ctrl+K) | Medium | Low | #719, #729 |
| PARITY-24 | Expanded Tempo Range (20–999 BPM, Fractional), Ramps, Tap Tempo & Nudge | Medium | Low–Medium | tempo 20-999 BPM, Tap tempo, nudge, straight and curved ramps, ramps drawn on the Song ruler (#997); TempoRampTests. Hand check pending. |
| PARITY-25 | Per-Slot Host Dry/Wet Mix Knob & Dynamic FX Slot Limit (>8 Slots) | Medium | Low–Medium | #753 host Dry/Wet; this PR lifts the eight-slot ceiling to 32 per rack (project format 103, slot numbers 23 to 46 for FX 9 to 32 so older bindings keep their numbers) with PluginRuntimeTests (slot mapping, a twelve-effect rack processes without allocating), SessionProjectTests (32 FX round-trip, format 102 refuses more than eight) and the DeviceCommand limit test. Windows listening and CPU checks with a long chain not run. |
| PARITY-26 | Console Channel-Strip Utilities (Polarity Invert, Split Stereo Pan, Delay) | Medium | Low–Medium | #770 polarity, width, split pan and Cue/PFL; per-track delay of ±500 ms in ms or samples on each Session strip, a negative delay holding the other Session tracks back (format 150; MixerRoutingTests, SessionProjectTests). Delay by ear not yet checked. |
| PARITY-27 | Dedicated External Instrument & Hardware Audio Insert Devices (+ Ping) | Medium | Medium | #713, #715 |
| PARITY-28 | Channel Rack Per-Channel Sampler Controls (AHDSR/Loop/Filter) & Split | Medium | Medium | #743, #744, #749 |
| PARITY-29 | Groove Pool, Groove Extraction & Non-Destructive Humanization | Medium | Medium | groove pool from MIDI, .agr and audio, live clip groove, and groove on warped audio clips (#968) with Strength and Humanize choices in the Groove audio menu (groove::applyToWarp strength/humanize; SongWarpCommandTests). Nothing is left unbuilt in code. Not verified: the menu and the audible result in the running app (CI compiles the menu), Windows listening. |
| PARITY-30 | FL-Style Slide/Porta Notes, Note Colour Groups & Velocity Deviation | Medium | Medium | #740 |
| PARITY-31 | Advanced Session Clip Launch Modes (Gate/Toggle/Legato/Scene BPM & Follow) | Medium | Medium | #768, #769, #771 |
| PARITY-32 | Resizable Track Heights, Collapsible Track Folders & Track Playlists/Versions | Medium | Medium | Collapsed track folders fold in the Song view and the Mixer, with heights, versions and playlists; MixerRoutingTests and TrackFoldersTests cover it. Windows hand check pending. |
| PARITY-33 | Automation Draw/Transform Tools & Expanded Targets (Master/Bus/Tempo/Rack) | Medium | Medium | draw and transform tools, time skew (#951), Master, bus and return lanes (#964) and recording the faders into them (part 6; AutomationWriterTests in CommandEngineTests). Bypass, tempo and Channel Rack lanes are not built. |
| PARITY-34 | Real-Time Modulator Devices (LFO, Envelope Follower, Shaper, Peak Ctrl) | Medium | Medium | Macro LFO, envelope follower with curve and threshold (track, return or master), note envelope, one-parameter retargeting, plus a Shaper (drawn steps on the tempo) and a formula remapper (format 155; RackMacroCommandTests, PluginAutomationPlaybackTests). The envelope follower covers the peak controller role; there is no separate Peak Ctrl device. |
| PARITY-35 | Turnkey In-Project Stem Separation Directly onto Aligned Tracks | Medium | Medium | stems to aligned tracks, under the original clip, for a selected range (#962) or replacing it (#952); StemSeparationTests. Not run with a real model. |
| PARITY-36 | Lossy Export (MP3, OGG, M4A/AAC), Mono/Metadata & Multi-Format Batch | Medium | Medium | Ogg, MP3 and M4A copies, tags, MP3 bit rate and VBR, tempo tag (#949, #966), stems with the same copies (#1038), and split-mono export (left and right channel files, this PR); ExportFormatTests. Real FFmpeg encoding not run. |
| PARITY-37 | Parallel Audio Effect Racks & Modular Signal Patching (Rack / Patcher) | Medium | High | Parallel chains, a Mid / Side split, a 2 to 4 band frequency split and a Patcher signal graph per rack (up to 16 FX and 24 connections, loop-free, latency-aligned) are in (PatcherGraphTests, CrossoverTests, ParallelChainRuntimeTests, ParallelChainCommandTests). Up to 4 connections per rack that must wait for a slower path are lined up. Not built: a drawn node-graph view (the Patcher is edited from the Parallel menu) and Patcher connections on Channel Rack channels. Not heard in the app; Windows hand check pending. |
| PARITY-38 | Additional Plugin Standards (CLAP, ARA2, VST2) & Process Sandboxing | Medium | High | AU hosting, opt-in VST3 sandbox, CLAP effect hosting (#956), CLAP instruments with note events, CLAP editors for plugins with a floating window (this PR), ARA2 design and document model (#963); SandboxPluginTests, ClapHostTests, AraDocumentModelTests. Not built: embedded CLAP GUIs, the ARA2 host (parts 2-8) and VST2; no commercial CLAP plugin was tried, so the floating window is checked only against a test plugin. |
| PARITY-39 | Note-Level Vocal Pitch/Time Editor (Newtone) & Audio/Spectral Editor (Edison) | Medium | High | Note pitch editing in a Session audio clip (#916) and note timing editing (this PR: "Edit note timing..." moves each found note up to a second earlier or later into a new clip; CommandEngineTests, SessionViewTests). Not built: vibrato and formant editing, stretching a note's length, a spectral editor. Not heard on real vocals; the dialog is compiled, not tried in the app. |
| PARITY-40 | Customizable Keymaps, Themes / Skins & Interface Scaling | Low | Medium | #731 |
| PARITY-41 | Polyphonic Aftertouch, Program Change Sequencing, SysEx & MIDI 2.0 (UMP) | Low | Medium | Key pressure (poly aftertouch) points in a clip's controller lanes, one controller number per key (format 156): they play to plug-in instruments and track MIDI output, let go when a clip stops, and round-trip through MIDI files and project save (PianoRollSequenceTests, SessionProjectTests, MidiClipExportTests). SysEx librarian and MIDI 2.0 transport are in. Not built: a lane in the Piano Roll to draw key pressure, and key pressure in the built-in synth. Windows hand check pending. |
| PARITY-42 | User-Facing Scripting Surface / Device SDK & Cloud Collaboration | Low | Medium–High | Project diff (this PR): Tools > Script Console > Compare... lists what differs between a saved project and the open one, by path (added, removed, changed; ProjectDiffTests). The script console was already in. Not built: collaboration sync and merging. The Compare button is compiled, not tried in the app. Windows hand check pending. |
| PARITY-43 | Video Track & Timecode Scoring Workflow | Low | High | not started |

The parity table's own Status column is maintained by hand and can lag behind merged work; check the pull request list before trusting an *Open* row.

## Recently merged

The 40 most recent merged pull requests, so finished work is visible even when a doc row has not caught up.

- #1052 (2026-12-23) FX-GAP: Alien Looper stock effect
- #1051 (2026-12-22) Add Alien Frequency Shifter stock effect
- #1050 (2026-12-22) Add Alien Echo stock effect (catalog index 29)
- #1049 (2026-12-23) FX-GAP: Alien Vocoder stock effect
- #1048 (2026-12-22) Add Alien Drum Bus stock effect
- #1047 (2026-12-22) PARITY-38: CLAP editors for plugins with a floating window
- #1046 (2026-12-22) PARITY-39: note timing editing for a Session audio clip
- #1045 (2026-12-22) PARITY-42: project diff in the Script Console
- #1044 (2026-12-22) PARITY-41: key pressure (poly aftertouch) in clip controller lanes
- #1043 (2026-12-22) PARITY-36: split mono export (left and right files)
- #1042 (2026-12-22) PARITY-34: Shaper and formula remapper on a rack macro
- #1041 (2026-12-22) PARITY-29: strength and humanize for Groove audio
- #1040 (2026-12-22) PARITY-32: collapsed track folders fold in the Mixer
- #1039 (2026-12-22) PARITY-33: record faders into master, return and bus lanes
- #1038 (2026-12-22) PARITY-36: stems carry the Ogg, MP3 and M4A copies
- #1037 (2026-12-22) Claude/parity 37 patcher
- #1036 (2026-12-22) PARITY-38: CLAP instruments and note events
- #1035 (2026-12-22) Claude/parity 37 mid side
- #1034 (2026-12-22) Claude/parity 37 freq split
- #1033 (2026-12-22) PARITY-16: Beats and Texture stretch modes, and Live Stretch of streamed audio
- #1032 (2026-12-22) PARITY-26: per-track delay in ms or samples
- #1031 (2026-12-22) UI: theme the title bar of every pop-up window
- #1030 (2026-12-21) PARITY-15: automation of built-in synth settings
- #1029 (2026-12-21) PARITY-15: MIDI learn of built-in synth settings
- #1028 (2026-12-21) PARITY-15: drive, bit crush and chorus on the built-in synth
- #1027 (2026-12-21) CI-DJ-INSTALLER: Restore Windows Release test grouping
- #1026 (2026-12-21) PARITY-15: two LFOs and a modulation matrix on the built-in synth
- #1025 (2026-12-21) PARITY-21: Ableton Push 2 surface profile (clips and scenes)
- #1024 (2026-12-21) PARITY-06: controller points follow notes in multi-clip editing
- #1023 (2026-12-21) PARITY-19: MIDI clock and timecode switches, stopped timecode locate
- #1022 (2026-12-21) PARITY-15: filter resonance and filter envelope on the built-in synth
- #1021 (2026-12-21) Docs: parity backlog statuses checked against code
- #1020 (2026-12-21) Docs: status files for work finished in code, and owner testing list
- #1019 (2026-12-21) PARITY-19: MIDI Time Code output
- #1018 (2026-12-21) BROWSE-01: EDM and pop samples, loops, MIDI clips and synth presets for the Starter Pack
- #1017 (2026-12-21) PROD-01: fast step editing and labelled pitch lane in the Channel Rack
- #1016 (2026-12-21) PARITY-19: Ableton Link keeps Song mode steady and allows for output latency
- #1015 (2026-12-21) PROD-05: multi-clip edits keep each clip's lanes, envelopes and groove
- #1014 (2026-12-21) PARITY-19: Ableton Link sends tempo and play/stop, not only follows
- #1013 (2026-12-21) PARITY-06: smooth CC7 and CC11 gain changes in the built-in synth

## Open pull requests


## AI assistant (AI-01, not scheduled)

Status in the checklist: Planned (plan in AI_ASSISTANT_PLAN.md, Milestone J, after Tier 1). The assistant itself is not built; these are the four capability groups a DAW assistant is expected to cover, and what already exists underneath each.

| Capability group | What it means | Already in code |
| --- | --- | --- |
| Natural-language and voice commands | Create tracks, rename or colour channels, mute and solo, set levels, move clips, add plug-ins or presets by typing or speaking. | The Command Engine (one named, undoable command per operation) and the script console are the surface an assistant would drive. |
| Session awareness and questions | Answer what is in the project (track count, tempo, key, active plug-ins) and give workflow advice in context. | The project document, project key/scale and tempo map are queryable; nothing turns them into answers yet. |
| MIDI, loops and arrangement generation | Chord progressions, basslines, drum patterns and multi-track starters from a prompt or from existing tracks. | Chord and scale tools (T2-04), drum and groove generators, Euclidean patterns and the Song structure already exist and produce undoable edits. |
| Mixing, mastering and clean-up | Starting EQ, compression and mastering moves, stem separation, vocal tuning, noise and artifact clean-up. | Mastering chain and reference track (T2-03), pitch correction, stem export and the mixer commands exist; stem separation and noise clean-up do not. |

## Competitive audit gaps (2026-12-06)

Gap ids from COMPETITIVE_AUDIT.md, listed so nothing in the audit is lost. Its tables do not carry a status; see the P0 and parity sections above for what has been started.

- **A1** No MIDI output or external-instrument tracks. MIDI is input-only.
- **A2** No synchronisation: no Ableton Link, MIDI clock, MTC/SMPTE or OSC
- **A3** Control surfaces limited to one keyboard profile and five scene actions
- **A4** VST3-only hosting; no CLAP, AU or ARA
- **A5** Export is fixed at 48 kHz stereo, 24-bit or 32-bit float WAV
- **A6** Import is WAV and MP3 only
- **A7** Automation is point-edit and read only; two curve shapes
- **B1** No arbitrary MIDI CC lanes; the note lane offers velocity and MPE only
- **B2** No per-track MIDI FX chain; MIDI learn is limited to scene actions
- **B3** No humanise and no groove pool (the existing "groove" feature is drum-pattern import)
- **B4** No track folders, VCA faders, track versions or playlists
- **B5** No cue mixes, talkback or hardware inserts
- **B6** Plugin I/O is stereo-only; extra buses are switched off
- **B7** No plugin sandbox; faults are contained in-process
- **B8** Hard caps of 16 tracks and 32 scenes
- **B9** No MIDI file export, batch export or render-in-place
- **B10** Audio device is opened as 0 in / 2 out
- **C1** No notation or MusicXML
- **C2** No video or timecode sync
- **C3** No surround or Atmos
- **C4** No per-note pitch/time editing, spectral repair, audio quantise or drum replacement
- **C5** No AAF/OMF/DDP interchange
- **C6** Limited accessibility, localisation, custom keymaps and themes
- **C7** No user-facing scripting UI (the command engine is internal)
- **C8** No AI assistance, collaboration or cloud sync
- **C9** No sample tagging or Splice-style integration
- **C10** No MIDI 2.0, poly pressure or program-change handling

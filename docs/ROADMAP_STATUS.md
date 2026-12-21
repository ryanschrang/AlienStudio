# Alien Studio: what is finished in code

*Generated 2026-12-21 by `python tools/roadmap_status.py`. Do not edit by hand; edit the docs it reads, or `docs/roadmap_status_overrides.json`, and run the tool again.*

**Finished in code** means the implementation and its automated tests exist. A listening, hardware or display check that is still waiting on you is shown as an *owner check*, never as unfinished code. 0 change notes that are not yet folded into ROADMAP.md are already counted here.

## At a glance

| Area | Finished in code | Partly done | Not started |
| --- | --- | --- | --- |
| Tier 1 workstreams (12) | 12 | 0 | 0 |
| Tier 2 workstreams (5) | 4 | 1 | 0 |
| Feature checklist (116) | 59 | 26 | 31 |
| FL / Ableton parity backlog (43) | 23 | 18 | 2 |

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
| T1-09 Plugin reliability and coverage | Finished in code | CLAP/ARA still open under PARITY-38; Device UMP I/O, SysEx7/8, clip events and high-res plugin delivery remain pending; Clip events, general SysEx and MIDI 2.0 UMP remain pending; +8 more in the full status | Windows and commercial-plugin checks NOT RUN; Hardware MIDI 2.0 checks NOT RUN; Hardware and VST3 checks pending; +2 more in the full status |
| T1-10 Browser for samples, presets and plugins | Finished in code | a tempo change while a matched preview is rendering or still sounding now renders it again at the new tempo (it restarts from the sample's start, on the next beat while...; REX still not covered | tested against the real test VST3, a Windows check with real plugins pending; stopped/unmatched previews remain immediate (claim #373), with Windows listening pending; Sample browser, drag/drop, preview and audio analysis accept FLAC, AIFF, AIF and OGG alongside WAV and MP3 through src/AudioImportFormats.h (Windows checks pending); +1 more in the full status |
| T1-11 UI and workspace | Finished in code | editors and most panels still English; collapsible track folders, per-track heights and track playlists are not done; project format 123 saves them as `playlists` (format 110–122 `versions` still open); +3 more in the full status | physical multi-monitor/DPI checks pending; Windows visual check pending); Windows 11 visual/DPI check pending); +1 more in the full status |
| T1-12 Windows hardware verification | Finished in code | None (this is the owner-run hardware qualification track, not unimplemented code) | This is the testing workstream: needs people with audio interfaces, MIDI controllers and plugins |

## Tier 2: what makes Alien Studio competitive

| Workstream | State | Code still to do | Owner checks waiting |
| --- | --- | --- | --- |
| T2-01 Integrated sampler: audio clip -> quick sample -> slice -> multisample -> granular/resynthesis, one audio object throughout (Milestone G) | Finished in code | None (PR 784 adds quick slice, slice at attacks and multisample from clips; SessionViewTests, ChannelRackViewTests, TimelineViewTests and CommandEngineTests pass) | frames no format change, Windows listening pending); granular playback of a sample channel: windowed grains from a chosen position while a note is held, with grain length, density and spray (format 42, Windows listening...; Additive resynthesis of a sample channel: the pitch and first 32 harmonics measured at a chosen position, played as sine waves at any note while it is held (format 46,...; +5 more in the full status |
| T2-02 Instrument and effect racks with macros; remaining stock effects | Finished in code | None (Beat Repeat (beatrepeat) and Grain Delay (graindelay) stock effects are in code (StockDspTests + StockEffectsTests). SF2: reader and player (src/Sf2.h, Sf2Tests), and a Channel Rack channel plays a loaded .sf2's first preset (RackEngineTests, AudioClipImportTests; docs/SF2_DESIGN.md); the preset is chosen per channel (SetRackChannelSoundFontPreset, format 136, channel menu picker; CommandEngineTests). Racks and macros are in code, Windows listening pending.) | eight macros per track, bus, return and master rack, each moving mapped plugin parameters across their own ranges (RACK-01 part 1, format 40, Windows listening pending); a Song automation lane per macro, played by moving the mapped parameters (RACK-01 part 2, format 41, Windows listening pending); FX rack presets save a rack's effects and macros to a file and load them in place of another rack's in one Undo step (no format change, Windows check pending); +18 more in the full status |
| T2-03 Mixing and mastering environment | Partly done | The row says Partial but names no specific code gap | **Add mastering chain** on Master FX appends a gentle, editable EQ, compressor and limiter preset as one Undo step (#298, no format change, Windows listening pending); **Analyse and master** renders the Song without Master FX, measures integrated loudness, true peak and a four-band tonal balance, and adds the same chain with small...; a target chooser beside it picks the loudness and balance: streaming -14, pop and electronic -9, hip-hop -10, rock -11, acoustic -18 or speech -16 LUFS, each a broad...; +9 more in the full status |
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
| PARITY-03 | Broader Audio Import Formats (FLAC, AIFF, OGG, M4A/AAC, REX) | High | Low–Medium | #710 FLAC/AIFF/OGG; #832 M4A/AAC; this PR adds REX1 (.rex) AIFF+MARK and open uncompressed RX2 fixture import + slice-to-pads bounds (RexImportTests); proprietary compressed REX2 (REX Shared Library) and .rcy remain refused — see docs/AUDIO_REX.md |
| PARITY-04 | Piano Roll Vertical Zoom, Triplet/Fine/Free Snap & High-Res Expression | High | Low–Medium | #712 |
| PARITY-05 | Inline Arrangement Automation Lanes & Automation-Follows-Clips | High | Medium | #779, #776, #772 |
| PARITY-06 | Arbitrary MIDI CC Lanes in Piano Roll (CC1, CC64, CC11, Pitch Bend) | High | Medium | #736 started the CC and pitch-bend lanes; main also has Channel Pressure and Program Change lanes, CC/pitch bend/pressure playback to plug-ins, import/export and draw tools; this slice makes the built-in synth follow CC 7 volume, CC 11 expression and the CC 64 sustain pedal. Not confirmed: ramp/step editing, linked lane edits; the built-in synth steps (no smoothing) between lane values |
| PARITY-07 | Consolidate Selection / Render-in-Place & Freeze-to-Flatten | High | Medium | #732, #733 |
| PARITY-08 | Non-Destructive Per-Clip Pitch Transpose, Fine Detune & Formants | High | Medium | #730, #734 |
| PARITY-09 | Per-Track Real-Time MIDI Effect Chains (MIDI FX Rack) | High | Medium | #738, #741, #742 |
| PARITY-10 | Simultaneous Multi-Device MIDI Input & Per-Track MIDI Input Routing | High | Medium | #718 |
| PARITY-11 | Arbitrary Bus-to-Bus / Track Routing, Resampling & VCA / Link Faders | High | Medium | #755, #756, #757 |
| PARITY-12 | Sample Library Collections, Tags, Multi-Folder Watch & Similarity | High | Medium–High | #727 |
| PARITY-13 | Multi-Output Audio Interface Routing & Cue / Headphone Bus | High | Medium | #725, #726 |
| PARITY-14 | Raising Project Caps (16 Tracks, 32 Scenes, 1,024 Notes, 1,024 Regions) | High | Medium–High | #752 (32 tracks, 64 scenes), #748 (4,096 regions); notes capped at 2,048 in source |
| PARITY-15 | Interactive Patch Editor for Built-In Synths & User Synth Presets | High | High | #739 and #746 started Edit synth and user presets; #861 adds Use preset on the live/step synth (format 119); #906 adds Use on track (format 125); #911 adds Use on rack (format 127, RackEngineTests playback/allocation; RackProjectTests and CommandEngineTests). Still open: automation, MIDI learn, and remaining editor fields including MPE, layers, additive levels, resonance, modulation matrix and internal FX. |
| PARITY-16 | Real-Time Elastic Audio Warping, Stretch Modes & Edge-Drag Stretch | High | High | #921 Live Stretch (WARP-04, format 128) plays decoded Song audio pitch-preserving in real time, following tempo and marker edits. LiveStretchTests, TimelinePlaybackTests, SessionProjectTests, TimelineTests and CommandEngineTests are covered by passing Windows Debug CI. #918 reconciles its duplicate mode with #921. Still open: long streamed sources and other live algorithms. Windows listening and full-Song device timing pending. |
| PARITY-17 | Multi-Pad Drum Rack (16–128 Pads, Per-Pad FX/Sends/Choke/Vel Layers) | High | High | #750, #754, #762, #765, #773, #781; #788 (VST3 effects in pad slots) is open |
| PARITY-18 | Reusable Automation Clips (FL) & Per-Clip Modulation Envelopes (Live) | High | High | #821 reusable AutomationClips; #837 audio volume/pan; #844 MIDI volume/pan and independent envelope length; #881 Song MIDI velocity and CC1; #913 Session MIDI velocity and CC1 source envelopes and independent loops (format 129); T1-07 adds a project clip pool and linked stamps (format 135: stamping a clip keeps the link, editing the clip rewrites every stamp as one Undo step; track and plugin lanes, not macro or MIDI effect lanes). Still open: an arbitrary CC picker for clip envelopes. |
| PARITY-19 | External Clock & Network Sync (Ableton Link, MIDI Clock In/Out, MTC, OSC) | High | High | #827 control in; #877 Settings/out/feedback; #892 Sync: OSC clock (tempo/beat/play/stop into ExternalSync); this PR adds custom address maps (OscRemote.xml <Map>, a Settings text box, osc_control::resolve before parse/parseClock) with OscControlTests for the checks, the Settings text, save/load and loopback. Still open: Ableton Link redo, full MTC, feedback on custom addresses; not tried with a real OSC app. |
| PARITY-20 | Multi-Output Instrument Plugin Routing (Separate Mixer Channels) | High | High | #758 |
| PARITY-21 | Bidirectional Control Surfaces (MCU/HUI/Push/FLkey) & Curve/Relative Learn | High | High | #707, #720, #722, #774, #775: MCU, HUI, FLkey, Launchpad X, learn; Push not confirmed |
| PARITY-22 | Standard MIDI File Export (.mid) | Medium | Low | #711, #759 |
| PARITY-23 | Persistent Contextual Hint Bar & Global Command Palette (Ctrl+K) | Medium | Low | #719, #729 |
| PARITY-24 | Expanded Tempo Range (20–999 BPM, Fractional), Ramps, Tap Tempo & Nudge | Medium | Low–Medium | slices 1 to 3 are in code. Slice 1: tempo 20-999 whole BPM, Tap tempo, nudge. Slice 2: "Ramp tempo from the cursor to here..." on the Song ruler writes a ramp as stepped tempo changes (src/TempoRamp.h), one Undo step, no format change. Slice 3: the ramp can be Straight, Ease in, Ease out or S-curve (tempo_ramp::Shape), chosen from a submenu; TempoRampTests cover the line and every curve (ends, direction, step cap, and the time each takes). A ramp drawn on the ruler is not done; not heard on Windows. |
| PARITY-25 | Per-Slot Host Dry/Wet Mix Knob & Dynamic FX Slot Limit (>8 Slots) | Medium | Low–Medium | #753 host Dry/Wet; this PR lifts the eight-slot ceiling to 32 per rack (project format 103, slot numbers 23 to 46 for FX 9 to 32 so older bindings keep their numbers) with PluginRuntimeTests (slot mapping, a twelve-effect rack processes without allocating), SessionProjectTests (32 FX round-trip, format 102 refuses more than eight) and the DeviceCommand limit test. Windows listening and CPU checks with a long chain not run. |
| PARITY-26 | Console Channel-Strip Utilities (Polarity Invert, Split Stereo Pan, Delay) | Medium | Low–Medium | #770 stereo utilities and Cue/PFL |
| PARITY-27 | Dedicated External Instrument & Hardware Audio Insert Devices (+ Ping) | Medium | Medium | #713, #715 |
| PARITY-28 | Channel Rack Per-Channel Sampler Controls (AHDSR/Loop/Filter) & Split | Medium | Medium | #743, #744, #749 |
| PARITY-29 | Groove Pool, Groove Extraction & Non-Destructive Humanization | Medium | Medium | PARITY-29 so far: Extract/Commit from MIDI, live ClipGroove, .agr files, and now extract from Session/Song audio into the Groove Pool (AudioGrooveExtract.h; onset timing + velocity accents; Commit/live reuse the MIDI Template; AudioGrooveExtractTests with fixture WAV; one-shots/no-pulse refused). Not done: grooves on audio regions (warp markers), full audio humanize; not heard on Windows. |
| PARITY-30 | FL-Style Slide/Porta Notes, Note Colour Groups & Velocity Deviation | Medium | Medium | #740 |
| PARITY-31 | Advanced Session Clip Launch Modes (Gate/Toggle/Legato/Scene BPM & Follow) | Medium | Medium | #768, #769, #771 |
| PARITY-32 | Resizable Track Heights, Collapsible Track Folders & Track Playlists/Versions | Medium | Medium | Heights (slices 1–2), collapsible folders (#833) and track versions (#836) are on main. This PR adds track playlists first slice on top of versions: format 123 `playlists` key, create/switch/rename/delete (Playlist N naming), inactive playlist lanes (view), CompTrackPlaylist to pull a range into the active arrangement; TimelineTests, SessionProjectTests, CommandEngineTests, TimelineViewTests and TimelinePlaybackTests cover save/load, comp and active-playlist playback. Still missing vs full Ableton-style: unlimited take lanes everywhere and Session-view playlists. Windows visual check not run. |
| PARITY-33 | Automation Draw/Transform Tools & Expanded Targets (Master/Bus/Tempo/Rack) | Medium | Medium | part 1 added thinning, scaling and an LFO stamp (src/AutomationTools.h). Part 2 added a Pencil toggle in the Song automation editor (automation_tools::pencil, one Undo step). Part 3 adds Flip, Reverse and Tilt to the tools menu (automation_tools::flip, reverse, tilt; one Undo step each through WriteAutomationLane), with AutomationToolsTests. Not tried by hand in the app. The extra targets (Master, bus, return, bypass, channel rack) and a time skew are not done. |
| PARITY-34 | Real-Time Modulator Devices (LFO, Envelope Follower, Shaper, Peak Ctrl) | Medium | Medium | parts 1 (#816) and 2 added an LFO and an envelope follower on each rack macro; part 3 added a response curve and threshold for the follower (MacroFollower::shape, SetMacroFollower curve and threshold, project format 107). Part 4 puts them on screen: Response curve and Threshold submenus in the macro's Envelope follower menu (choices in src/MacroFollower.h, checked by RackMacroCommandTests). The formula remapper and modulators that drive any parameter directly are not started; a follower listens to a Session track only. Windows listening and CPU checks not run. |
| PARITY-35 | Turnkey In-Project Stem Separation Directly onto Aligned Tracks | Medium | Medium | part 1 (#822): after a separation, or from File > "Add stems from a folder...", four named tracks in one Undo step with each stem WAV placed together (src/StemImportPlan.h; StemSeparationTests). Part 2 (#904): the stems can start at the Song cursor, or "Under the original clip", which mutes it. Part 3 (#952): "Replace the original clip" deletes it instead (one Undo). Part 4 (this PR): a Shift-dragged time range is separated alone (ruler menu "Separate time selection into stems...", stem_import::rangeOf, exportFiles with a FrameRange; StemSeparationTests with fixture WAVs) and the stems start where the range does. The separation needs the optional ONNX adapter (off by default), so the ruler item and dialogs in MainComponent.h were read, not compiled; not run with a real model; nothing listened to. |
| PARITY-36 | Lossy Export (MP3, OGG, M4A/AAC), Mono/Metadata & Multi-Format Batch | Medium | Medium | this slice adds an MP3 variable bit rate (V0, V2, V4) and a tempo tag (MP3 TBPM, M4A tmpo) to the export dialog and SongExportDelivery. ExportFormatTests (Debug) check the tag text, the FFmpeg command line for constant and variable rates, and refusal of a bad tempo or quality. Not verified: real FFmpeg encoding of a VBR MP3 or a tagged copy (ALIEN_TEST_FFMPEG was not set here, no FFmpeg on this machine), the dialog in the running app. Still open: stems in the same pass as the copies, so PARITY-36 stays part. |
| PARITY-37 | Parallel Audio Effect Racks & Modular Signal Patching (Rack / Patcher) | Medium | High | #747 parallel effect chains; no modular patcher |
| PARITY-38 | Additional Plugin Standards (CLAP, ARA2, VST2) & Process Sandboxing | Medium | High | A4 #797 enables JUCE Audio Unit hosting on Apple; B7 #799 adds AlienPluginWorker/SandboxPlugin opt-in OOP path for VST3 effects (SandboxPluginTests); CLAP host and ARA2 not started; instruments/editors/crash-restore and AU sandbox still deferred |
| PARITY-39 | Note-Level Vocal Pitch/Time Editor (Newtone) & Audio/Spectral Editor (Edison) | Medium | High | not started |
| PARITY-40 | Customizable Keymaps, Themes / Skins & Interface Scaling | Low | Medium | #731 |
| PARITY-41 | Polyphonic Aftertouch, Program Change Sequencing, SysEx & MIDI 2.0 (UMP) | Low | Medium | #723 poly pressure/program change; #802 Midi2Ump parse/route; #868/#880 UMP input pipe + App SDK; #886 UMP output encoder; this PR routes UMP output through the MIDI Out panel with fixture tests; App SDK output open, SysEx librarian and high-res plugin delivery remain |
| PARITY-42 | User-Facing Scripting Surface / Device SDK & Cloud Collaboration | Low | Medium–High | #760/#761 Script Console and MIDI extension SDK; C7 residual expands session/mixer allowlist and console Save/Examples/Commands; cloud collaboration not started |
| PARITY-43 | Video Track & Timecode Scoring Workflow | Low | High | not started |

The parity table's own Status column is maintained by hand and can lag behind merged work; check the pull request list before trusting an *Open* row.

## Recently merged

The 40 most recent merged pull requests, so finished work is visible even when a doc row has not caught up.

- #988 (2026-12-21) Docs: fold 43 change notes into the roadmap and checklist
- #987 (2026-12-21) Docs: file the SysEx librarian under MIDI-01, not MIDI-08
- #986 (2026-12-21) DJ-10: sampler pads, and a visible way to clear pads
- #985 (2026-12-21) REQ-27: Mono, Dim and Mute keys on the main monitor (part 1)
- #984 (2026-12-21) DJ-09: pitch bend, slip, loop roll, brake and reverse
- #983 (2026-12-21) REQ-29: modulate the last-touched parameter on a free macro (part 2)
- #982 (2026-12-21) DJ-08: tempo range, loop sizes, key shift and match, time remaining
- #981 (2026-12-21) REQ-29: move one parameter with the envelope follower (part 1)
- #980 (2026-12-21) DJ-07: gain and meters, cue/master mix, crossfader sides, set recording
- #979 (2026-12-21) DJ-04: put each deck's EQ and filter sliders inside its own deck view
- #978 (2026-12-21) DJ-05: keep the deck sliders in their decks, themed resizable DJ window, labels
- #977 (2026-12-21) REQ-28: FL-style piano roll entry (right-drag erase, polyphonic slides)
- #976 (2026-12-21) T2-02: choose the preset a rack SoundFont plays (part 2b)
- #975 (2026-12-21) T2-02: a Channel Rack channel plays a loaded SF2 SoundFont (part 2a)
- #974 (2026-12-21) T1-07: linked automation stamps (project format 135)
- #973 (2026-12-21) REQ-23: hover-to-map MIDI
- #972 (2026-12-21) DJ-05: DJ effect slots (stock effects and VST3 on each deck)
- #971 (2026-12-21) T2-02: SF2 SoundFont reader and polyphonic player (part 1)
- #970 (2026-12-21) DJ-04: DJ cues, loops, beat jump, EQ and filter
- #969 (2026-12-20) Parity audit: status of PARITY-29, 33, 34, 35, 36
- #968 (2026-12-21) PARITY-29: apply a Groove Pool groove to a warped audio clip
- #967 (2026-12-20) PARITY-34: move one parameter with the macro LFO
- #966 (2026-12-20) PARITY-36: MP3 variable bit rate and a tempo tag
- #965 (2026-12-20) DJ-03: DJ analysis and sync (beat grid, key, sync, quantize)
- #964 (2026-12-21) PARITY-33: master, return and bus volume and pan automation lanes
- #963 (2026-12-20) PARITY-38: ARA2 host design and document model
- #962 (2026-12-20) PARITY-35: stems for a selected time range
- #961 (2026-12-20) DJ-02: DJ two-deck core (decks, keylock, crossfader, headphone cue)
- #960 (2026-12-20) PARITY-32: Session playlists, slice 1 (commands and format 132)
- #959 (2026-12-20) P0-WS2: save the sync source in the project (format 132)
- #958 (2026-12-20) DJ-01: optional DJ module scaffolding (AlienDJ add-on, loader, installer)
- #957 (2026-12-20) PARITY-32: Session playlists design (docs only)
- #956 (2026-12-20) PARITY-38: CLAP plugin hosting (effects first)
- #955 (2026-12-20) AUDIT: mark completed gaps in COMPETITIVE_AUDIT.md
- #954 (2026-12-20) PARITY-34: envelope follower can follow a return or the master
- #953 (2026-12-20) REQ-21: per-block editor in Plug Studio
- #952 (2026-12-20) PARITY-35: replace the original clip with its stems
- #951 (2026-12-20) PARITY-33: automation time skew
- #950 (2026-12-20) PARITY-06: built-in synth follows CC 7 volume, CC 11 expression and CC 64 sustain
- #949 (2026-12-20) PARITY-36: album and copyright tags and an MP3 bit rate in the export dialog

## Open pull requests

- #990 T2-03: replace the mastering assistant's chain on a re-run; strength and compressor choices
- #989 CI: check change notes on pull requests that touch them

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

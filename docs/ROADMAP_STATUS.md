# Alien Studio: what is finished in code

*Generated 2026-12-16 by `python tools/roadmap_status.py`. Do not edit by hand; edit the docs it reads, or `docs/roadmap_status_overrides.json`, and run the tool again.*

**Finished in code** means the implementation and its automated tests exist. A listening, hardware or display check that is still waiting on you is shown as an *owner check*, never as unfinished code. 0 change notes that are not yet folded into ROADMAP.md are already counted here.

## At a glance

| Area | Finished in code | Partly done | Not started |
| --- | --- | --- | --- |
| Tier 1 workstreams (12) | 12 | 0 | 0 |
| Tier 2 workstreams (5) | 2 | 3 | 0 |
| Feature checklist (103) | 53 | 27 | 23 |
| FL / Ableton parity backlog (43) | 22 | 19 | 2 |

## Tier 1: DAW foundation

| Workstream | State | Code still to do | Owner checks waiting |
| --- | --- | --- | --- |
| T1-01 Tempo and time-signature map | Finished in code | a Session scene tempo trigger is still a whole number | Windows listening pending; no listening check yet; no listening check yet; +1 more in the full status |
| T1-02 Command Engine | Finished in code | None (TIER1_CODE_AUDIT.md (2026-11-30) records Tier 1's audited code work as done) | CommandEngineTests build and physical MIDI hardware checks remain pending; multi-port MIDI input delivery and undoable per-track source/channel filters, saved in format 74 (multi-track take capture and physical controller checks pending) |
| T1-03 One clip/pattern model shared by Create, Perform and Arrange | Finished in code | None listed | Windows cross-view acceptance remains |
| T1-04 Universal tracks and higher limits | Finished in code | supported limits still 16 tracks / 32 scenes until E releases a profile | Audio interface (ASIO), a second machine and hands-on use of a 32-track grid pending; releasing the 32/64 profile is a decision |
| T1-05 Mixer routing: groups, buses, sidechain, flexible returns | Finished in code | None (direct track outputs and track Cue/PFL are merged (#726, #770, #725); the roadmap text still lists them as pending) | Windows listening checks remain |
| T1-06 Piano Roll V1 completion | Finished in code | None listed | Windows listening and manual checks pending |
| T1-07 Recording completion | Finished in code | MIDI clip envelopes and independent envelope loop lengths are not built | Windows listening checks pending |
| T1-08 Audio editing completion | Finished in code | None listed | Windows listening/quality checks pending; no listening check yet |
| T1-09 Plugin reliability and coverage | Finished in code | CLAP/ARA still open under PARITY-38; Device UMP I/O, SysEx7/8, clip events and high-res plugin delivery remain pending; Clip events, general SysEx and MIDI 2.0 UMP remain pending | Windows and commercial-plugin checks NOT RUN; Hardware MIDI 2.0 checks NOT RUN; Hardware and VST3 checks pending |
| T1-10 Browser for samples, presets and plugins | Finished in code | a tempo change while a matched preview is rendering or still sounding now renders it again at the new tempo (it restarts from the sample's start, on the next beat while...; REX still not covered | tested against the real test VST3, a Windows check with real plugins pending; stopped/unmatched previews remain immediate (claim #373), with Windows listening pending; Sample browser, drag/drop, preview and audio analysis accept FLAC, AIFF, AIF and OGG alongside WAV and MP3 through src/AudioImportFormats.h (Windows checks pending) |
| T1-11 UI and workspace | Finished in code | editors and most panels still English; collapsible track folders, per-track heights and track playlists are not done | physical multi-monitor/DPI checks pending; Windows visual check pending); Windows 11 visual/DPI check pending) |
| T1-12 Windows hardware verification | Finished in code | None (this is the owner-run hardware qualification track, not unimplemented code) | This is the testing workstream: needs people with audio interfaces, MIDI controllers and plugins |

## Tier 2: what makes Alien Studio competitive

| Workstream | State | Code still to do | Owner checks waiting |
| --- | --- | --- | --- |
| T2-01 Integrated sampler: audio clip -> quick sample -> slice -> multisample -> granular/resynthesis, one audio object throughout (Milestone G) | Finished in code | None (PR 784 adds quick slice, slice at attacks and multisample from clips; SessionViewTests, ChannelRackViewTests, TimelineViewTests and CommandEngineTests pass) | frames no format change, Windows listening pending); granular playback of a sample channel: windowed grains from a chosen position while a note is held, with grain length, density and spray (format 42, Windows listening...; Additive resynthesis of a sample channel: the pitch and first 32 harmonics measured at a chosen position, played as sine waves at any note while it is held (format 46,...; +5 more in the full status |
| T2-02 Instrument and effect racks with macros; remaining stock effects | Partly done | The row says Partial but names no specific code gap | eight macros per track, bus, return and master rack, each moving mapped plugin parameters across their own ranges (RACK-01 part 1, format 40, Windows listening pending); a Song automation lane per macro, played by moving the mapped parameters (RACK-01 part 2, format 41, Windows listening pending); FX rack presets save a rack's effects and macros to a file and load them in place of another rack's in one Undo step (no format change, Windows check pending); +13 more in the full status |
| T2-03 Mixing and mastering environment | Partly done | The row says Partial but names no specific code gap | **Add mastering chain** on Master FX appends a gentle, editable EQ, compressor and limiter preset as one Undo step (#298, no format change, Windows listening pending); **Analyse and master** renders the Song without Master FX, measures integrated loudness, true peak and a four-band tonal balance, and adds the same chain with small...; a target chooser beside it picks the loudness and balance: streaming -14, pop and electronic -9, hip-hop -10, rock -11, acoustic -18 or speech -16 LUFS, each a broad...; +9 more in the full status |
| T2-04 Chord and arrangement system: chord track, project-wide scale, arrangement sections (Milestone H foundation) | Partly done | Ctrl+Shift+wheel and the Height button still size every row alike (PARITY-32 part 2, view setting not saved with the project) | a section moves with its clips to the playhead (#309, no format change, Windows check pending); a section is copied with its clips to the playhead (`CopySongSection`, no format change, Windows check pending); two sections swap places with their clips (`SwapSongSections`, no format change, Windows check pending); +4 more in the full status |
| T2-05 Live performance: follow actions, scene capture, record performance to the Song, controller mapping, crossfader, live looping (Milestone F) | Finished in code | None (Crossfader persistence (#791, format 101), crossfader MIDI Learn (#792) and probabilistic A/B scene follow actions (PR #812, format 102) complete T2-05 in code; CommandEngineTests, SessionProjectTests, MixerRoutingTests, ControlSurfaceTests and SessionViewTests pass) | Record performance to the Song: Record to Song in Session notes what each track plays and, when stopped, places each stretch as a Song clip of its Session cell after...; Scene follow actions: after 1 to 64 bars a scene launches the next, previous, first, last or any other scene, or stops every clip, starting exactly on the bar (format...; no Windows check yet; +10 more in the full status |

## Professional-adoption gaps (P0, from the competitive audit)

| Workstream | State | Change notes so far |
| --- | --- | --- |
| WS-1: MIDI output and external instruments | Not started | 0 |
| WS-2: Synchronisation | Not started | 0 |
| WS-3: Control surfaces | Not started | 0 |
| WS-4: Export options | Not started | 0 |
| WS-5: Automation write, latch and touch | Not started | 0 |

## FL Studio / Ableton parity backlog

| ID | Feature | Priority | Effort | State |
| --- | --- | --- | --- | --- |
| PARITY-01 | Recent Projects List & Custom/Default Project Templates | High | Low | #708 |
| PARITY-02 | Audio Input Auto-Enable Edge Case ((0, 2) Startup Fix) | High | Low | #724 |
| PARITY-03 | Broader Audio Import Formats (FLAC, AIFF, OGG, M4A/AAC, REX) | High | Low–Medium | #710: FLAC, AIFF, OGG; M4A/AAC and REX not covered |
| PARITY-04 | Piano Roll Vertical Zoom, Triplet/Fine/Free Snap & High-Res Expression | High | Low–Medium | #712 |
| PARITY-05 | Inline Arrangement Automation Lanes & Automation-Follows-Clips | High | Medium | #779, #776, #772 |
| PARITY-06 | Arbitrary MIDI CC Lanes in Piano Roll (CC1, CC64, CC11, Pitch Bend) | High | Medium | #736 started the CC and pitch-bend lanes |
| PARITY-07 | Consolidate Selection / Render-in-Place & Freeze-to-Flatten | High | Medium | #732, #733 |
| PARITY-08 | Non-Destructive Per-Clip Pitch Transpose, Fine Detune & Formants | High | Medium | #730, #734 |
| PARITY-09 | Per-Track Real-Time MIDI Effect Chains (MIDI FX Rack) | High | Medium | #738, #741, #742 |
| PARITY-10 | Simultaneous Multi-Device MIDI Input & Per-Track MIDI Input Routing | High | Medium | #718 |
| PARITY-11 | Arbitrary Bus-to-Bus / Track Routing, Resampling & VCA / Link Faders | High | Medium | #755, #756, #757 |
| PARITY-12 | Sample Library Collections, Tags, Multi-Folder Watch & Similarity | High | Medium–High | #727 |
| PARITY-13 | Multi-Output Audio Interface Routing & Cue / Headphone Bus | High | Medium | #725, #726 |
| PARITY-14 | Raising Project Caps (16 Tracks, 32 Scenes, 1,024 Notes, 1,024 Regions) | High | Medium–High | #752 (32 tracks, 64 scenes), #748 (4,096 regions); notes capped at 2,048 in source |
| PARITY-15 | Interactive Patch Editor for Built-In Synths & User Synth Presets | High | High | #739, #746: patch editing started and expanded |
| PARITY-16 | Real-Time Elastic Audio Warping, Stretch Modes & Edge-Drag Stretch | High | High | #728 Live Re-Pitch; other stretch modes and edge-drag not confirmed |
| PARITY-17 | Multi-Pad Drum Rack (16–128 Pads, Per-Pad FX/Sends/Choke/Vel Layers) | High | High | #750, #754, #762, #765, #773, #781; #788 (VST3 effects in pad slots) is open |
| PARITY-18 | Reusable Automation Clips (FL) & Per-Clip Modulation Envelopes (Live) | High | High | part 1 is in code: src/AutomationClips.h saves a lane range as a normalized, reusable shape in the user's AutomationClips folder (JSON, no project format change) and stamps it onto any lane at any length, repeated, scaled to the lane's range, through WriteAutomationLane (AutomationClipsTests: capture, place, repeats, point cap, JSON round trip, corrupt files refused, folder save/rename/delete). Not done: Live-style per-clip modulation envelopes on MIDI and audio clips, linked stamps that follow later edits, a clip pool inside the project; not tried by hand in the app. |
| PARITY-19 | External Clock & Network Sync (Ableton Link, MIDI Clock In/Out, MTC, OSC) | High | High | this PR adds OSC remote control in (src/OscControl.h, src/OscRemote.h): opt-in through OscRemote.xml, a fixed whitelist of transport, tempo, track and master messages applied through the Command Engine, with OscControlTests (validation, clamping, refusals, a 127.0.0.1 socket round trip). OSC clock sync, OSC out and feedback, custom address maps and a Settings screen are not done; not tried with a real OSC app. |
| PARITY-20 | Multi-Output Instrument Plugin Routing (Separate Mixer Channels) | High | High | #758 |
| PARITY-21 | Bidirectional Control Surfaces (MCU/HUI/Push/FLkey) & Curve/Relative Learn | High | High | #707, #720, #722, #774, #775: MCU, HUI, FLkey, Launchpad X, learn; Push not confirmed |
| PARITY-22 | Standard MIDI File Export (.mid) | Medium | Low | #711, #759 |
| PARITY-23 | Persistent Contextual Hint Bar & Global Command Palette (Ctrl+K) | Medium | Low | #719, #729 |
| PARITY-24 | Expanded Tempo Range (20–999 BPM, Fractional), Ramps, Tap Tempo & Nudge | Medium | Low–Medium | slices 1 and 2 are in code. Slice 1: tempo 20-999 whole BPM, Tap tempo, nudge. Slice 2: "Ramp tempo from the cursor to here..." on the Song ruler writes a ramp as stepped tempo changes (src/TempoRamp.h, TempoRampTests: line shape, ends, limits, step cap, and the stepped ramp takes the time a straight ramp takes), as one Undo step, with no format change. Curved ramps and a ramp drawn on the ruler are not done; not heard on Windows. |
| PARITY-25 | Per-Slot Host Dry/Wet Mix Knob & Dynamic FX Slot Limit (>8 Slots) | Medium | Low–Medium | #753 host Dry/Wet; this PR lifts the eight-slot ceiling to 32 per rack (project format 103, slot numbers 23 to 46 for FX 9 to 32 so older bindings keep their numbers) with PluginRuntimeTests (slot mapping, a twelve-effect rack processes without allocating), SessionProjectTests (32 FX round-trip, format 102 refuses more than eight) and the DeviceCommand limit test. Windows listening and CPU checks with a long chain not run. |
| PARITY-26 | Console Channel-Strip Utilities (Polarity Invert, Split Stereo Pan, Delay) | Medium | Low–Medium | #770 stereo utilities and Cue/PFL |
| PARITY-27 | Dedicated External Instrument & Hardware Audio Insert Devices (+ Ping) | Medium | Medium | #713, #715 |
| PARITY-28 | Channel Rack Per-Channel Sampler Controls (AHDSR/Loop/Filter) & Split | Medium | Medium | #743, #744, #749 |
| PARITY-29 | Groove Pool, Groove Extraction & Non-Destructive Humanization | Medium | Medium | PARITY-29 so far: Extract groove from a clip and Commit it (Groove Pool, PARITY-29 part 1) and now a groove the clip carries and plays live. src/PianoRollSequence.h ClipGroove is applied when the player loads the clip, the same function Commit uses, so what plays is what is committed (ClipGrooveTests: offsets, amount, loop end, fixed jitter, commit equals playback, the player starts a swung note later; SessionProjectTests: save and load, format 105 refuses it). Not done: groove files (.agr), extracting a groove from audio, grooves on audio regions; not heard on Windows. |
| PARITY-30 | FL-Style Slide/Porta Notes, Note Colour Groups & Velocity Deviation | Medium | Medium | #740 |
| PARITY-31 | Advanced Session Clip Launch Modes (Gate/Toggle/Legato/Scene BPM & Follow) | Medium | Medium | #768, #769, #771 |
| PARITY-32 | Resizable Track Heights, Collapsible Track Folders & Track Playlists/Versions | Medium | Medium | PARITY-32 slice 1 sized every Song track row alike (Height button, Ctrl+Shift+wheel). Slice 2 lets one track have its own height (Ctrl+Alt+wheel over its row, 28 to 120 px; TimelineViewTests perTrackHeightChecks covers the geometry, hit-testing and clearing). Heights are a view setting and are not saved with the project. Collapsible track folders and track playlists/versions are not done. Windows visual check not run. |
| PARITY-33 | Automation Draw/Transform Tools & Expanded Targets (Master/Bus/Tempo/Rack) | Medium | Medium | part 1 added thinning, scaling and an LFO stamp (src/AutomationTools.h). Part 2 adds a Pencil toggle in the Song automation editor: a drag is read as a line (automation_tools::pencil) and written as points on the Song grid through WriteAutomationLane, one Undo step, with tests (ramp, off-grid ends, drawn backwards, same-tick samples, clamping, a coarser grid for a very long stroke, undo). Not tried by hand in the app. The extra targets (Master, bus, return, bypass, channel rack) and transform tools such as flip and skew are not done. |
| PARITY-34 | Real-Time Modulator Devices (LFO, Envelope Follower, Shaper, Peak Ctrl) | Medium | Medium | parts 1 (#816) and 2 added an LFO and an envelope follower on each rack macro; part 3 adds a response curve and threshold for the follower (MacroFollower::shape, SetMacroFollower curve and threshold, project format 107) with tests for the curve, the command and script, save/load and the audio path. No on-screen control for the curve and threshold yet; the formula remapper and modulators that drive any parameter directly are not started; a follower listens to a Session track only. Windows listening and CPU checks not run. |
| PARITY-35 | Turnkey In-Project Stem Separation Directly onto Aligned Tracks | Medium | Medium | part 1 is in code: after a separation, MainComponent::offerStemsOnSong asks, then creates four named tracks in one Undo step and places each stem WAV at tick 0 with importSampleToSong (src/StemImportPlan.h plans the four files and refuses a folder missing one; StemSeparationTests). The separation itself needs the optional ONNX adapter (off by default), so the prompt is reached only in builds with ALIEN_ENABLE_ONNX_STEM_SEPARATION and a user model. File > "Add stems from a folder..." (always available) does the same from a folder holding Drums.wav, Bass.wav, Other.wav and Vocals.wav made elsewhere. Not done: placing at the playhead or a selected region, muting or replacing the source, other stem layouts; not run with a real model. |
| PARITY-36 | Lossy Export (MP3, OGG, M4A/AAC), Mono/Metadata & Multi-Format Batch | Medium | Medium | #764, #767 add Ogg, MP3 and M4A; mono, metadata and batch not confirmed |
| PARITY-37 | Parallel Audio Effect Racks & Modular Signal Patching (Rack / Patcher) | Medium | High | #747 parallel effect chains; no modular patcher |
| PARITY-38 | Additional Plugin Standards (CLAP, ARA2, VST2) & Process Sandboxing | Medium | High | A4 #797 enables JUCE Audio Unit hosting on Apple; B7 #799 adds AlienPluginWorker/SandboxPlugin opt-in OOP path for VST3 effects (SandboxPluginTests); CLAP host and ARA2 not started; instruments/editors/crash-restore and AU sandbox still deferred |
| PARITY-39 | Note-Level Vocal Pitch/Time Editor (Newtone) & Audio/Spectral Editor (Edison) | Medium | High | not started |
| PARITY-40 | Customizable Keymaps, Themes / Skins & Interface Scaling | Low | Medium | #731 |
| PARITY-41 | Polyphonic Aftertouch, Program Change Sequencing, SysEx & MIDI 2.0 (UMP) | Low | Medium | #723 poly pressure and program change; this PR adds Midi2Ump.h UMP parse/MIDI 1.0 route + Midi2UmpTests; SysEx librarian and device UMP I/O / high-res delivery remain |
| PARITY-42 | User-Facing Scripting Surface / Device SDK & Cloud Collaboration | Low | Medium–High | #760/#761 Script Console and MIDI extension SDK; C7 residual expands session/mixer allowlist and console Save/Examples/Commands; cloud collaboration not started |
| PARITY-43 | Video Track & Timecode Scoring Workflow | Low | High | not started |

The parity table's own Status column is maintained by hand and can lag behind merged work; check the pull request list before trusting an *Open* row.

## Recently merged

The 40 most recent merged pull requests, so finished work is visible even when a doc row has not caught up.

- #841 (2026-12-16) Docs: fold 252 change notes into the roadmap and checklist
- #840 (2026-12-16) Real-time export: bounce the Song through the audio device, hardware included
- #839 (2026-12-16) Roadmap: features users of popular DAWs ask for (REQ-01 to REQ-19)
- #838 (2026-12-16) Stretch a clip to double or half length from its menu; clear the envelope hint
- #837 (2026-12-16) PARITY-18 part 2: volume and pan envelopes on audio clips (format 111)
- #836 (2026-12-16) PARITY-32 part 3b: track versions (format 110)
- #835 (2026-12-16) PARITY-24: fractional project tempo (format 109)
- #834 (2026-12-16) PARITY-16 slice: stretch a Song audio clip by dragging its edge
- #833 (2026-12-16) PARITY-32 part 3: collapsible track folders in the Song view
- #832 (2026-12-16) PARITY-03 part 2: import M4A and AAC audio
- #830 (2026-12-16) PARITY-33 part 2: automation pencil
- #829 (2026-12-16) PARITY-32 part 2: per-track Song row heights
- #828 (2026-12-16) PARITY-34 part 3: response curve and threshold on the macro follower (format 107)
- #827 (2026-12-16) PARITY-19 part: opt-in OSC remote control (transport, tempo, track and master)
- #826 (2026-12-15) Try other output devices when the default or saved output cannot be opened
- #825 (2026-12-15) Prototype: optional Signalsmith Stretch warp engine (off by default)
- #824 (2026-12-15) Checklist: add MIDI-10, MIDI 2.0 through Windows MIDI Services (planned)
- #823 (2026-12-15) Test that every stock effect processes audio without allocating
- #822 (2026-12-15) PARITY-35 part 1: add separated stems to the Song as four tracks
- #821 (2026-12-15) PARITY-18 part 1: reusable automation clips
- #820 (2026-12-15) PARITY-29 part 2: live clip groove (format 106)
- #819 (2026-12-15) PARITY-24 slice 2: gradual tempo ramps
- #818 (2026-12-15) PARITY-33 part 1: thin, scale and stamp an LFO on an automation lane
- #817 (2026-12-15) PARITY-34 part 2: an envelope follower on a rack macro (project format 105)
- #816 (2026-12-15) PARITY-34 part 1: an LFO on a rack macro (project format 104)
- #815 (2026-12-15) Song view: Small, Normal and Large track heights (PARITY-32 slice 1)
- #814 (2026-12-15) PARITY-25: Raise FX rack limit to 32 slots (format 103)
- #813 (2026-12-15) PARITY-24 slice 1: tempo range 20-999 BPM, Tap tempo and nudge
- #812 (2026-12-15) T2-05: Dual A/B probabilistic scene follow actions (format 102)
- #811 (2026-12-14) C9: mark soft progress released after #805
- #810 (2026-12-14) C7: release soft claim after #803 merge
- #809 (2026-12-14) Windows installer (Inno Setup) and nightly publish workflow
- #808 (2026-12-14) C6: Mark soft progress released after #804
- #807 (2026-12-14) C10: Mark soft progress released after #802
- #806 (2026-12-14) B7: release soft claim after #799 merge
- #805 (2026-12-14) C9: Offline Discover tab for Splice-style sample search
- #804 (2026-12-14) C6: first localisation slice (menus + Appearance)
- #803 (2026-12-14) C7: expand Script Console session allowlist and console UI
- #802 (2026-12-14) C10: MIDI 2.0 UMP parse and MIDI 1.0 route
- #801 (2026-12-14) A4: Mark soft progress released after #797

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

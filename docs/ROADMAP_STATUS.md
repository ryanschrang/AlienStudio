# Alien Studio: what is finished in code

*Generated 2026-12-13 by `python tools/roadmap_status.py`. Do not edit by hand; edit the docs it reads, or `docs/roadmap_status_overrides.json`, and run the tool again.*

**Finished in code** means the implementation and its automated tests exist. A listening, hardware or display check that is still waiting on you is shown as an *owner check*, never as unfinished code. 207 change notes that are not yet folded into ROADMAP.md are already counted here.

## At a glance

| Area | Finished in code | Partly done | Not started |
| --- | --- | --- | --- |
| Tier 1 workstreams (12) | 9 | 3 | 0 |
| Tier 2 workstreams (5) | 1 | 4 | 0 |
| Feature checklist (83) | 43 | 20 | 20 |
| FL / Ableton parity backlog (43) | 1 | 21 | 21 |

## Tier 1: DAW foundation

| Workstream | State | Code still to do | Owner checks waiting |
| --- | --- | --- | --- |
| T1-01 Tempo and time-signature map | Finished in code | None listed | Windows listening pending |
| T1-02 Command Engine | Partly done | The row says Partial but names no specific code gap | CommandEngineTests build and physical MIDI hardware checks remain pending; multi-port MIDI input delivery and undoable per-track source/channel filters, saved in format 74 (multi-track take capture and physical controller checks pending) |
| T1-03 One clip/pattern model shared by Create, Perform and Arrange | Finished in code | None listed | Windows cross-view acceptance remains |
| T1-04 Universal tracks and higher limits | Finished in code | supported limits still 16 tracks / 32 scenes until E releases a profile | Audio interface (ASIO), a second machine and hands-on use of a 32-track grid pending; releasing the 32/64 profile is a decision |
| T1-05 Mixer routing: groups, buses, sidechain, flexible returns | Partly done | Direct track outputs and track Cue buttons remain pending | Windows listening checks remain |
| T1-06 Piano Roll V1 completion | Finished in code | None listed | Windows listening and manual checks pending |
| T1-07 Recording completion | Finished in code | None listed | Windows listening checks pending |
| T1-08 Audio editing completion | Finished in code | None listed | Windows listening/quality checks pending |
| T1-09 Plugin reliability and coverage | Finished in code | Clip events, general SysEx and MIDI 2.0 UMP remain pending | Windows and commercial-plugin checks NOT RUN; Hardware and VST3 checks pending |
| T1-10 Browser for samples, presets and plugins | Finished in code | a tempo change while a matched preview is rendering or still sounding now renders it again at the new tempo (it restarts from the sample's start, on the next beat while... | tested against the real test VST3, a Windows check with real plugins pending; stopped/unmatched previews remain immediate (claim #373), with Windows listening pending; Sample browser, drag/drop, preview and audio analysis accept FLAC, AIFF, AIF and OGG alongside WAV and MP3 through src/AudioImportFormats.h (Windows checks pending) |
| T1-11 UI and workspace | Finished in code | None listed | physical multi-monitor/DPI checks pending; Windows 11 visual/DPI check pending) |
| T1-12 Windows hardware verification | Partly done | needs people with audio interfaces, MIDI controllers and plugins | This is the testing workstream: needs people with audio interfaces, MIDI controllers and plugins |

## Tier 2: what makes Alien Studio competitive

| Workstream | State | Code still to do | Owner checks waiting |
| --- | --- | --- | --- |
| T2-01 Integrated sampler: audio clip -> quick sample -> slice -> multisample -> granular/resynthesis, one audio object throughout (Milestone G) | Finished in code | None (owner decision 2026-12-13: the clip -> quick sample -> slice -> multisample -> granular/resynthesis chain is complete in code (PR 784); only Windows listening is left) | frames no format change, Windows listening pending); granular playback of a sample channel: windowed grains from a chosen position while a note is held, with grain length, density and spray (format 42, Windows listening...; Additive resynthesis of a sample channel: the pitch and first 32 harmonics measured at a chosen position, played as sine waves at any note while it is held (format 46,...; +1 more in the full status |
| T2-02 Instrument and effect racks with macros; remaining stock effects | Partly done | The row says Partial but names no specific code gap | eight macros per track, bus, return and master rack, each moving mapped plugin parameters across their own ranges (RACK-01 part 1, format 40, Windows listening pending); a Song automation lane per macro, played by moving the mapped parameters (RACK-01 part 2, format 41, Windows listening pending); FX rack presets save a rack's effects and macros to a file and load them in place of another rack's in one Undo step (no format change, Windows check pending); +6 more in the full status |
| T2-03 Mixing and mastering environment | Partly done | The row says Partial but names no specific code gap | **Add mastering chain** on Master FX appends a gentle, editable EQ, compressor and limiter preset as one Undo step (#298, no format change, Windows listening pending); **Analyse and master** renders the Song without Master FX, measures integrated loudness, true peak and a four-band tonal balance, and adds the same chain with small...; a target chooser beside it picks the loudness and balance: streaming -14, pop and electronic -9, hip-hop -10, rock -11, acoustic -18 or speech -16 LUFS, each a broad...; +8 more in the full status |
| T2-04 Chord and arrangement system: chord track, project-wide scale, arrangement sections (Milestone H foundation) | Partly done | The row says Partial but names no specific code gap | a section moves with its clips to the playhead (#309, no format change, Windows check pending); a section is copied with its clips to the playhead (`CopySongSection`, no format change, Windows check pending); two sections swap places with their clips (`SwapSongSections`, no format change, Windows check pending); +2 more in the full status |
| T2-05 Live performance: follow actions, scene capture, record performance to the Song, controller mapping, crossfader, live looping (Milestone F) | Partly done | The row says Partial but names no specific code gap | Record performance to the Song: Record to Song in Session notes what each track plays and, when stopped, places each stretch as a Song clip of its Session cell after...; Scene follow actions: after 1 to 64 bars a scene launches the next, previous, first, last or any other scene, or stops every clip, starting exactly on the bar (format...; Clip follow actions: after 1 to 64 bars a Session clip launches the next, previous, first, last or any other clip on its track, or stops the track, starting on the...; +6 more in the full status |

## Professional-adoption gaps (P0, from the competitive audit)

| Workstream | State | Change notes so far |
| --- | --- | --- |
| WS-1: MIDI output and external instruments | Not started | 0 |
| WS-2: Synchronisation | Not started | 0 |
| WS-3: Control surfaces | Partly done | 7 |
| WS-4: Export options | Partly done | 3 |
| WS-5: Automation write, latch and touch | Partly done | 6 |

## FL Studio / Ableton parity backlog

| ID | Feature | Priority | Effort | State |
| --- | --- | --- | --- | --- |
| PARITY-01 | Recent Projects List & Custom/Default Project Templates | High | Low | PR #708 open |
| PARITY-02 | Audio Input Auto-Enable Edge Case ((0, 2) Startup Fix) | High | Low | Not started |
| PARITY-03 | Broader Audio Import Formats (FLAC, AIFF, OGG, M4A/AAC, REX) | High | Low–Medium | Not started |
| PARITY-04 | Piano Roll Vertical Zoom, Triplet/Fine/Free Snap & High-Res Expression | High | Low–Medium | Not started |
| PARITY-05 | Inline Arrangement Automation Lanes & Automation-Follows-Clips | High | Medium | Not started |
| PARITY-06 | Arbitrary MIDI CC Lanes in Piano Roll (CC1, CC64, CC11, Pitch Bend) | High | Medium | Not started |
| PARITY-07 | Consolidate Selection / Render-in-Place & Freeze-to-Flatten | High | Medium | Not started |
| PARITY-08 | Non-Destructive Per-Clip Pitch Transpose, Fine Detune & Formants | High | Medium | Not started |
| PARITY-09 | Per-Track Real-Time MIDI Effect Chains (MIDI FX Rack) | High | Medium | Not started |
| PARITY-10 | Simultaneous Multi-Device MIDI Input & Per-Track MIDI Input Routing | High | Medium | Not started |
| PARITY-11 | Arbitrary Bus-to-Bus / Track Routing, Resampling & VCA / Link Faders | High | Medium | Not started |
| PARITY-12 | Sample Library Collections, Tags, Multi-Folder Watch & Similarity | High | Medium–High | Not started |
| PARITY-13 | Multi-Output Audio Interface Routing & Cue / Headphone Bus | High | Medium | Not started |
| PARITY-14 | Raising Project Caps (16 Tracks, 32 Scenes, 1,024 Notes, 1,024 Regions) | High | Medium–High | Not started |
| PARITY-15 | Interactive Patch Editor for Built-In Synths & User Synth Presets | High | High | Not started |
| PARITY-16 | Real-Time Elastic Audio Warping, Stretch Modes & Edge-Drag Stretch | High | High | Not started |
| PARITY-17 | Multi-Pad Drum Rack (16–128 Pads, Per-Pad FX/Sends/Choke/Vel Layers) | High | High | Not started |
| PARITY-18 | Reusable Automation Clips (FL) & Per-Clip Modulation Envelopes (Live) | High | High | Not started |
| PARITY-19 | External Clock & Network Sync (Ableton Link, MIDI Clock In/Out, MTC, OSC) | High | High | Not started |
| PARITY-20 | Multi-Output Instrument Plugin Routing (Separate Mixer Channels) | High | High | Not started |
| PARITY-21 | Bidirectional Control Surfaces (MCU/HUI/Push/FLkey) & Curve/Relative Learn | High | High | Partial (`P0-03` #707) |
| PARITY-22 | Standard MIDI File Export (.mid) | Medium | Low | Not started |
| PARITY-23 | Persistent Contextual Hint Bar & Global Command Palette (Ctrl+K) | Medium | Low | Done (PR pending) |
| PARITY-24 | Expanded Tempo Range (20–999 BPM, Fractional), Ramps, Tap Tempo & Nudge | Medium | Low–Medium | Not started |
| PARITY-25 | Per-Slot Host Dry/Wet Mix Knob & Dynamic FX Slot Limit (>8 Slots) | Medium | Low–Medium | Not started |
| PARITY-26 | Console Channel-Strip Utilities (Polarity Invert, Split Stereo Pan, Delay) | Medium | Low–Medium | Not started |
| PARITY-27 | Dedicated External Instrument & Hardware Audio Insert Devices (+ Ping) | Medium | Medium | Not started |
| PARITY-28 | Channel Rack Per-Channel Sampler Controls (AHDSR/Loop/Filter) & Split | Medium | Medium | Not started |
| PARITY-29 | Groove Pool, Groove Extraction & Non-Destructive Humanization | Medium | Medium | Not started |
| PARITY-30 | FL-Style Slide/Porta Notes, Note Colour Groups & Velocity Deviation | Medium | Medium | Not started |
| PARITY-31 | Advanced Session Clip Launch Modes (Gate/Toggle/Legato/Scene BPM & Follow) | Medium | Medium | Not started |
| PARITY-32 | Resizable Track Heights, Collapsible Track Folders & Track Playlists/Versions | Medium | Medium | Not started |
| PARITY-33 | Automation Draw/Transform Tools & Expanded Targets (Master/Bus/Tempo/Rack) | Medium | Medium | Not started |
| PARITY-34 | Real-Time Modulator Devices (LFO, Envelope Follower, Shaper, Peak Ctrl) | Medium | Medium | Not started |
| PARITY-35 | Turnkey In-Project Stem Separation Directly onto Aligned Tracks | Medium | Medium | Not started |
| PARITY-36 | Lossy Export (MP3, OGG, M4A/AAC), Mono/Metadata & Multi-Format Batch | Medium | Medium | Not started |
| PARITY-37 | Parallel Audio Effect Racks & Modular Signal Patching (Rack / Patcher) | Medium | High | Not started |
| PARITY-38 | Additional Plugin Standards (CLAP, ARA2, VST2) & Process Sandboxing | Medium | High | Not started |
| PARITY-39 | Note-Level Vocal Pitch/Time Editor (Newtone) & Audio/Spectral Editor (Edison) | Medium | High | Not started |
| PARITY-40 | Customizable Keymaps, Themes / Skins & Interface Scaling | Low | Medium | Not started |
| PARITY-41 | Polyphonic Aftertouch, Program Change Sequencing, SysEx & MIDI 2.0 (UMP) | Low | Medium | Not started |
| PARITY-42 | User-Facing Scripting Surface / Device SDK & Cloud Collaboration | Low | Medium–High | Not started |
| PARITY-43 | Video Track & Timecode Scoring Workflow | Low | High | Not started |

The parity table's own Status column is maintained by hand and can lag behind merged work; check the pull request list before trusting an *Open* row.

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

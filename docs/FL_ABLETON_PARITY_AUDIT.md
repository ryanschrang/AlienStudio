# FL Studio & Ableton Live Parity Audit (Prioritized Contributor Backlog)

Status: living competitive parity backlog. Parent context: [COMPETITIVE_AUDIT.md](COMPETITIVE_AUDIT.md) (2026-12-06 snapshot), [P0_IMPLEMENTATION_SPEC.md](P0_IMPLEMENTATION_SPEC.md), [ROADMAP.md](ROADMAP.md), and [FEATURE_CHECKLIST.md](FEATURE_CHECKLIST.md).

Alien Studio's mission is to become a capable, completely free and open-source DAW for aspiring music producers—combining FL Studio-style pattern immediacy and Ableton Live-style clip launching/editing in an original C++20/JUCE 8 application with zero subscriptions or paywalls, and without copying proprietary code, artwork, branding, or protected assets.

This audit catalogs **only** the workflows, capabilities, UX behaviors, and edge cases present in FL Studio and/or Ableton Live that are still missing or incomplete in Alien Studio as of `main` (`6ac9665`), ordered from **highest priority / highest impact per effort** down to specialized frontier work so multiple contributors can pick up parallel PRs without stepping on each other.

---

## Verified Baseline (`main` @ `6ac9665`, Project Format `69`)

Do **not** re-implement or re-audit items already landed on `main` (`6ac9665`, `sessionProjectFormatVersion = 69`, `203` registered commands in `src/CommandEngine.h:415-425`):

- **MIDI Output Routing (Format 62):** Per-track MIDI output port/channel/offset and background sender (`src/MidiOutputTarget.h`, `src/MidiOutputEngine.h`, `src/MidiOutputPanel.h`).
- **Audio Export Options (Formats 61 & 64):** Selectable 44.1 / 48 / 88.2 / 96 kHz sample rates, 16 / 24-bit integer and 32-bit float (WAV), WAV / FLAC / AIFF containers, TPDF dither, custom bar ranges, and -1 dBTP peak normalization (`src/ExportSettings.h`, `src/WavExport.h`).
- **Automation Recording & Curves (Formats 63, 65 & 66):** Read / Write / Latch / Touch capture across mixer controls, rack macros, and VST3 plugin parameters, plus linear / hold / exponential / Bezier curves (`src/Automation.h`, `src/AutomationWriter.h`, `src/TimelineView.h`).
- **7-Bit MIDI CC Mapping & Plugin Parameter Learn (Formats 67–69):** Up to 128 channel/CC mappings to Session scenes, Stop All, Play/Stop, Track Volume/Pan/Mute/Solo, Sends, Rack Macros, and direct VST3 plugin parameters via Last Touched Parameter (`src/ControllerMapping.h`, `src/ControllerDispatcher.h`).
- **Existing Core & Differentiators:** 50-preset synth (`src/SynthEngine.h:288`), 18 stock effects including convolution reverb, multiband compressor, de-esser, and real-time pitch correction (`src/StockEffects.h:39`), 23 piano-roll tools, 8-point MPE expression lanes (`src/PianoRollEditor.h:40`, `src/PianoRollSequence.h:18-45`), Scala `.scl`/`.kbm` tuning (`src/Tuning.h`), live arpeggiator / note repeat / Capture MIDI (`src/TopBar.h`), audio-to-MIDI & chord detection, optional ONNX stem export foundations (`CMakeLists.txt:16`), 8 group buses / 8 returns / flexible sidechain / routing nodes (`src/SessionCapacity.h`), take lanes & comping, musical warp markers (`src/ArrangementWarp.h`), Song sections & chord track (`src/Timeline.h`), granular/resynthesis sampler (`src/RackModel.h`), and detachable multi-window layouts.

### Confidence & Verification Policy

- **`Confirmed from repo code/docs`:** Missing capability or explicit hard limit verified in `src/`, `CMakeLists.txt`, or maintained docs (`COMPETITIVE_AUDIT.md`, `FEATURE_CHECKLIST.md`, `ROADMAP.md`, `P0_IMPLEMENTATION_SPEC.md`, `WARP_MARKERS.md`).
- **`Inferred (absence verified in src/...)`:** Absence confirmed in Alien Studio's source code; expected user workflow/behavior inferred from standard FL Studio and Ableton Live workflows.
- **No claims from compilation alone:** Passing CMake builds and automated tests never verify Windows 11 audio devices, VST3 commercial plugins, hardware controllers, or listening quality. Follow `docs/WINDOWS_AUDIO_CHECKLIST.md` and document `Verified` vs `Not verified` on every PR.

---

## Multi-Contributor Parallel Workflow Guide

Follow these rules (aligned with `AGENTS.md`, `docs/ROADMAP.md`, and `docs/P0_IMPLEMENTATION_SPEC.md`) to keep parallel PRs fast and conflict-free:

1. **Claim before starting:** Check `gh pr list --state open` first. Open a draft PR (or issue) whose title starts with the item ID—for example, `PARITY-02: Auto-enable default stereo audio input` (or an existing Roadmap/P0 ID where noted). Keep one active assignee per item.
2. **One branch, one focused PR off `main`:** Break High-effort items (`Tier 3` / deep `Tier 4`) into incremental PR slices (e.g., data model -> engine -> UI -> polish), each with focused unit/command/UI tests.
3. **Never edit `docs/ROADMAP.md` or `docs/FEATURE_CHECKLIST.md` in feature PRs:** Add a single change note file in `docs/changes/` matching `docs/changes/README.md` (`tools/fold_change_notes.py --check` validates it).
4. **Coordinate `sessionProjectFormatVersion`:** Only **one** open PR may claim the next format number (currently `69` -> `70` in `src/SessionProject.h:33`). Mention the claimed format version in the PR description and rebase/renumber if another format-bumping PR merges first.
5. **Respect shared hot spots:** Keep edits minimal and localized in `src/SessionProject.h`, `src/CommandEngine.h`/`.cpp`, `src/CommandScript.cpp` (append-only commands), `src/ProjectController.h`, and `src/ToneEngine.h` (strictly lock-free, allocation-free, no blocking I/O or logging in audio callbacks).

### Recommended Parallel Wave 1 (Zero Format Bump, Disjoint Files)

Contributors can start these **immediately in parallel** with no `sessionProjectFormatVersion` bump and minimal merge conflict surface:

| Item | Why start here | Primary files | Current status |
| --- | --- | --- | --- |
| `PARITY-01` | Immediate onboarding win (recent sessions + default/custom templates) | `src/ProjectController.h`/`.cpp`, `src/ApplicationToolbar.h`, `src/MainComponent.h` | Done |
| `PARITY-02` | Stops silent recording failures on first launch | `src/MainComponent.h:285`, audio settings UI | Done |
| `PARITY-03` (FLAC/AIFF/OGG) | JUCE basic formats already support these codecs | `src/AudioClipImport.h`, `src/SamplePreviewRender.h`, `src/AudioRelink.h` | Done |
| `PARITY-04` (Part 1: Zoom + Snap) | Pure editor viewport & quantization UI; zero format change | `src/PianoRollEditor.h` | Done |
| `PARITY-22` | MIDI note/clip model & importer exist; writer module is self-contained | New `src/MidiClipExport.h`, export action UI | Done |
| `PARITY-23` | `CommandEngine` already exposes 203 labeled commands | New palette/hint UI, `src/MainComponent.h`, `src/ApplicationToolbar.h` | Done |
| `PARITY-12` | Local sidecar catalog/tag/multi-folder scanner | `src/SampleBrowser.h` + local browser index | Done |
| `PARITY-35` | Connects existing ONNX stem output (`src/StemFileExport.h`) into timeline tracks | `src/StemFileExport.h`, `src/TimelineView.h` | Done |

*(Note: `PARITY-21` MCU control surface profile is also queued next in the `P0-03` series after PR #707.)*

---

## Master Prioritized Summary Table

Ordered strictly from highest priority and highest impact-per-effort down to specialized frontier capabilities.

| ID | Tier | Feature | Area | Priority | Effort | Format Bump | Status |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `PARITY-01` | Tier 1 | Recent Projects List & Custom/Default Project Templates | Onboarding & Workspace UX | High | Low | None | Done |
| `PARITY-02` | Tier 1 | Audio Input Auto-Enable Edge Case (`(0, 2)` Startup Fix) | Audio I/O & Onboarding | High | Low | None | Done |
| `PARITY-03` | Tier 1 | Broader Audio Import Formats (FLAC, AIFF, OGG, M4A/AAC, REX) | Media Formats & Import | High | Low–Medium | None | Done |
| `PARITY-04` | Tier 1 | Piano Roll Vertical Zoom, Triplet/Fine/Free Snap & High-Res Expression | MIDI & Piano Roll | High | Low–Medium | Part 2 only | Done |
| `PARITY-05` | Tier 2 | Inline Arrangement Automation Lanes & Automation-Follows-Clips | Automation & Timeline | High | Medium | None / Optional | Done |
| `PARITY-06` | Tier 2 | Arbitrary MIDI CC Lanes in Piano Roll (CC1, CC64, CC11, Pitch Bend) | MIDI & Piano Roll | High | Medium | Yes | Done |
| `PARITY-07` | Tier 2 | Consolidate Selection / Render-in-Place & Freeze-to-Flatten | Arrangement & Rendering | High | Medium | None | Done |
| `PARITY-08` | Tier 2 | Non-Destructive Per-Clip Pitch Transpose, Fine Detune & Formants | Arrangement & Audio | High | Medium | Yes | Done |
| `PARITY-09` | Tier 2 | Per-Track Real-Time MIDI Effect Chains (MIDI FX Rack) | MIDI & Track Architecture | High | Medium | Yes | Done |
| `PARITY-10` | Tier 2 | Simultaneous Multi-Device MIDI Input & Per-Track MIDI Input Routing | MIDI & Hardware I/O | High | Medium | Yes | Done |
| `PARITY-11` | Tier 2 | Arbitrary Bus-to-Bus / Track Routing, Resampling & VCA / Link Faders | Mixing & Routing | High | Medium | Yes | Done |
| `PARITY-12` | Tier 2 | Sample Library Collections, Tags, Multi-Folder Watch & Similarity | Browser & Asset Search | High | Medium–High | None (local DB) | Done |
| `PARITY-13` | Tier 2 | Multi-Output Audio Interface Routing & Cue / Headphone Bus | Mixing & Audio I/O | High | Medium | Optional | Done |
| `PARITY-14` | Tier 2 | Raising Project Caps (16 Tracks, 32 Scenes, 1,024 Notes, 1,024 Regions) | Project Capacity & Scale | High | Medium–High | Yes / Profile | Done |
| `PARITY-15` | Tier 3 | Interactive Patch Editor for Built-In Synths & User Synth Presets | Instruments & Sound Design | High | High | Yes | Partial: left: filter resonance and filter envelope, LFOs and mod matrix, internal FX, automation and MIDI learn of synth settings |
| `PARITY-16` | Tier 3 | Real-Time Elastic Audio Warping, Stretch Modes & Edge-Drag Stretch | Audio Engine & Warping | High | High | Yes | Done |
| `PARITY-17` | Tier 3 | Multi-Pad Drum Rack (16–128 Pads, Per-Pad FX/Sends/Choke/Vel Layers) | Instruments & Drums | High | High | Yes | Done |
| `PARITY-18` | Tier 3 | Reusable Automation Clips (FL) & Per-Clip Modulation Envelopes (Live) | Automation & Modulation | High | High | Yes | Done |
| `PARITY-19` | Tier 3 | External Clock & Network Sync (Ableton Link, MIDI Clock In/Out, MTC, OSC) | Sync & Hardware | High | High | Yes | Implemented: MTC output, OSC and Ableton Link are in (PR 1019, 1023); not tried with a real Link peer, OSC app or MTC hardware (owner check) |
| `PARITY-20` | Tier 3 | Multi-Output Instrument Plugin Routing (Separate Mixer Channels) | Plugins & Mixing | High | High | Yes | Done |
| `PARITY-21` | Tier 3 | Bidirectional Control Surfaces (MCU/HUI/Push/FLkey) & Curve/Relative Learn | Hardware & Control | High | High | Yes | Partial: left: an Ableton Push profile |
| `PARITY-22` | Tier 4 | Standard MIDI File Export (`.mid`) | Export & Interchange | Medium | Low | None | Done |
| `PARITY-23` | Tier 4 | Persistent Contextual Hint Bar & Global Command Palette (`Ctrl+K`) | Workspace UX & Discovery | Medium | Low | None | Done |
| `PARITY-24` | Tier 4 | Expanded Tempo Range (20–999 BPM, Fractional), Ramps, Tap Tempo & Nudge | Transport & Tempo | Medium | Low–Medium | Yes (ramps) | Done |
| `PARITY-25` | Tier 4 | Per-Slot Host Dry/Wet Mix Knob & Dynamic FX Slot Limit (`>8` Slots) | Mixing & Racks | Medium | Low–Medium | Yes | Done |
| `PARITY-26` | Tier 4 | Console Channel-Strip Utilities (Polarity Invert, Split Stereo Pan, Delay) | Mixing & Routing | Medium | Low–Medium | Yes | Done |
| `PARITY-27` | Tier 4 | Dedicated External Instrument & Hardware Audio Insert Devices (+ Ping) | Hardware Integration | Medium | Medium | Yes | Done |
| `PARITY-28` | Tier 4 | Channel Rack Per-Channel Sampler Controls (AHDSR/Loop/Filter) & Split | Channel Rack & Drums | Medium | Medium | Yes | Done |
| `PARITY-29` | Tier 4 | Groove Pool, Groove Extraction & Non-Destructive Humanization | MIDI & Timing | Medium | Medium | Yes | Partial: left: strength and random amount for grooves on audio clips |
| `PARITY-30` | Tier 4 | FL-Style Slide/Porta Notes, Note Colour Groups & Velocity Deviation | MIDI & Piano Roll | Medium | Medium | Yes | Done |
| `PARITY-31` | Tier 4 | Advanced Session Clip Launch Modes (Gate/Toggle/Legato/Scene BPM & Follow) | Live Session Performance | Medium | Medium | Yes | Done |
| `PARITY-32` | Tier 4 | Resizable Track Heights, Collapsible Track Folders & Track Playlists/Versions | Arrangement & Comping | Medium | Medium | Yes | Partial: left: folding a collapsed folder in the Mixer (heights, Song folders, versions and playlists are in) |
| `PARITY-33` | Tier 4 | Automation Draw/Transform Tools & Expanded Targets (Master/Bus/Tempo/Rack) | Automation & Modulation | Medium | Medium | Yes | Partial: left: a tempo automation lane (mute, bypass and Channel Rack lanes are in, project format 158; not heard in the app) |
| `PARITY-34` | Tier 4 | Real-Time Modulator Devices (LFO, Envelope Follower, Shaper, Peak Ctrl) | Sound Design & Modulation | Medium | Medium | Yes | Implemented: LFO, envelope follower (the peak controller role), Shaper and formula remapper (project format 155); not heard in the app (owner check) |
| `PARITY-35` | Tier 4 | Turnkey In-Project Stem Separation Directly onto Aligned Tracks | AI / Audio Tooling | Medium | Medium | None | Done |
| `PARITY-36` | Tier 4 | Lossy Export (MP3, OGG, M4A/AAC), Mono/Metadata & Multi-Format Batch | Export & Delivery | Medium | Medium | Optional | Partial: left: split mono, and stems rendered in the same pass as the copies |
| `PARITY-37` | Tier 4 | Parallel Audio Effect Racks & Modular Signal Patching (Rack / Patcher) | Mixing & Sound Design | Medium | High | Yes | Partial: left: frequency-split and mid/side chains, a modular patcher (parallel chains are in) |
| `PARITY-38` | Tier 4 | Additional Plugin Standards (CLAP, ARA2) & Process Sandboxing | Plugin Hosting | Medium | High | Optional | Done in code: CLAP hosting, the sandbox and ARA2 (VST3) are in; VST2 is not planned; no commercial CLAP or ARA plug-in has been tried |
| `PARITY-39` | Tier 4 | Note-Level Vocal Pitch/Time Editor (Newtone) & Audio/Spectral Editor (Edison) | Audio Editing & DSP | Medium | High | Yes | Partial: left: editing formants on their own (note pitch, timing, length and vibrato editing and a waveform and spectrogram audio clip editor are in) |
| `PARITY-40` | Tier 5 | Customizable Keymaps, Themes / Skins & Interface Scaling | Customization & A11y | Low | Medium | None | Done |
| `PARITY-41` | Tier 5 | Polyphonic Aftertouch, Program Change Sequencing, SysEx & MIDI 2.0 (UMP) | Advanced MIDI | Low | Medium | Yes | Implemented: poly aftertouch is drawn in Piano Roll lanes and played, SysEx librarian and MIDI 2.0 transport are in; Windows hand check pending (owner check) |
| `PARITY-42` | Tier 5 | User-Facing Scripting Surface / Device SDK & Cloud Collaboration | Extensibility & Collab | Low | Medium–High | Optional | Partial: left: collaboration sync and merging (project diff and script console are in) |
| `PARITY-43` | Tier 5 | Video Track & Timecode Scoring Workflow | Scoring & Post | Low | High | Yes | Not started |

---

## Tier 1 — High Priority, Low–Medium Effort (Immediate Quick Wins)

High daily impact on onboarding, recording readiness, and basic production tasks with minimal architectural risk.

### `PARITY-01` — Recent Projects List & Custom/Default Project Templates
- **Area:** Onboarding, Search & Workspace UX | **Priority:** High | **Effort:** Low | **Format Bump:** None | **Status:** Done
- **Confidence:** `Inferred` (absence verified on `main` in `src/ApplicationToolbar.h:88`, `src/ProjectController.h:171-581`)
- **What it does:** Lets producers reopen recently saved/opened sessions directly from `File > Open recent`, save any configured layout (routing, buses, returns, plugins, BPM) as a named template or Default Startup Template, and spawn new projects from a template instead of a fixed empty session.
- **Trigger / Inputs / Expected Output:** User opens `File > Open recent > <project>`, `File > New from template > <template>`, or `File > Save as template...` / `Set as default template`. Expected output: selected recent session opens cleanly (removing missing files on prompt/cleanup), or a fresh unsaved project populates from the chosen/default template.
- **Current Code Touchpoints:** `src/ApplicationToolbar.h:88`, `src/ProjectController.h:171,581,878`, `src/MainComponent.h:351` (startup load), `tests/ProjectControllerTests.cpp`, `tests/ApplicationToolbarTests.h`.
- **Suggested Tests & Acceptance:** MRU cap/deduplication/disambiguation tests, template sanitization and round-trip load tests, missing-file cleanup, submenu population and stale-menu guard checks. Windows manual verification of file dialogs and restart persistence.

### `PARITY-02` — Audio Input Auto-Enable Edge Case
- **Area:** Audio I/O & Recording Readiness | **Priority:** High | **Effort:** Low | **Format Bump:** None | **Status:** Done
- **Confidence:** `Confirmed from repo code/docs` (`src/MainComponent.h:285`; `docs/COMPETITIVE_AUDIT.md` B10)
- **What it does:** Opens default audio input channels cleanly when an input device is available (instead of initializing `0` inputs at startup), and alerts/guides the user cleanly if arming a track while zero inputs are enabled.
- **Trigger / Inputs / Expected Output:** App boots on a machine with a microphone or audio interface, OR user clicks Arm on an audio track when no input channels are active. Expected output: default stereo input pair opens automatically (falling back safely to `(0, 2)` output-only if no input hardware exists or hardware denies input), and arming with 0 active inputs prompts/links directly to Audio Settings instead of silently capturing silence.
- **Current Code Touchpoints:** `src/MainComponent.h:285` (`audio.initialiseWithDefaultDevices(0, 2)`), saved audio device state initialization, track record-arm guard in `src/ProjectController.h` / track strip UI.
- **Suggested Tests & Acceptance:** Mock/headless device setup tests verifying `(2, 2)` attempt with `(0, 2)` fallback when no input channels exist, plus arming refusal/warning test with 0 inputs. Requires Windows WASAPI/ASIO hardware capture testing.

### `PARITY-03` — Broader Audio Import Formats (FLAC, AIFF, OGG, M4A/AAC, REX)
- **Area:** Media Formats & Sample Browser | **Priority:** High | **Effort:** Low–Medium | **Format Bump:** None | **Status:** Done
- **Confidence:** `Confirmed from repo code/docs` (`src/AudioClipImport.h:35-53`, `src/SamplePreviewRender.h:38,98`, `src/AudioRelink.h:42-43`, `src/SampleBrowser.h:52`; `docs/COMPETITIVE_AUDIT.md` A6)
- **What it does:** Expands sample browser scanning, preview rendering, timeline/Session clip import, Explorer drag-and-drop, and missing-audio relink beyond `.wav`/`.mp3` to `.flac`, `.aiff`/`.aif`, `.ogg` (and Windows Media Foundation `.m4a`/`.aac`), since JUCE already provides readers for FLAC, AIFF, and Ogg Vorbis. (Note: `.rex` requires third-party SDK/license review before adding.)
- **Trigger / Inputs / Expected Output:** User browses, previews, drags in, imports, or relinks a `.flac`, `.aiff`, or `.ogg` sample pack file. Expected output: file appears in `SampleBrowser`, auditions pitch/tempo-matched, imports into clip/pad storage, and relinks cleanly.
- **Current Code Touchpoints:** `src/AudioClipImport.h:35-36` (extension filter), `src/SamplePreviewRender.h:38,98`, `src/AudioRelink.h:42-43`, `src/SampleBrowser.h:52`, Explorer drop handler in `src/MainComponent.h`, `CMakeLists.txt` (verify `JUCE_USE_FLAC`/`JUCE_USE_OGGVORBIS`).
- **Suggested Tests & Acceptance:** Unit/integration tests encoding small test `.flac`, `.aiff`, `.ogg` buffers via JUCE writers and importing/previewing/relinking them through `AudioClipImport`, `SamplePreviewRender`, and `AudioRelink`; verify invalid/corrupt files return clear errors. Separate license check required for M4A/REX codecs.

### `PARITY-04` — Piano Roll Vertical Zoom, Triplet/Fine/Free Grid Snap & High-Res Expression Curves
- **Area:** MIDI Editing & Piano Roll | **Priority:** High | **Effort:** Low (Part 1) / Medium (Part 2) | **Format Bump:** None (Part 1) / Yes (Part 2) | **Status:** Done
- **Confidence:** `Confirmed from repo code/docs` (`src/PianoRollEditor.h:57-67`, `src/PianoRollSequence.h:18-45`; `docs/FEATURE_CHECKLIST.md`)
- **What it does:** Adds vertical key-row zoom (pinch / `Ctrl+Wheel` / zoom slider), triplet/fine/off grid quantization (`1/32`, `1/64`, `1/4T`, `1/8T`, `1/16T`, `1/32T`, `Off` free draw/move), and in Part 2 lifts the 8-point cap on `NoteExpression` curves (`bendCents`, `pressure`, `slide`) for smooth vibrato and continuous MPE gestures.
- **Trigger / Inputs / Expected Output:** User changes Snap menu to `1/8T` or `Off` and draws/drags notes; holds vertical-zoom shortcut to resize piano key rows; draws fine pitch-bend curves >8 points. Expected output: quantized edits snap to exact triplet/64th ticks (`960 PPQ` is already divisible by `3` -> 160/80/40 ticks!) or free 1-tick placement; view scales cleanly without hiding the keyboard ruler.
- **Current Code Touchpoints:** `src/PianoRollEditor.h:57-67` (only `1/16`, `1/8`, `1/4` snap items), row-height constants in `src/PianoRollEditor.h`, `src/PianoRollSequence.h:18-45` (`NoteExpression::points = 8`, `ticksPerBeat = 240 * 4` note-tick math).
- **Suggested Tests & Acceptance:** Quantize/snap math tests for `1/32`, `1/64`, `1/8T`, `1/16T`, and `Off` in Piano Roll tests; hit-testing & coordinate transform tests across min/max vertical zoom; Part 2 expression interpolation and project save/load round-trip tests.

---

## Tier 2 — High Priority, Medium Effort (Core Daily Producer Workflow)

Core composition, arrangement, routing, and library workflows used in almost every session.

### `PARITY-05` — Inline Arrangement Automation Lanes & Automation-Follows-Clips Editing
- **Area:** Automation & Arrangement | **Priority:** High | **Effort:** Medium | **Format Bump:** None (or Optional lock-automation toggle) | **Status:** Done
- **Confidence:** `Inferred` (absence verified in `src/TimelineView.h:3073-3090,3888`)
- **What it does:** Lets users toggle automation lanes directly under each track row in the Song timeline (`A` / Automation toggle, Ableton-style) and keeps envelope points synchronized automatically when Song clips are moved, copied, duplicated, trimmed, or split ("Automation Follows Clips" lock toggle).
- **Trigger / Inputs / Expected Output:** User toggles Automation View in Song, selects a track/plugin parameter on that track row, edits breakpoints over audio/MIDI waveforms, and drags/duplicates/splits a region with Follow-Clips enabled. Expected output: automation aligns pixel-for-pixel under the track's clips, and clip operations move/duplicate/slice underlying automation points cleanly in one Undo step.
- **Current Code Touchpoints:** `src/TimelineView.h:3073-3090,3888` (currently one separate `TrackAutomationEditor` pane at the bottom), `src/Automation.h`, `src/Timeline.h`, `src/CommandEngine.h`/`.cpp` (clip move/duplicate/split commands).
- **Suggested Tests & Acceptance:** Command/Undo tests for moving, duplicating, and splitting regions with automation-follow enabled vs disabled, multi-track boundary clipping, and UI geometry/hit-testing tests for inline lane expansion.

### `PARITY-06` — Arbitrary MIDI CC Lanes in Piano Roll (CC1, CC64, CC11, Pitch Bend)
- **Area:** MIDI Editing & Piano Roll | **Priority:** High | **Effort:** Medium | **Format Bump:** Yes | **Status:** Done
- **Confidence:** `Confirmed from repo code/docs` (`src/PianoRollEditor.h:40`; `docs/COMPETITIVE_AUDIT.md` B1)
- **What it does:** Generalizes the bottom Piano Roll editor lane beyond Velocity and per-note MPE so producers can draw, ramp, and edit clip-level MIDI CC curves (CC1 Mod Wheel, CC64 Sustain, CC11 Expression, Pitch Bend, Channel Pressure, and any CC 0–127) and send them cleanly to VST3 instruments, internal synths, and external MIDI outputs.
- **Trigger / Inputs / Expected Output:** User picks `CC 1 (Mod Wheel)` or `CC 64 (Sustain)` in the Piano Roll lower-lane selector and draws step or sloped CC events. Expected output: events store deterministically in the clip model, interpolate/emit on transport playback and loop wrap cleanly (e.g. releasing sustain on stop/wrap), and import/export cleanly with `.mid` files.
- **Current Code Touchpoints:** `src/PianoRollEditor.h:40`, `src/PianoRollSequence.h`, `src/SessionProject.h`/`.cpp`, `src/ToneEngine.h` (playback emission alongside notes & `dispatchTrackNote`), `src/CommandEngine.h`/`.cpp`.
- **Suggested Tests & Acceptance:** Data-model validation/undo tests, save/load round-trip tests, sample-accurate audio-thread emission + sustain/CC reset on stop/loop/seek tests (zero audio-thread allocations).

### `PARITY-07` — Consolidate Selection / Render-in-Place & Freeze-to-Flatten
- **Area:** Arrangement & Rendering | **Priority:** High | **Effort:** Medium | **Format Bump:** None | **Status:** Done
- **Confidence:** `Confirmed from repo code/docs` (`src/FreezeCommands.h:6-24`; `docs/COMPETITIVE_AUDIT.md` B9)
- **What it does:** Adds FL/Ableton-style **Consolidate Selected Clips / Time Selection** (bounces selected MIDI/audio/pattern clips or loop range into a new Song audio clip and inserts it cleanly on the timeline) and **Flatten Frozen Track** (commits a frozen track's audio permanently and frees its instrument/FX slots).
- **Trigger / Inputs / Expected Output:** User selects one or more Song clips (or time selection on a track) and runs `Consolidate selection` (e.g., `Ctrl+Alt+C`), or clicks `Flatten` on a frozen track. Expected output: background offline render captures exact clip/track output + tail option, creates a portable project audio asset, replaces/creates the resulting Song region in one Undo step, and (on Flatten) removes source instruments/plugins cleanly.
- **Current Code Touchpoints:** `src/FreezeCommands.h:6-24`, `src/StemCapture.h`, `src/WavExport.h`, `src/Timeline.h`, `src/TimelineView.h`, `src/CommandEngine.h`/`.cpp`.
- **Suggested Tests & Acceptance:** Command/Undo/Redo tests for Consolidate & Flatten, latency/tail length alignment checks, error handling on failed/cancelled render without corrupting clips, and automated verification of resulting timeline audio alignment.

### `PARITY-08` — Non-Destructive Per-Clip Pitch Transpose, Fine Detune & Formant Controls
- **Area:** Arrangement & Audio Editing | **Priority:** High | **Effort:** Medium | **Format Bump:** Yes | **Status:** Done
- **Confidence:** `Inferred` (absence verified in `src/Timeline.h:292-320`)
- **What it does:** Lets users transpose audio (and/or MIDI) regions non-destructively in semitones (`-48..+48`) and cents (`-50..+50`), optionally preserving vocal/instrument formants, directly from the clip inspector or timeline without bouncing new WAV files.
- **Trigger / Inputs / Expected Output:** User selects an audio region and adjusts `Pitch` (`+3 st`), `Fine` (`-12 ct`), or `Formant Preserve`. Expected output: clip pitch shifts during Song playback and export while keeping timing matched to tempo/warp markers; source WAV on disk stays untouched.
- **Current Code Touchpoints:** `src/Timeline.h:292-320` (`timeline::Region`), `src/ArrangementWarp.h`, `src/TempoWarp.h`, `src/SamplePreviewRender.h` (already supports key-shift math), `src/TimelineView.h`, `src/CommandEngine.h`/`.cpp`.
- **Suggested Tests & Acceptance:** Command round-trip & bounds validation tests, project serialization tests, DSP pitch-accuracy & duration-preservation tests across sample rates, and zero audio-thread allocation verification.

### `PARITY-09` — Per-Track Real-Time MIDI Effect Chains (MIDI FX Rack)
- **Area:** MIDI & Track Architecture | **Priority:** High | **Effort:** Medium | **Format Bump:** Yes | **Status:** Done
- **Confidence:** `Confirmed from repo code/docs` (`docs/COMPETITIVE_AUDIT.md` B2; live-input-only arp/note-repeat/scale live in `src/TopBar.h:164-175`)
- **What it does:** Moves Arpeggiator, Chord Generator, Scale Constrain, Velocity Curve/Randomizer, Note Length, and Note Echo/Repeat into an ordered per-track pre-instrument **MIDI FX chain** that processes both live MIDI input **and** scheduled Session/Song clips in real time (and optionally records/commits generated MIDI output).
- **Trigger / Inputs / Expected Output:** User inserts `Arpeggiator -> Scale` before a track's synth or VST3 instrument, plays chords from a clip or keyboard, and optionally clicks `Record MIDI FX Output` / `Commit`. Expected output: notes pass deterministically through the track's MIDI FX chain on the audio thread with clean note-off tracking when bypassed, edited, or stopped.
- **Current Code Touchpoints:** `src/TopBar.h:164-175`, `src/PluginState.h`, `src/ToneEngine.h:598` (`dispatchTrackNote`), MIDI generator utilities in `src/`, `src/SessionProject.h`, `src/PluginPanel.h`.
- **Suggested Tests & Acceptance:** Sample-accurate arpeggiator/scale/chord transform tests, stuck-note tests when toggling bypass or stopping transport mid-arp, and lock/allocation-free audio-callback checks.

### `PARITY-10` — Simultaneous Multi-Device MIDI Input & Per-Track MIDI Input Routing
- **Area:** MIDI & Hardware I/O | **Priority:** High | **Effort:** Medium | **Format Bump:** Yes | **Status:** Done
- **Confidence:** `Inferred` (single connection verified in `src/MidiInputDeviceManager.h:22-75`; absence of per-track input filter verified in `src/TrackMixer.h:17-45`)
- **What it does:** Supports opening multiple USB MIDI controllers/keyboards concurrently (e.g., 88-key controller + pad controller + foot pedal) and gives each track an explicit `MIDI Input Device` + `Channel (All / 1–16)` selector + `Monitor (Auto / In / Off)`.
- **Trigger / Inputs / Expected Output:** User enables two MIDI controllers in MIDI Preferences, sets Track 1 to `Controller A / Ch 1` and Track 2 to `Pad Controller / Ch 10`, arms both tracks, and plays simultaneously. Expected output: each track receives only its filtered port/channel events without cross-talk, hot-plug reconnects individually, and panic/disconnect clears held gates per port cleanly.
- **Current Code Touchpoints:** `src/MidiInputDeviceManager.h:22-83`, `src/MidiInputPanel.h:34-138`, `src/MidiInputEngine.h`, `src/TrackMixer.h:17-45` (`TrackSettings`), `src/ToneEngine.h`, `src/MainComponent.h`.
- **Suggested Tests & Acceptance:** Multi-pipe routing tests with simulated concurrent devices, channel filtering & hot-plug disconnect note-off tests, save/load persistence tests. Windows physical multi-controller tests flagged as separate manual acceptance.

### `PARITY-11` — Arbitrary Bus-to-Bus / Track-to-Track Audio Routing, Resampling & VCA / Link Faders
- **Area:** Mixing & Routing | **Priority:** High | **Effort:** Medium | **Format Bump:** Yes | **Status:** Done
- **Confidence:** `Confirmed` for bus hierarchy & VCA (`src/SessionCapacity.h:32-34` — *"Every bus feeds only the master"*; `docs/COMPETITIVE_AUDIT.md` B4); `Inferred` for Resampling input
- **What it does:** Lets group buses route into other buses (submix stems -> Mix Bus -> Master) with cycle detection and full PDC latency compensation, adds a **Resampling / Internal Bus** recording input so producers can print master/bus/track output straight to an audio track, and adds **VCA / Linked Faders** so relative balances scale proportionally without summing into a bus.
- **Trigger / Inputs / Expected Output:** User routes `Kick` & `Bass` -> `Bus 1 (Low End)` -> `Bus 2 (Music Stem)` -> `Master`; assigns Drum Tracks to `VCA 1`; or sets Track 8 audio input to `Resample: Master` and records. Expected output: cycle-free topological processing preserves exact latency alignment, VCA moves scale member gains cleanly, and Resampling captures live audio zero-bounce.
- **Current Code Touchpoints:** `src/SessionCapacity.h:32-34`, `src/TrackMixer.h`, `src/ToneEngine.h` (bus summing & PDC delay lines), mixer Routing view, `src/SongRecording.h`.
- **Suggested Tests & Acceptance:** Cycle-detection command refusal tests, topological bus latency compensation tests, VCA relative-gain scaling/automation tests, and lock-free Resampling buffer capture tests.

### `PARITY-12` — Sample & Asset Library Organization (Collections, Tags, Multi-Folder Watch & Similarity)
- **Area:** Browser & Asset Search | **Priority:** High | **Effort:** Medium–High | **Format Bump:** None (user-local index/metadata) | **Status:** Done
- **Confidence:** `Confirmed` for tagging (`docs/COMPETITIVE_AUDIT.md` C9); `Inferred` for multi-folder watch & similarity (`src/SampleBrowser.h:20-61,178` scans one active folder at a time)
- **What it does:** Turns the single-folder `SampleBrowser` into a persistent multi-folder library with pinned Places, color-coded Favorites/Collections, user & auto-parsed tags (instrument, BPM, key, one-shot vs loop), instant background file indexing/watching, and optional spectral/MFCC "Find Similar Sounds" search.
- **Trigger / Inputs / Expected Output:** User pins multiple sample pack root folders, right-clicks samples to add to `Drums / Punchy` collection or tag `kick` + `128 BPM`, filters by tags + BPM range, or clicks `Show Similar`. Expected output: results appear immediately from cached local metadata without blocking the UI or audio threads, and watched folders auto-refresh.
- **Current Code Touchpoints:** `src/SampleBrowser.h:20-61,178`, `src/MainComponent.h` (app data storage), existing BPM/key detection workers.
- **Suggested Tests & Acceptance:** Background scanner & corrupt-index recovery tests, tag/collection/filter query tests, multi-root search performance tests, and clean cancellation on window close.

### `PARITY-13` — Multi-Output Audio Interface Routing & Cue / Headphone Monitoring Bus
- **Area:** Mixing & Hardware I/O | **Priority:** High | **Effort:** Medium | **Format Bump:** Optional | **Status:** Done
- **Confidence:** `Confirmed from repo code/docs` (`src/MainComponent.h:285`; `docs/COMPETITIVE_AUDIT.md` B5, B10)
- **What it does:** Exposes all physical output pairs of a multi-channel audio interface (e.g., Out 1/2, Out 3/4, Out 5/6), adds a dedicated **Cue / Solo-in-Place / Pre-Listen** bus (for headphones/DJ cueing & metronome/browser audition routing separate from Main Out), and allows direct hardware routing per track/bus/master.
- **Trigger / Inputs / Expected Output:** Performer routes Main Mix to `Ext Out 1/2` and sets Cue/Metronome/Browser Preview to `Ext Out 3/4`, toggling `Cue` on unlaunched clips or tracks during live performance. Expected output: audience hears only `1/2` while performer auditions upcoming clips and click privately on `3/4`.
- **Current Code Touchpoints:** `src/MainComponent.h:285`, audio settings panel, `src/ToneEngine.h` (multi-channel device buffer mapping & browser preview output routing), `src/TrackMixer.h`.
- **Suggested Tests & Acceptance:** Engine output-buffer routing tests across >2 channel devices (verifying silence on unassigned outputs and isolation between Main and Cue buses). Manual multi-channel ASIO verification required.

### `PARITY-14` — Raising Supported Project Caps (16 Tracks, 32 Scenes, 1,024 Notes, 1,024 Regions)
- **Area:** Project Capacity & Scale | **Priority:** High | **Effort:** Medium–High | **Format Bump:** Yes (or profile promotion + collection scaling) | **Status:** Done
- **Confidence:** `Confirmed from repo code/docs` (`CMakeLists.txt:8-9`, `src/SessionCapacity.h:7-25`, `src/PianoRollSequence.h:60-65`, `src/Timeline.h:54`; `docs/COMPETITIVE_AUDIT.md` B8; `docs/ROADMAP.md` `T1-04`)
- **What it does:** Completes the `T1-04` capacity graduation from the 16-track / 32-scene cap to 32/64+ (or dynamic tracks/scenes) and lifts the fixed `maxNotes = 1024` per Piano Roll clip and `maxRegions = 1024` per Song timeline so full-length complex arrangements never hit arbitrary structural ceilings.
- **Trigger / Inputs / Expected Output:** User adds track 17+, scene 33+, imports a dense classical/MIDI clip (>1,024 notes), or arranges a 5-minute EDM/film track (>1,024 audio slices/clips). Expected output: edits succeed without hitting fixed caps while preserving real-time callback headroom via pre-allocated / pooled audio-thread snapshots.
- **Current Code Touchpoints:** `CMakeLists.txt:8-10`, `src/SessionCapacity.h:7-25`, `src/PianoRollSequence.h:60-85` (`std::array<std::uint32_t, maxNotes>`), `src/Timeline.h:54,464`, `src/ToneEngine.h`, `docs/UNIVERSAL_TRACKS.md`.
- **Suggested Tests & Acceptance:** Pass `T1-04` D/E real-time performance & peak-memory gates (`32`/`64` benchmark tests), high-note MIDI import/undo/snapshot stress tests, and zero audio-callback allocation tests.

---

## Tier 3 — High Priority, High Effort (Pro Architecture, Instruments & Hardware)

Large architectural systems best tackled in staged, spec-driven PR series.

### `PARITY-15` — Full Interactive Patch Editor for Built-In Synths & User Synth Preset Saving
- **Area:** Instruments & Sound Design | **Priority:** High | **Effort:** High | **Format Bump:** Yes | **Status:** Partial: left: filter resonance and filter envelope, LFOs and mod matrix, internal FX, automation and MIDI learn of synth settings
- **Confidence:** `Inferred` (`src/SynthEngine.h:288` defines 50 `constexpr` factory presets; `src/SoundSettingsMenu.h:3-14` exposes only discrete drum/string parameter offsets)
- **What it does:** Builds an interactive synthesizer UI and continuous parameter model (oscillator wavetable/FM/morph, filter type/cutoff/resonance/env, dual ADSR/MSEG envelopes, LFOs, mod matrix, unison/detune, internal FX) so producers can design patches from scratch rather than choosing static factory presets, plus user `.alienpreset` save/load/browser integration.
- **Trigger / Inputs / Expected Output:** User opens a track's built-in Synth Editor, tweaks oscillator wave/FM index, filter cutoff, ADSR, and saves `My Reece Bass`. Expected output: parameters update audio smoothly (zipper-free), expose automation & MIDI learn targets, and save/reload cleanly per project and as reusable user presets.
- **Current Code Touchpoints:** `src/SynthEngine.h:288`, `src/SoundSettingsMenu.h`, `src/TrackMixer.h`, `src/SessionProject.h`, `src/PresetBrowser.h` / `src/CommandEngine.h`.
- **Suggested Tests & Acceptance:** Continuous parameter bounds/smoothing tests, user preset JSON round-trip & backward-compatibility tests for all 50 factory presets, automation & MIDI-learn binding tests, zero allocation in synth render loop.

### `PARITY-16` — Real-Time Elastic Audio Warping, Selectable Stretch Modes & Edge-Drag Stretch
- **Area:** Arrangement & Audio Engine | **Priority:** High | **Effort:** High | **Format Bump:** Yes | **Status:** Done
- **Confidence:** `Confirmed from repo code/docs` (`docs/WARP_MARKERS.md`, `src/TempoWarp.h:8-9`, `src/ArrangementWarp.h:27-35` — offline pre-render caches pause playback during marker/tempo edits)
- **What it does:** Replaces offline warp-cache pauses with a streaming real-time time-stretcher supporting selectable algorithms (**Beats/Transients**, **Tones**, **Texture**, **Re-Pitch**, **Complex/Stretch Pro**), plus **Alt/Stretch-Edge Dragging** directly on timeline regions to stretch clips visually without interrupting transport playback.
- **Trigger / Inputs / Expected Output:** User drags a warp marker, edits live Song tempo, switches stretch mode to `Re-Pitch` or `Beats (Preserve Transients)`, or Alt-drags a clip's right edge while playback runs. Expected output: audio updates continuously in real time without transport interruption, preserving transient punch on drums and harmonic clarity on vocals.
- **Current Code Touchpoints:** `src/ArrangementWarp.h`, `src/TempoWarp.h`, `src/Timeline.h`, `src/TimelineView.h`, `src/ToneEngine.h` (real-time resampler / streaming phase vocoder or WSOLA worker), `docs/WARP_MARKERS.md`.
- **Suggested Tests & Acceptance:** Real-time continuous playback tests across live tempo ramps/warp edits, stretch-mode accuracy tests (pitch shift in Re-Pitch vs constant pitch in Beats/Complex), zero audio-thread blocking/allocations, plus Windows listening tests.

### `PARITY-17` — Full-Featured Multi-Pad Drum Rack (16–128 Pads, Per-Pad FX/Sends/Outputs, Custom Choke & Velocity Layers)
- **Area:** Instruments, Samplers & Drums | **Priority:** High | **Effort:** High | **Format Bump:** Yes | **Status:** Done
- **Confidence:** `Confirmed from repo code/docs` (`src/DrumSampler.h:8,38-56` hardcodes `drumPadCount = 8` and fixed choke on pads `3`–`4`; `docs/ROADMAP.md`)
- **What it does:** Upgrades the 8-pad `DrumSampler` into an Ableton Drum Rack / FL FPC-class instrument supporting 16–128 pads, multi-velocity / round-robin sample layers per pad, user-assignable choke groups, per-pad pitch/envelope/filter/pan/gain, per-pad insert FX chains, return sends, and optional separate mixer output routing per pad.
- **Trigger / Inputs / Expected Output:** User loads a 16-pad or 64-pad sliced kit, assigns multi-velocity snare layers, sets Hi-Hat Open & Pedal to Choke Group 1, adds saturation on only the Snare pad, and sends Kick/Snare to separate mixer strips. Expected output: velocity picks layers deterministically, choke stops active voices sample-accurately, and per-pad FX/sends mix cleanly.
- **Current Code Touchpoints:** `src/DrumSampler.h:8-56`, `src/SessionProject.h`, `src/PluginState.h`, `src/ToneEngine.h`, Drum pad UI panel, `docs/DRUM_AUTO_SLICING.md`.
- **Suggested Tests & Acceptance:** Velocity-zone/round-robin selection tests, arbitrary choke-group cut-off tests, per-pad DSP allocation/bounds tests, and backward-compatible load tests for legacy 8-pad projects.

### `PARITY-18` — Reusable Automation Clips (FL) & Per-Clip Modulation Envelopes (Ableton)
- **Area:** Automation & Modulation | **Priority:** High | **Effort:** High | **Format Bump:** Yes | **Status:** Done
- **Confidence:** `Inferred` (absence verified in `src/SessionProject.h:61-71` and `src/Automation.h:10-30`)
- **What it does:** Supports **Reusable Automation Clips** (shared pattern-like curve assets that can be placed multiple times on the timeline, linked or made unique, stretched, or flipped) and **Per-Clip Relative Modulation Envelopes** inside MIDI/audio clips (multiplicative/bipolar offset modulation layered on top of track automation, Ableton-style).
- **Trigger / Inputs / Expected Output:** User converts an automation section into a reusable Automation Clip and places linked copies across choruses, OR opens an audio/MIDI clip's Envelope view to draw a 1-bar filter wobble that loops independently of clip length. Expected output: editing one linked automation clip updates every instance; clip envelopes transpose/offset cleanly relative to underlying track automation.
- **Current Code Touchpoints:** `src/Automation.h`, `src/SessionProject.h:61-71` (`SessionProjectClip` / `SharedPianoRoll`), `src/Timeline.h`, `src/TimelineView.h`, `src/ToneEngine.h`.
- **Suggested Tests & Acceptance:** Linked vs unique automation-clip tests, unlinked/linked clip-envelope evaluation math (additive/multiplicative composition with track automation), undo/redo & project save/load round-trips.

### `PARITY-19` — External Clock & Network Sync (Ableton Link, MIDI Clock In/Out, MTC/SMPTE, OSC)
- **Area:** Sync, External Hardware & Network | **Priority:** High | **Effort:** High | **Format Bump:** Yes | **Status:** Implemented: MTC output, OSC and Ableton Link are in (PR 1019, 1023); not tried with a real Link peer, OSC app or MTC hardware (owner check)
- **Confidence:** `Confirmed from repo code/docs` (`src/MidiOutputTarget.h:14` defines `sendClock`, while `src/MidiOutputEngine.h:52` & `src/MidiInputEngine.h:14` reject status `> 0xEF`; `docs/COMPETITIVE_AUDIT.md` A2)
- **What it does:** Implements **Ableton Link** jam sync (beat/phase/tempo sync across LAN peers), **MIDI Clock Out & In** (24 PPQN + Start/Stop/Continue), **MTC / SMPTE** timecode sync, and **OSC** transport/parameter telemetry.
- **Trigger / Inputs / Expected Output:** Producer enables Link on the top bar to jam in phase with hardware/laptops, toggles `Send Clock` on a `MidiOutputTarget` to drive an external drum machine, or slaves transport to incoming MIDI Clock. Expected output: transport locks phase cleanly without audio-thread blocking or jitter spikes, and external gear starts/stops on beat.
- **Current Code Touchpoints:** `src/MidiOutputTarget.h:14`, `src/MidiOutputEngine.h:49-65` (whitelist `0xF8`/`0xFA`/`0xFB`/`0xFC`), `src/MidiInputEngine.h:13-16`, `src/ToneEngine.h`, `docs/P0_IMPLEMENTATION_SPEC.md` (`WS-2`).
- **Suggested Tests & Acceptance:** Deterministic 24-PPQN clock division & drift/phase math tests, start/stop/continue edge tests, mock Link peer tempo-follow tests, zero audio-callback locks/allocs; requires real hardware & multi-device Link tests.

### `PARITY-20` — Multi-Output Instrument Plugin Routing (Separate Mixer Channels per Bus)
- **Area:** Plugins & Mixing | **Priority:** High | **Effort:** High | **Format Bump:** Yes | **Status:** Done
- **Confidence:** `Confirmed from repo code/docs` (`src/PluginHost.h:41-75` enforces stereo-only layouts and switches off extra buses; `docs/COMPETITIVE_AUDIT.md` B6)
- **What it does:** Allows multi-out VST3 instruments (drum samplers, Kontakt, orchestral libraries) to activate auxiliary output buses (e.g., Kick -> Out 1/2, Snare -> Out 3/4, Hats -> Out 5/6) and route each bus onto independent mixer channels with dedicated FX, pan, sends, and automation.
- **Trigger / Inputs / Expected Output:** User loads a multi-out drum VST3, activates Outputs 2–8 in the plugin wrapper, and routes each auxiliary bus to separate tracks/submix channels. Expected output: plugin audio buffers process cleanly without re-allocating on the audio thread, and PDC aligns all multi-out stems in phase.
- **Current Code Touchpoints:** `src/PluginHost.h:41-75` (`supportedChannels`), `src/ToneEngine.h` (multi-bus buffer pool & channel routing), `src/TrackMixer.h`, `src/SessionProject.h`, `src/PluginPanel.h`.
- **Suggested Tests & Acceptance:** Mock multi-bus VST3 `AudioProcessor` tests verifying >2-channel bus negotiation, audio separation across auxiliary channels, fallback behavior when a plugin rejects multi-bus layouts, and PDC verification. Manual test with real multi-out VST3s required.

### `PARITY-21` — Bidirectional Control Surfaces (MCU/HUI, Push/Launchpad/FLkey) & Advanced MIDI Learn
- **Area:** Hardware & Control Surfaces | **Priority:** High | **Effort:** High | **Format Bump:** Yes | **Status:** Partial: left: an Ableton Push profile
- **Confidence:** `Confirmed from repo code/docs` (`src/MidiControllerProfile.h:11,26-28` supports Generic + Akai MPK mini variants only; `src/ControllerMapping.h:52-88` supports 7-bit 1-to-1 CC only with no feedback output; `docs/COMPETITIVE_AUDIT.md` A3; `docs/P0_IMPLEMENTATION_SPEC.md` `WS-3`)
- **What it does:** Adds bidirectional feedback (motorized faders, scribble strips, RGB pad/ring LEDs via `MidiOutputEngine`), industry-standard **Mackie Control Universal (MCU) / HUI** + native pad-grid profiles (Launchpad/Push/FLkey), and flexible learn parameters (**Min/Max range**, **Invert**, **Relative encoder modes**, **14-bit CC**, **Takeover/Pickup**, **1-to-Many macro mapping**).
- **Trigger / Inputs / Expected Output:** User selects an MCU surface or maps an endless encoder with `Relative (2's Complement)` and `Min 20% / Max 75%` limits; adjusts track volume in the DAW or switches scenes. Expected output: physical faders/LEDs reflect DAW changes immediately without MIDI feedback loops, and non-motorized pots wait cleanly for Pickup/Scale takeover.
- **Current Code Touchpoints:** `src/ControllerMapping.h`, `src/ControllerDispatcher.h`, `src/MidiControllerProfile.h`, `src/MidiOutputEngine.h`, `src/SessionView.h`, `docs/P0_IMPLEMENTATION_SPEC.md` (`WS-3`).
- **Suggested Tests & Acceptance:** MCU message encode/decode & bank-switching tests, pickup/takeover & relative-encoder math tests, feedback suppression (avoid echoing incoming moves back as feedback storms). Physical controller verification flagged manual.

---

## Tier 4 — Medium Priority (Workflow Depth, Mixing & Finishing — Ordered Low -> High Effort)

Features that elevate Alien Studio from a capable workstation into a fluid daily driver for both FL-style and Ableton-style producers. Ordered Low -> High effort within Medium Priority.

### `PARITY-22` — Standard MIDI File Export (`.mid`)
- **Area:** Export & Interchange | **Priority:** Medium | **Effort:** Low | **Format Bump:** None | **Status:** Done
- **Confidence:** `Confirmed from repo code/docs` (`src/MidiClipImport.h` exists; no MIDI writer anywhere in `src/`; `docs/COMPETITIVE_AUDIT.md` B9)
- **What it does:** Exports any Piano Roll clip, Channel Rack pattern, or multi-track Song arrangement (including tempo/time-signature map and CC/expression events) as a Standard Type-0 / Type-1 `.mid` file.
- **Trigger / Inputs / Expected Output:** User chooses `Export MIDI...` from Piano Roll menu, Session clip context menu, or `File > Export > Song MIDI (.mid)...`. Expected output: valid SMF file written at `960 PPQ` preserving note pitches, velocities, overlaps, tempo map, and track names.
- **Current Code Touchpoints:** `src/MidiClipImport.h` (symmetry target), `src/PianoRollSequence.h`, `src/Timeline.h`, `src/ApplicationToolbar.h` / `src/PianoRollEditor.h`.
- **Suggested Tests & Acceptance:** Export -> re-import round-trip tests through `MidiClipImport` preserving exact ticks, tempos, and track counts across single-clip and multi-track Songs.

### `PARITY-23` — Persistent Contextual Hint / Info Bar & Global Command Palette (`Ctrl+K`)
- **Area:** Workspace UX & Discovery | **Priority:** Medium | **Effort:** Low | **Format Bump:** None | **Status:** Done
- **Confidence:** `Inferred` (absence verified in `src/MainComponent.h`, `src/ApplicationToolbar.h`; `203` named/labeled commands already live in `src/CommandEngine.h:414-425`)
- **What it does:** Adds an FL/Ableton-style bottom **Hint / Info Bar** showing hovered control names, shortcuts, and current knob values, plus a fuzzy-searchable **Global Command Palette (`Ctrl+K`)** indexing all `203+` `CommandEngine` actions, plugins, presets, and recent actions.
- **Trigger / Inputs / Expected Output:** Mouse hovers over any toolbar button, fader, or timeline icon (shows concise description + shortcut in Hint Bar), OR user presses `Ctrl+K`, types `"normalize"` or `"reverb"`, and hits `Enter`. Expected output: action executes via `CommandEngine` immediately without hunting through menus.
- **Current Code Touchpoints:** `src/CommandEngine.h:414-425`, `src/MainComponent.h`, `src/ApplicationToolbar.h`, `src/StudioTheme.h`.
- **Suggested Tests & Acceptance:** Fuzzy search ranking tests over command labels, keyboard navigation/focus restoration tests (making sure typing into the palette doesn't trigger the typing piano), and UI smoke checks.
- **Delivered scope:** the palette indexes the menu actions that take no arguments (File, Edit, View, Transport, Options, Help), not the argument-taking `CommandEngine` edits.

### `PARITY-24` — Expanded Tempo Range (20–999 BPM, Fractional), Gradual Tempo Ramps & Tap Tempo / Live Nudge
- **Area:** Transport & Tempo | **Priority:** Medium | **Effort:** Low–Medium | **Format Bump:** Yes (ramps / wider BPM) | **Status:** Done
- **Confidence:** `Confirmed` for stepped `60–200` BPM limit (`src/Timeline.h:97-112`; `docs/COMPETITIVE_AUDIT.md:282`); `Inferred` for Tap Tempo & Nudge
- **What it does:** Expands tempo limits from `60–200` BPM to `20–999` fractional BPM (supporting halftime/doubletime trap, DnB, breakcore, and film cues), adds **linear/curved Tempo Ramps** in the tempo map, and adds **Tap Tempo** + **Live Tempo Nudge (-/+)** buttons for DJ/live-band sync.
- **Trigger / Inputs / Expected Output:** User types `174.5 BPM` or `45 BPM`, draws a diagonal ritardando tempo ramp on the Song ruler, or taps `Tap` four times before pressing Play. Expected output: transport integrates continuous tempo curves smoothly for sample-accurate playhead, metronome, and audio warp alignment.
- **Current Code Touchpoints:** `src/Timeline.h:97-112` (`minTempo = 60.0`, `maxTempo = 200.0`, stepped `TempoMap`), `src/StepClock.h`, `src/TopBar.h`, `src/TimelineView.h`, `src/ToneEngine.h`.
- **Suggested Tests & Acceptance:** Analytic tick-to-seconds & seconds-to-tick integration tests across stepped and ramped tempo segments, tap-tempo averaging/outlier tests, and backward-compatible load of `60–200` files.

### `PARITY-25` — Per-Slot Host Dry/Wet Mix Knob & Dynamic FX Slot Limit (`>8` Slots)
- **Area:** Mixing & Racks | **Priority:** Medium | **Effort:** Low–Medium | **Format Bump:** Yes | **Status:** Done
- **Confidence:** `Inferred` (hard limit `effects.size() > 8` verified in `src/PluginState.h:205`; no host slot mix parameter in `PluginState` at `src/PluginState.h:47-68`)
- **What it does:** Adds an Ableton/FL Mixer-style **Host Dry/Wet Mix (%) knob** around every stock or VST3 effect slot (even plugins without an internal mix control) with latency-aligned dry path compensation, and lifts the 8-effect-per-rack ceiling (e.g., to 16–32 slots or dynamic pools).
- **Trigger / Inputs / Expected Output:** User dials an insert compressor's slot Mix to `35%` for instant New York parallel compression or inserts a 9th+ effect on the Master/Vocal chain. Expected output: parallel dry signal delays cleanly by the plugin's reported latency before summing, with zero phase comb-filtering or audio-thread allocation.
- **Current Code Touchpoints:** `src/PluginState.h:47-68,205`, `src/PluginHost.h`, `src/PluginPanel.h`, `src/ToneEngine.h`, `src/Automation.h` / `src/CommandEngine.h`.
- **Suggested Tests & Acceptance:** Delay-compensated wet/dry null/summing tests with simulated plugin latency, Mix parameter automation/undo tests, and >8 slot save/load/processing stress tests.

### `PARITY-26` — Console Channel-Strip Utilities (Polarity Invert, Split Stereo Pan / Width, Track Delay)
- **Area:** Mixing & Routing | **Priority:** Medium | **Effort:** Low–Medium | **Format Bump:** Yes | **Status:** Done
- **Confidence:** `Inferred` (only single `pan` scalar present in `src/TrackMixer.h:17-45`)
- **What it does:** Adds essential mixing console utilities per strip: **Phase / Polarity Invert (`Ø`)**, **Stereo Width + Dual-Pan / Balance mode switch**, and positive/negative **Track Delay (`ms` / samples)** for manual phase/pocket nudging.
- **Trigger / Inputs / Expected Output:** Engineer flips polarity on Bottom Snare, switches a wide synth pad from Balance to Split Dual-Pan (`L60 / R30`), or nudges a shaker track `+8 ms` behind the beat. Expected output: phase cancels cleanly on identical summed signals, dual-pan preserves discrete L/R levels, and negative track delay integrates cleanly with PDC pre-roll.
- **Current Code Touchpoints:** `src/TrackMixer.h:17-45,94`, `src/ToneEngine.h` (mixer render loop & PDC offset alignment), Mixer strip UI, `src/CommandEngine.h`.
- **Suggested Tests & Acceptance:** Polarity null test (`signal + inverted == 0`), dual-pan vs balance math verification, positive/negative delay sample alignment tests.

### `PARITY-27` — Dedicated External Instrument & Hardware Audio Insert Devices (with Latency Ping)
- **Area:** External Hardware Integration | **Priority:** Medium | **Effort:** Medium | **Format Bump:** Yes | **Status:** Done
- **Confidence:** `Confirmed from repo code/docs` (`docs/COMPETITIVE_AUDIT.md` A1/B5; `src/ToneEngine.h:598` plays internal synth alongside MIDI out; `src/MidiOutputTarget.h` has only manual `offsetMs`)
- **What it does:** Adds first-class **External Instrument** (selects MIDI out port/channel + audio return input channels + silences internal synth) and **External Audio Effect Insert** (sends audio out physical hardware output, returns from physical input, measures round-trip latency via an automatic **Ping**, and compensates PDC cleanly).
- **Trigger / Inputs / Expected Output:** Producer inserts `External Instrument` on Track 1 to sequence a hardware synth and print/mix its live audio return inside Track 1's FX rack, or inserts a hardware compressor via `External Effect` and clicks `Ping`. Expected output: internal synth stays silent, hardware return aligns sample-accurately on timeline and freeze/real-time bounce.
- **Current Code Touchpoints:** `src/MidiOutputTarget.h`, `src/ToneEngine.h:598`, `src/PluginState.h`, `src/MidiOutputPanel.h`, `src/MainComponent.h` / `src/DeviceCommands.h`.
- **Suggested Tests & Acceptance:** Loopback latency-ping measurement tests (simulated loopback delay -> measured compensation), internal-synth mute verification when External Instrument is active, freeze/realtime bounce warning for hardware tracks. Manual hardware loopback test required.

### `PARITY-28` — Channel Rack Per-Channel Sampler Controls (AHDSR, Start, Reverse, Loop, Filter, Fine Tune) & "Split by Channel"
- **Area:** Channel Rack & Sequencing | **Priority:** Medium | **Effort:** Medium | **Format Bump:** Yes | **Status:** Done
- **Confidence:** `Confirmed from repo code/docs` (`src/RackModel.h:273,600`; `docs/ROADMAP.md` lines 224–235)
- **What it does:** Gives every Channel Rack sampler channel FL-style quick sound-shaping controls (Sample Start/Trim, Reverse audio per channel, AHDSR volume envelope, One-Pole LP/HP Filter, Boost/Clip, Fine Tune) and adds **`Split Pattern by Channel`** to explode one multi-instrument beat pattern into separate single-channel patterns in one click for Song arrangement.
- **Trigger / Inputs / Expected Output:** Producer right-clicks `Pattern 1` -> `Split by channel`, or opens a Channel Rack hi-hat slot to trim start offset, flip `Reverse`, and tighten `Decay`/`Filter`. Expected output: each active channel spawns its own named pattern without losing groove/steps/routing, and sample playback shapes smoothly in real time.
- **Current Code Touchpoints:** `src/RackModel.h:273-350` (`rack::Channel`), `src/RackEngine.h`, `src/ChannelRackView.h`, `src/CommandEngine.h`.
- **Suggested Tests & Acceptance:** Reverse/AHDSR/filter real-time safety & DSP tests, `Split by channel` command undo/redo & pattern-preservation tests.

### `PARITY-29` — Groove Pool, Groove Extraction & Non-Destructive Humanization
- **Area:** MIDI, Timing & Grooves | **Priority:** Medium | **Effort:** Medium | **Format Bump:** Yes | **Status:** Partial: left: strength and random amount for grooves on audio clips
- **Confidence:** `Confirmed from repo code/docs` (`docs/COMPETITIVE_AUDIT.md` B3; `src/ChannelRackView.h` only has one-off `Import drum groove...`, no non-destructive groove pool)
- **What it does:** Adds an Ableton **Groove Pool** (`.agr`/timing+velocity templates assignable non-destructively to any MIDI clip or audio region with global/per-clip **Timing %**, **Velocity %**, and **Randomize %** sliders, plus **Extract Groove** from audio transients or MIDI clips) and a configurable **Humanize** dialog with live preview.
- **Trigger / Inputs / Expected Output:** User right-clicks a swung breakbeat -> `Extract Groove`, assigns `MPC 62% Swing` to a straight synth bass clip, dials Timing `75%` and Velocity `40%`, and clicks `Commit` only if baking is desired. Expected output: swing/pocket applies non-destructively during playback without mutating the source clip notes until committed.
- **Current Code Touchpoints:** `src/PianoRollEditor.h`, `src/PianoRollSequence.h`, `src/SessionProject.h`, `src/ToneEngine.h` (groove-adjusted playback scheduling), transient detector helpers.
- **Suggested Tests & Acceptance:** Groove timing/velocity offset math tests (including wraparound boundaries), Extract Groove transient-to-16th deviation tests, Commit + Undo round-trip tests.

### `PARITY-30` — FL-Style Slide/Porta Notes, Note Colour Groups & Ableton Velocity Deviation
- **Area:** MIDI & Piano Roll | **Priority:** Medium | **Effort:** Medium | **Format Bump:** Yes | **Status:** Done
- **Confidence:** `Inferred` (`src/PianoRollSequence.h:47-54` stores `pitch`, `startStep`, `lengthSteps`, `velocity`, `probability`, `NoteExpression`; lacks slide/colour/velocityRange)
- **What it does:** Adds FL Studio-signature **Slide / Portamento notes** (note-to-note polyphonic/monophonic pitch & volume glide across arbitrary intervals during overlap), **16 MIDI Channel / Colour Groups** inside one Piano Roll clip (driving multi-timbral instruments or independent slide targets), and Ableton-style **Per-Note Velocity Deviation / Random Range** handles.
- **Trigger / Inputs / Expected Output:** User marks an upper 808 note as `Slide`, assigns harmony notes to `Colour Group 2` (blue), or drags the +/- Velocity Range whisker around a hi-hat hit. Expected output: synth voices glide cleanly to target pitch/level over slide duration, groups route per MIDI channel cleanly, and each playback trigger samples deterministic seeded or random velocity within the range.
- **Current Code Touchpoints:** `src/PianoRollSequence.h:47-54` (`PianoRollNote`), `src/PianoRollEditor.h`, `src/SynthEngine.h` (slide voice glide), `src/ToneEngine.h` (channel routing).
- **Suggested Tests & Acceptance:** Slide ramp math across block boundaries and sample rates, per-group note-off isolation tests, velocity range clamping & command/undo serialization tests.

### `PARITY-31` — Advanced Session Clip Launch Modes, Per-Clip Quantize, Legato, Dual Follow Actions & Scene BPM/Meter
- **Area:** Live Performance & Session View | **Priority:** Medium | **Effort:** Medium | **Format Bump:** Yes | **Status:** Done
- **Confidence:** `Inferred` (`src/SessionView.h:141-142` offers only global Beat/Bar quantization; `src/SessionProject.h:61-71` lacks trigger/gate/toggle/repeat launch modes, legato flag, or scene tempo/meter)
- **What it does:** Turns the Session grid into an Ableton-grade live performance instrument with per-clip **Launch Modes** (Trigger, Gate hold-to-play, Toggle, Repeat), per-clip **Launch Quantization** (`None`, `1/16`..`8 Bars`), **Legato** position-preserving clip switches, dual **Probabilistic Follow Actions** (e.g. `75% Next / 25% First`), and **Scene Tempo & Time Signature** launches (e.g. `"Chorus - 128 BPM 4/4"`).
- **Trigger / Inputs / Expected Output:** Live performer holds a `Gate` vocal chop pad, switches between two variations with `Legato` (new clip enters mid-bar seamlessly from current phase), or fires Scene 4 to switch tempo to `140 BPM`. Expected output: seamless sample-accurate clip transitions with zero dropped beats or stuck notes.
- **Current Code Touchpoints:** `src/SessionProject.h:61-99`, `src/SessionView.h:138-150`, `src/ToneEngine.h` (clip launch scheduler & scene transport overrides), `src/CommandEngine.h`.
- **Suggested Tests & Acceptance:** State-machine tests for Trigger/Gate/Toggle/Repeat, phase calculation for Legato launches, seeded dual follow-action distribution tests, and Scene BPM/meter transport transitions.

### `PARITY-32` — Resizable Track Heights, Collapsible Track Folders & Track Playlists / Versions
- **Area:** Arrangement & Session Organization | **Priority:** Medium | **Effort:** Medium | **Format Bump:** Yes (folders/versions) | **Status:** Partial: left: folding a collapsed folder in the Mixer (heights, Song folders, versions and playlists are in)
- **Confidence:** `Confirmed` for folders/versions (`docs/COMPETITIVE_AUDIT.md` B4); `Inferred` for fixed `rowHeight = 46` (`src/TimelineView.h:68,205-217`)
- **What it does:** Lets producers drag divider handles to resize individual Song track heights (for better waveform/automation visibility), group tracks into **Collapsible Folder / Group Tracks** cleanly across Song & Mixer, and switch **Track Playlists / Arrangement Versions** (A/B alternate edits or drum fills per track, independent of take-lane recording).
- **Trigger / Inputs / Expected Output:** User drags Track 2 bottom edge to 140 px height, nests `Kick / Snare / Hats` into a collapsible `Drums Folder`, or duplicates `Lead Vox` into `Version B (Double)` to test an alternate arrangement. Expected output: collapsing folds sub-tracks cleanly in Song and Mixer while keeping routing intact, and switching Versions swaps the track's regions in one Undo step.
- **Current Code Touchpoints:** `src/TimelineView.h:68,205-217`, `src/Timeline.h`, `src/TrackMixer.h`, `src/SessionProject.h`, `src/CommandEngine.h`.
- **Suggested Tests & Acceptance:** UI geometry/hit-testing tests with variable row heights and collapsed folders, playlist/version swap command/undo tests ensuring audio playback updates without losing hidden versions.

### `PARITY-33` — Automation Drawing/Transform Tools & Expanded Targets (Master/Bus/Return, Tempo, Bypass, Channel Rack)
- **Area:** Automation & Mixing | **Priority:** Medium | **Effort:** Medium | **Format Bump:** Yes | **Status:** Partial: left: a tempo automation lane (mute, bypass and Channel Rack lanes are in, project format 158; not heard in the app)
- **Confidence:** `Inferred` (`src/Automation.h:10` covers only Track volume/pan/sendA..H/macro/plugin; `src/TimelineView.h:3076-3084` restricts Master/Bus/Returns to plugin parameters)
- **What it does:** Expands `automation::Target` to **Master/Group Bus/Return Volume, Pan, Mute & Bypass**, **Effect Slot Bypass**, **Channel Rack Channel Volume/Pan/Mute**, and adds **Pencil Draw, LFO Sine/Saw/Square Stamp Tool, Scale/Compress Handles, and Breakpoint Thinning** after Touch/Write passes.
- **Trigger / Inputs / Expected Output:** Producer automates `Master Volume` fade-out, `Delay Bypass` throws, or `Rack Channel 3 Pan` sweeps, and applies `Insert LFO Wave` or `Thin Points` to a noisy fader pass. Expected output: targets play back smoothly in sync with audio/PDC and simplify cleanly with minimal audible deviation.
- **Current Code Touchpoints:** `src/Automation.h:10-30`, `src/TimelineView.h:3073-3265`, `src/AutomationWriter.h`, `src/ToneEngine.h`, `src/CommandEngine.h`.
- **Suggested Tests & Acceptance:** Target validation & serialization tests for Bus/Return/Master/Bypass/Rack targets, point-thinning tolerance (Ramer-Douglas-Peucker) tests, LFO generator point tests, and audio playback target tests.

### `PARITY-34` — Real-Time Modulator Devices (LFO, Envelope Follower, Shaper, Peak/Formula Controller)
- **Area:** Sound Design & Modulation | **Priority:** Medium | **Effort:** Medium | **Format Bump:** Yes | **Status:** Implemented: LFO, envelope follower (the peak controller role), Shaper and formula remapper (project format 155); not heard in the app (owner check)
- **Confidence:** `Inferred` (`src/StockEffects.h` has audio processors & macros without continuous modulator sources that target arbitrary parameters)
- **What it does:** Adds Ableton Max-for-Live / FL Peak-Controller-style **Modulator Devices** (`LFO`, `Envelope Follower`, `Audio-to-CV Shaper`, `Formula / Macro Remapper`) whose real-time output drives any track/rack/VST3 parameter inside the project with depth, offset, smoothing, and phase/rate sync.
- **Trigger / Inputs / Expected Output:** Producer inserts `Envelope Follower` on `Kick`, maps it to `Bass Track > EQ Low-Shelf Gain` (inverted `-6 dB`), or maps a beat-synced `LFO` to a synth's filter cutoff. Expected output: audio-rate or block-rate smoothed modulation updates target parameters in real time without generating hundreds of Undo steps.
- **Current Code Touchpoints:** `src/StockEffects.h`, `src/PluginState.h`, `src/RackEngine.h` / macro target evaluation, `src/ToneEngine.h`, `src/PluginHost.h`.
- **Suggested Tests & Acceptance:** Real-time-safe modulation routing & cycle-prevention tests, tempo-synced LFO phase continuity across loops/seeks, envelope follower attack/release smoothness tests, and zero audio-thread allocation verification.

### `PARITY-35` — Turnkey In-Project Stem Separation Directly onto Aligned Tracks
- **Area:** AI / Audio Tooling | **Priority:** Medium | **Effort:** Medium | **Format Bump:** None | **Status:** Done
- **Confidence:** `Confirmed from repo code/docs` (`CMakeLists.txt:16-24` defaults `ALIEN_ENABLE_ONNX_STEM_SEPARATION OFF` with manual ONNX/model setup; `src/StemFileExport.h:7-29` writes separate WAV files to a folder rather than creating aligned timeline tracks)
- **What it does:** Makes stem separation usable directly inside a Song/Session project: one-click `Extract Stems to New Tracks (Drums / Bass / Vocals / Other)` from any audio clip, plus a friendly in-app model-manager UI (letting users pick/download/verify an open-source stem model explicitly without CMake rebuilds when shipped/configured).
- **Plan (2026-12-20):** model is HT-Demucs (MIT) as an ONNX export, downloaded on an explicit click and checked by hash; ONNX Runtime (MIT) with DirectML, CPU fallback. Details and tests: [STEM_SEPARATION_PLAN.md](STEM_SEPARATION_PLAN.md).
- **Trigger / Inputs / Expected Output:** Producer right-clicks a stereo sample on Track 1 -> `Separate Stems into Tracks`. Expected output: background worker renders the stems and creates up to 4 sample-aligned mute/solo-ready audio tracks in one Undo step while preserving timing/warp offset.
- **Current Code Touchpoints:** `CMakeLists.txt:16-24`, `src/StemFileExport.h:7-87`, `src/TimelineView.h`, `src/Timeline.h`, `src/CommandEngine.h`.
- **Suggested Tests & Acceptance:** Mock stem-separator integration tests verifying 4 aligned tracks/clips created in one Undo step, progress/cancellation safety, and graceful error UX when no model/runtime is configured.

### `PARITY-36` — Lossy Audio Export (MP3, OGG, M4A/AAC), Mono/Metadata Options & Multi-Format Batch Export
- **Area:** Export & Delivery | **Priority:** Medium | **Effort:** Medium | **Format Bump:** Optional | **Status:** Partial: left: split mono, and stems rendered in the same pass as the copies
- **Confidence:** `Confirmed from repo code/docs` (`src/ExportSettings.h:11-30` supports WAV/FLAC/AIFF stereo only; `src/WavExport.h:80-90`; `docs/COMPETITIVE_AUDIT.md` B9)
- **What it does:** Extends the export dialog with **MP3 (CBR/VBR)**, **Ogg Vorbis**, **M4A/AAC**, **Mono / Split-Mono** channel modes, **ID3/BWF metadata tags** (Title, Artist, Album, BPM, Copyright), and **Simultaneous Multi-Format + Stems Batch Render** (e.g., export 24-bit WAV Master + 320 kbps MP3 + Stems in one pass).
- **Trigger / Inputs / Expected Output:** User opens `Export Song`, enables `WAV (24-bit) + MP3 (320k)` + `Include All Stems`, fills Track Title/Artist, and clicks `Export`. Expected output: single render pass produces all selected masters/stems cleanly with progress/cancel support and valid metadata headers.
- **Current Code Touchpoints:** `src/ExportSettings.h:11-30`, `src/WavExport.h:80-90`, `src/ApplicationToolbar.h` / export dialog UI, `CMakeLists.txt` (codec library license check).
- **Suggested Tests & Acceptance:** Export format/mono/metadata validation & file-readback tests, multi-output batch render tests, cancel/cleanup tests. Codec licensing audit required before bundling MP3/AAC encoders.

### `PARITY-37` — Parallel Audio Effect Racks & Modular Signal Patching (Effect Rack / Patcher)
- **Area:** Mixing & Sound Design | **Priority:** Medium | **Effort:** High | **Format Bump:** Yes | **Status:** Partial: left: frequency-split and mid/side chains, a modular patcher (parallel chains are in)
- **Confidence:** `Inferred` (`src/PluginState.h:180-210` stores a strictly serial `effects` vector; `src/PluginPanel.h`)
- **What it does:** Adds Ableton **Audio Effect Rack / Multiband Split Chains** and/or an FL **Patcher-style Node Graph** inside any track/bus rack so producers can split signal into parallel dry/wet, Mid/Side, or Low/Mid/High crossover chains with independent levels/pan/FX per chain and 8 rack macros.
- **Trigger / Inputs / Expected Output:** Producer groups two plugins into an `Effect Rack`, clicks `+ Chain` to add a Parallel Distortion chain alongside Clean Dry (or `Frequency Split` at 250 Hz), and maps Macros to both chains. Expected output: audio splits and sums phase-coherently with automatic intra-rack latency alignment across parallel chains.
- **Current Code Touchpoints:** `src/PluginState.h:180-210`, `src/PluginHost.h`, `src/ToneEngine.h`, `src/PluginPanel.h`, `src/CommandEngine.h`.
- **Suggested Tests & Acceptance:** Parallel branch PDC alignment tests (impulse test across asymmetrical branch latencies), dry/wet summing tests, cycle-free graph validation, and zero audio-callback allocation verification.

### `PARITY-38` — Additional Plugin Standards (CLAP, ARA2) & Out-of-Process Plugin Sandboxing
- **Area:** Plugin Ecosystem & Stability | **Priority:** Medium | **Effort:** High | **Format Bump:** Optional | **Status:** Done in code: CLAP hosting, the sandbox and ARA2 (VST3) are in; VST2 is not planned; no commercial CLAP or ARA plug-in has been tried
- **Confidence:** `Confirmed from repo code/docs` (`CMakeLists.txt:37` defines only `JUCE_PLUGINHOST_VST3=1`; `src/FaultGuard.h:13-16` warns it provides in-process containment only, not process isolation; `docs/COMPETITIVE_AUDIT.md` A4/B7)
- **What it does:** Adds **CLAP** hosting (open standard supporting per-note polyphonic modulation, thread-pool, fast scan), optional **ARA2** integration (for Melodyne/Vocalign direct clip sync), and an **Out-of-Process Plugin Sandbox** (worker process + shared memory ring buffers so a crashing third-party plugin never brings down the DAW or loses unsaved audio).
- **Trigger / Inputs / Expected Output:** Producer enables `Sandbox Plugins` in Preferences or scans `.clap` instruments/FX; a buggy third-party plugin triggers a segfault inside a session. Expected output: only that plugin worker process restarts/shows a crash banner while Alien Studio's transport, audio engine, and unsaved project remain completely intact.
- **Not planned:** VST2 hosting. Steinberg no longer licenses the VST2 SDK and we hold no licence (decided 2026-12-22).
- **Current Code Touchpoints:** `CMakeLists.txt:37,79`, `src/FaultGuard.h:13-16`, `src/PluginHost.h`, `src/PluginScan.h` / `src/PluginPanel.h`.
- **Suggested Tests & Acceptance:** CLAP scan/parameter/poly-mod integration tests (with minimal open-source test CLAP), simulated worker-process crash & recovery tests, IPC shared-memory latency/lock-free checks. Requires real commercial plugin QA on Windows.

### `PARITY-39` — Note-Level Vocal Pitch/Time Editor (Newtone/Melodyne) & Standalone Audio/Spectral Editor (Edison)
- **Area:** Deep Audio Editing & DSP | **Priority:** Medium | **Effort:** High | **Format Bump:** Yes | **Status:** Partial: left: editing formants on their own (note pitch, timing, length and vibrato editing and a waveform and spectrogram audio clip editor are in)
- **Confidence:** `Confirmed from repo code/docs` (`docs/COMPETITIVE_AUDIT.md` C4; `docs/FEATURE_CHECKLIST.md` `PITCH-01`)
- **What it does:** Adds two pro audio editors: (1) a visual **Blob-Based Vocal Pitch/Timing/Vibrato Editor** (Newtone/Melodyne style, complementing existing real-time `pitchcorrect` in `src/StockEffects.h:39`) and (2) a destructive/utility **Waveform & Spectral Denoise/Slice Audio Editor** (Edison style for noise-profile subtraction, click/de-ess surgical painting, loop-point crossfading, and drag-out).
- **Trigger / Inputs / Expected Output:** Producer clicks `Edit Pitch/Timing` on a vocal take (inspects/drags detected pitch blobs, flattens vibrato, quantizes note starts) or opens a sample in `Audio Lab / Editor` to capture a noise profile and subtract hum cleanly. Expected output: non-destructive pitch-edit overlays render cleanly on bounce/playback; destructive lab writes a new take/copy cleanly without touching original files unasked.
- **Current Code Touchpoints:** `src/StockEffects.h:39` (`pitchcorrect`), `src/AudioClipImport.h`, `src/ArrangementWarp.h`, `src/TimelineView.h`, Audio Lab UI.
- **Suggested Tests & Acceptance:** Pitch-detection & blob retune accuracy tests on synthetic/vocal test tones, STFT spectral noise-subtraction identity/null checks, non-destructive Undo tests. Requires listening evaluation on real vocals.

---

## Tier 5 — Low Priority (Customization, Niche MIDI, Scoring & Extensibility)

Lower urgency relative to core music-making, valuable as the ecosystem matures.

### `PARITY-40` — Customizable Keymaps, Themes / Skins & Interface Scaling
- **Area:** Customization & Accessibility | **Priority:** Low | **Effort:** Medium | **Format Bump:** None | **Status:** Done
- **Confidence:** `Confirmed from repo code/docs` (`docs/COMPETITIVE_AUDIT.md` C6; `src/StudioTheme.h:14-20` defines static palette colors; keybindings are distributed across views)
- **What it does:** Centralizes keyboard shortcuts into an editable/searchable **Keymap Table** (supporting FL / Ableton / Custom presets + multi-key export/import), adds user-selectable **Themes / High-Contrast Skins** with JSON theme loading, and adds an explicit **UI Scale Factor (`75%..200%`)** control alongside Windows DPI awareness.
- **Trigger / Inputs / Expected Output:** User opens `Options > Shortcuts & Theme`, rebinds `Split Clip` to `Ctrl+E` (Ableton habit), switches to `High-Contrast` or `125%` zoom. Expected output: shortcuts update immediately across all docked and detached windows with conflict detection, and colors/fonts rescale cleanly.
- **Current Code Touchpoints:** `src/StudioTheme.h:14-20`, key handlers in `src/MainComponent.h`, `src/TimelineView.h`, `src/PianoRollEditor.h`, `src/ApplicationToolbar.h`.
- **Suggested Tests & Acceptance:** Keymap conflict-detection & JSON round-trip tests, theme fallback on corrupt user JSON, UI scale layout bounds checks.

### `PARITY-41` — Polyphonic Aftertouch, Program Change Sequencing, SysEx & MIDI 2.0 (UMP)
- **Area:** Advanced MIDI & Hardware | **Priority:** Low | **Effort:** Medium | **Format Bump:** Yes | **Status:** Implemented: poly aftertouch is drawn in Piano Roll lanes and played, SysEx librarian and MIDI 2.0 transport are in; Windows hand check pending (owner check)
- **Confidence:** `Confirmed from repo code/docs` (`src/MidiInputEngine.h:13-16` drops `0xA0` poly pressure, `0xC0` program change, `0xF0` SysEx; `docs/COMPETITIVE_AUDIT.md` C10)
- **What it does:** Passes **Polyphonic Aftertouch (`0xA0`)** and **Program/Bank Change (`0xC0` / CC 0+32)** through MIDI input, Piano Roll clips, and hardware/VST3 outputs; allows bounded **SysEx** device dump/handshake (hardware synth patch librarian); and prepares an optional **MIDI 2.0 / UMP** transport abstraction (high-res 32-bit velocity/CC/per-note pitch).
- **Trigger / Inputs / Expected Output:** User plays a poly-aftertouch controller (e.g., Launchpad Pro / Osmose / Hydrasynth) or inserts a `Program Change` marker at bar 17 for an external synth. Expected output: per-note pressure modulates MPE/poly-AT instruments cleanly, program changes transmit in order on play/seek, and hardware responds accurately.
- **Current Code Touchpoints:** `src/MidiInputEngine.h:13-16`, `src/MidiOutputEngine.h:49-65`, `src/PianoRollSequence.h`, `src/ToneEngine.h`.
- **Suggested Tests & Acceptance:** Parser/serializer tests for `0xA0`/`0xC0`/SysEx message framing, bounded lock-free queue tests, Program Change ordering on timeline seek/loop. Hardware verification required.

### `PARITY-42` — User-Facing Scripting Surface / Custom Device SDK & Cloud Collaboration
- **Area:** Extensibility & Collaboration | **Priority:** Low | **Effort:** Medium–High | **Format Bump:** Optional | **Status:** Partial: left: collaboration sync and merging (project diff and script console are in)
- **Confidence:** `Confirmed from repo code/docs` (`docs/COMPETITIVE_AUDIT.md` C7/C8; `docs/FEATURE_CHECKLIST.md` `EXT-01`, `CLOUD-01`; `src/CommandEngine.h` & `src/CommandScript.cpp` remain internal today)
- **What it does:** Exposes Alien Studio's existing JSON/command engine as a safe user-facing **Macro / Python / Piano-Roll Scripting Console** (`EXT-01`—e.g. write custom MIDI transformers, batch project actions, or custom controller scripts), plus Git-friendly/cloud **Project Diff & Collaboration Sync** (`CLOUD-01`).
- **Trigger / Inputs / Expected Output:** User runs a custom Piano Roll script (`Euclidean Invert + Chord Voicer`) from `Tools > Scripts`, or exports/merges stem-free project delta snapshots with collaborators. Expected output: user scripts validate through `CommandEngine::refusal` and execute atomically as one undo step with sandboxing against unsafe file/network calls.
- **Current Code Touchpoints:** `src/CommandEngine.h`, `src/CommandScript.cpp`, `src/ProjectController.h` (versions/portable packaging).
- **Suggested Tests & Acceptance:** Script sandbox & malformed-input refusal tests, batch undo invariance tests, project snapshot diff/merge conflict tests.

### `PARITY-43` — Video Track & Timecode Scoring Workflow
- **Area:** Video Scoring & Post-Production | **Priority:** Low | **Effort:** High | **Format Bump:** Yes | **Status:** Not started
- **Confidence:** `Confirmed from repo code/docs` (`docs/COMPETITIVE_AUDIT.md` C2; `src/MidiClipImport.h:75` explicitly rejects SMPTE-timed MIDI files)
- **What it does:** Adds a **Video Reference Track** with a detachable floating video preview window, frame-accurate **SMPTE Timecode Ruler (`HH:MM:SS:FF`)**, framerate presets (`23.976 / 24 / 25 / 29.97 / 30 / 60 fps`), hit-point markers locked to SMPTE timecode across tempo edits, and basic video mux export.
- **Trigger / Inputs / Expected Output:** Composer drags `.mp4`/`.mov` onto Song, drops SMPTE-locked hit markers at scene cuts, and tweaks Song BPM around the cue while markers stay locked to exact video frames. Expected output: decoded video frames follow scrub, loop, play, and tempo maps cleanly on a background decode thread without disturbing audio latency.
- **Current Code Touchpoints:** `src/Timeline.h`, `src/TimelineView.h`, `src/MidiClipImport.h:75`, `src/DetachableView.h`, `src/WavExport.h`.
- **Suggested Tests & Acceptance:** Frame-rate & SMPTE timecode math tests across fractional drop/non-drop rates, hit-point lock tests across tempo edits, background decoder cancellation & memory bounds tests. Requires Windows GPU/video playback QA.

---

## Key Code & Doc References Index

- `CMakeLists.txt:8-24,37` — track/scene capacity defaults (`16`/`32`), `ALIEN_ENABLE_ONNX_STEM_SEPARATION`, `JUCE_PLUGINHOST_VST3=1`
- `src/ApplicationToolbar.h:88` — application menu builder (`getMenuForIndex`)
- `src/AudioClipImport.h:35-53`, `src/SamplePreviewRender.h:38,98`, `src/AudioRelink.h:42-43` — `.wav`/`.mp3` import/preview/relink filters
- `src/Automation.h:10-30`, `src/TimelineView.h:3073-3265` — automation parameter targets, curves, and `TrackAutomationEditor`
- `src/CommandEngine.h:414-425`, `src/CommandScript.cpp:476-537` — `203` stable command definitions and script schema
- `src/ControllerMapping.h:19-88`, `src/ControllerDispatcher.h:17-80` — 128-slot 7-bit MIDI CC mapping model & dispatcher
- `src/DrumSampler.h:8,38-56` — 8-pad drum sampler and fixed pad 3–4 choke pair
- `src/ExportSettings.h:11-30`, `src/WavExport.h:80-90` — WAV/FLAC/AIFF export settings and writers
- `src/FaultGuard.h:13-16`, `src/PluginHost.h:41-75` — in-process fault containment and stereo-only plugin bus policy
- `src/FreezeCommands.h:6-24`, `src/StemCapture.h:8`, `src/StemFileExport.h:7-87` — track freeze, stem capture, and ONNX stem export
- `src/MainComponent.h:285,351` — startup `(0, 2)` audio device initialization & background startup hooks
- `src/MidiInputDeviceManager.h:22-83`, `src/MidiInputEngine.h:13-16` — single active MIDI input manager & supported status filter
- `src/MidiOutputTarget.h:10-21`, `src/MidiOutputEngine.h:49-65`, `src/MidiOutputPanel.h:14-55` — MIDI output target, pipe, and background sender
- `src/MidiControllerProfile.h:11,26-28` — controller profiles (`automatic`, `generic`, `mpkMini*`)
- `src/PianoRollEditor.h:40,57-67`, `src/PianoRollSequence.h:18-65` — snap menu (`1/16`, `1/8`, `1/4`), 8-pt `NoteExpression`, `maxNotes = 1024`
- `src/PluginState.h:47-68,180-205` — plugin slot state & 8-effect rack limit
- `src/RackModel.h:273,600` — Channel Rack channel struct and step/row helpers
- `src/SampleBrowser.h:20-61,178` — single-folder sample scanner & search box
- `src/SessionCapacity.h:7-35`, `src/SessionProject.h:33,61-99`, `src/SessionView.h:138-150` — project capacity, format `69`, clip schema, global quantize
- `src/StockEffects.h:39`, `src/SynthEngine.h:288`, `src/SoundSettingsMenu.h:3-14` — stock effects, 50 factory presets, discrete sound offsets
- `src/StudioTheme.h:14-20` — static dark UI theme palette
- `src/Timeline.h:54,98-112,292-320`, `src/TimelineView.h:68,205-217` — `maxRegions = 1024`, `60–200` BPM stepped tempo, `Region`, `rowHeight = 46`
- `src/ToneEngine.h:251,598`, `src/TrackMixer.h:17-45,94` — real-time note dispatch, MIDI output pipes, and channel-strip settings

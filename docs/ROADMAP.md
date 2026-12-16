# Alien Studio roadmap

## Priority plan: Alien Studio Core 1.0 (adopted 2026-10-26)

This section replaces the older ordering below as the source of truth for what to work on next.
The sections after it are kept as history.

The [Tier 1 code audit](TIER1_CODE_AUDIT.md) records concrete remaining implementation
work separately from owner-run listening and hardware acceptance.

**Tier 1 code completion and manual acceptance are separate tracks (2026-11-28).**
Finish the remaining Tier 1 implementation and automated acceptance work without
waiting for listening checks. The owner will perform listening checks separately;
hardware, real-plugin and physical display acceptance remain explicitly unverified
until their results are recorded. Open workstream claims still prevent overlapping
branches; continue a workstream in its existing PR where appropriate. Do not treat
an outstanding listening check as evidence that its code is incomplete, or passing
automated checks as evidence that listening/hardware acceptance is complete.

**Rule: Tier 1 comes first.** Tier 1 is the DAW foundation and is the priority until each row is
complete. After that, expand the Tier 2 items that are only partly done. Tier 3 and Tier 4 are
not scheduled; they must not pull effort away from the foundation. Status for every ID lives in
FEATURE_CHECKLIST.md; this file says what order to do things in and how to split the work.

A live status page, [roadmap-status.html](roadmap-status.html), draws a summary from this file and
FEATURE_CHECKLIST.md on `main` each time it is opened in a browser, so keep the Tier tables'
columns (Order, Workstream, Status today) and the checklist's ID and Status columns as they are.

Until the Tier 1 systems are mature, Alien Studio should not be described as competitive with
established professional DAWs. Logic Pro, Ableton Live 12 and FL Studio set a high baseline:
recording, takes and comping, timing and pitch editing, routing, automation, global tempo and
key, markers, MIDI transformations and generators, MPE, scales and probability.

### Working on this roadmap with several people or agents

- **Claim before starting.** Open a draft PR (or an issue) whose title starts with the
  workstream ID, for example `T1-06: ghost notes in the piano roll`. One claim per workstream
  at a time; check open PRs for the ID before starting.
- **One small PR at a time.** A workstream is a series of PRs, each from its own branch off
  `main`, each with tests, test instructions and a verified / not verified split (AGENTS.md).
- **Stay inside your area.** The "Main area" column lists the files a workstream normally
  touches. Two workstreams that share a file can run at once, but the second to merge must
  merge `main` and rerun the tests. `src/ToneEngine.h`, `src/ProjectController.h`,
  `src/SessionProject.h` and `docs/FEATURE_CHECKLIST.md` are shared hot spots: keep edits to
  them small.
- **Project format numbers.** Only one open PR may claim a new project format number. Say
  the number in the PR title or description (inspect `sessionProjectFormatVersion` for the current number) and renumber if
  another PR merges first.
- **Update the checklist** row for the ID in the same PR, and never mark something verified on
  CI alone; Windows listening and hardware checks are recorded separately.
- **Dependencies** in the tables are hard: do not start a row before the rows it depends on
  have merged, or agree the shared design in a docs PR first.

### Tier 1: DAW foundation (priority)

Ordered by importance. Rows without dependencies can run in parallel.

| Order | Workstream | Checklist IDs | Status today | Testing | Depends on | Main area |
| --- | --- | --- | --- | --- | --- | --- |
| T1-01 | Tempo and time-signature map | TEMPO-01 | Done in code on Song (#104, #114); Windows listening pending | Windows listening pending | - | `Timeline.h`, `StepClock.h`, `ToneEngine.h`, export |
| T1-02 | Command Engine (see below) | CMD-01 | Partial: structural track commands, track volume/pan/mute/solo, sends, returns, return strips, buses, track output, sidechain keys, plugin devices, master volume, project tempo, Song tempo and time signature changes, and Channel Rack channels, sounds, samples, steps, notes, patterns, grooves and swing, and Song markers, the loop range, the song length, sections, chords and Song clip moves, trims, slips, deletes, gain, fades, crossfades, groups, loop, reverse, splits, duplicates and copies, take comps, warp markers, automation lanes, placing clips and Song paste, and Session and Song clip notes, the live sound, the Session launch timing, the 16-step sequencer's steps, track sounds, Song sample imports, track recording setup (arm, input, monitoring), new Song clips and unique placements, the project key, the recording settings and the drum pads, Execute/Undo/Redo/Batch/Preview; Session track menus, Session/Mixer track volume/pan/mute/solo controls and Mixer send, return, bus and output controls and the Plugins device buttons and sidechain menu and the transport tempo control, Song ruler tempo and time signature editors and Channel Rack channel, sound, sample, step, pattern, groove and swing controls and the channel piano roll and the Song marker strip, loop strip and Loop button and the Song clip drags, keys and clip actions use commands, including gesture grouping; Session MIDI creation and all-type duplication/independence, all-type Session clip delete/clear, clipboard paste/link/independence, Session clip movement, rack pattern creation/assignment, clip audio removal and import, and scene commands; completion audit in T1_02_COMPLETION.md; every audited code item is done (prepared audio takes, prepared plugin presets, cross-family plugin transactions, generic rack and timeline routes and the setClipPattern setter retired); new Tier 2 operations use the command contract as they arrive | Automated tests; native acceptance pending | - | `CommandEngine.h`, `ProjectController.h`, `DocumentHistory.h` |
| T1-03 | One clip/pattern model shared by Create, Perform and Arrange | ARCH-01, LIVE-03 | Done in code: clip library (A), library-owned Session cells (B1), linked cells (B2a), Song placement clips (B2b), Channel Rack patterns as library clips (C), explicit rack clip launch from Perform (D1), saved Session/Song rack bindings (D2, format 26); D3 overlapping playback instances implemented (format 28); E identity cleanup and measured capacity handoff implemented; Windows cross-view acceptance remains | Windows cross-view acceptance pending | Design doc first; T1-02 helps | `RackModel.h`, `SessionProject.h`, `Timeline.h`, `Arrangement.h` |
| T1-04 | Universal tracks and higher limits | TRACK-01, LIVE-04 | Done in code: A design/baseline and B persistent identity/document adapters (format 29); C1 the callback processes only the track slots in use; C2 Song rack lanes saved apart from track rows (format 32); C3 a build-time capacity setting with a measured 32-track / 64-scene candidate tested in CI; D1 alignment delay lines sized to reported plugin latency, D2 stream voices and sample preview reserved as used, and D3 note state reserved with the slot (engine heap 89 -> 10.5 MiB at 16/32, 23.5 MiB with every slot); D4 peak memory measured during save, open, undo/redo and export; D5 a replaced project's audio freed once the engine lets go of it; D6 old Song and rack snapshots freed one block after the engine leaves them; D7 an open or added track refused with a reason when its slots cannot be prepared; D8 the Channel Rack hit queue reserved per rack channel in use (engine heap 10.9 -> 6.2 MiB); D9 no lost note-offs when a block has more Channel Rack plugin notes than its list holds; D10 unplayed rack hits reported in the status bar and after export; D11 track-instrument MIDI bounded per block, with drops counted and reported; D12 streamed-audio dropouts and unreadable streams reported by track; D13 plugin latency that puts tracks out of step reported; D14 a replaced project's Channel Rack samples freed; D15 Channel Rack instrument delay lines sized to latency; D16 audio no edit can bring back freed during a session; D17 a rack file switched away from freed once no undo step names it; D18 a freeze stopped when a plugin fails during its render, and warned about latency; D19 stem export and freeze peak memory measured, and a freeze at the scene limit refused before rendering; D20 stem and freeze capture delay lines sized to latency; D21 unchanged plugin states shared across undo steps; D22 callback cost measured for silent loaded tracks, sends, audio clips and plugins; D23 silent tracks cost about 40 % less per block, with identical output; D24 repeated measurement shows the callback cost grows linearly from 16 to 32 tracks in use; D25 synth voices about 20 % cheaper when nothing bends them; D26 rack occurrences about 27 % cheaper per block; D27 the fixed cost of a block about halved (alignment lines with nothing to delay, empty group buses); D28 a silent track about 40 % cheaper (the drum sampler visits only voices that can be playing); D29 silent tracks left out of the mixer's sample loop (16 idle tracks about 20 % less); D30 silent tracks skip their per-sample render (16 idle tracks about 8 % less); D31 a tool that times the callback on a real audio device; D32 16 Session clips streamed from disk timed on a device (about 7-13 % more than from memory on the development laptop, no stream ran dry); D33 16 tracks monitoring a stereo input timed offline, and on a device with `--inputs`; D34 16 tracks recording a Song take timed the same way (about the cost of monitoring); D35 that take written to 16 files by the app's recording writer, timed on a device; D36 a VST3 effect on every track timed on a device (`--plugin`); D37 a VST3 instrument playing every track timed the same way (`--instrument`); D38 the 32/64 candidate timed on a device with every row at 32 tracks (about 1.7-2.0 times the 16-track cost; one over-budget callback with 32 Surge XT instances); D39 256, 480 and 512 frames and a real effect on 32 tracks timed on the device with nothing over budget, and the Surge XT overrun found to be a one-off event inside the plugin about 4 s after playback starts; E1 acceptance tests at the compiled limits (structure edits, refusals, undo, reorder and recording in the last cell) and an audit of E's gate against the 32/64 candidate; E2 an audio take with no free cell in a full project refused before it records, and takes on the last track of a full project tested; E3 copy, linked copy, duplicate and make-unique tested at the full grid in the Session and on the Song; supported limits still 16 tracks / 32 scenes until E releases a profile | Audio interface (ASIO), a second machine and hands-on use of a 32-track grid pending; releasing the 32/64 profile is a decision | T1-03 design | `SessionCapacity.h`, `SessionProject.h`, `ToneEngine.h` |
| T1-05 | Mixer routing: groups, buses, sidechain, flexible returns | MIX-03, MIX-04, MIX-05 | Partial: volume, pan, mute/solo, meters, pre/post sends, latency compensation (MIX-01, MIX-02); group buses (MIX-03, #106); stock/VST3 sidechain routing from a track (MIX-04 part 1, #119); up to eight returns that can be added, removed and renamed (MIX-05, format 23); MIX-04 part 2: stock gate, keys after a track's fader and from buses and returns (format 25). MIX-06 first slice: Mixer Routing/Strips switch with track-to-bus/master output nodes using the existing command and identity-safe deferred choices (claim #378); the Routing view also edits sends and their levels, and every sidechain key stage, through the same commands (claims #388 to #478, see MIX-06 in FEATURE_CHECKLIST.md). Done in code; Windows listening checks remain | Windows listening pending | - | `TrackMixer.h`, `ToneEngine.h` routing, mixer view |
| T1-06 | Piano Roll V1 completion | PROD-05 | Done in code: transpose, cursor split, ghost notes (#129) and multi-clip editing; Windows listening and manual checks pending | Windows listening and manual checks pending | - | `PianoRoll*.h` |
| T1-07 | Recording completion | REC-02 | Done in code: loop-pass recording (#107) and waveform take lanes (#121); Windows listening checks pending | Windows listening pending | - | `SongRecording.h`, `TimelineView.h` |
| T1-08 | Audio editing completion | EDIT-01, WARP-03 | Done in code: trim, split, slip, gain, fades/crossfades and shapes; musical warp markers, background transient analysis and tempo-following pitch-preserving caches (format 30). Windows listening/quality checks pending | Windows listening and quality checks pending | Warp markers need T1-01 | `Timeline.h`, `TimelineView.h`, `TempoWarp.h` |
| T1-10 | Browser for samples, presets and plugins | BROWSE-01, INST-08 | Done in code: searchable factory presets and local WAV/MP3 folders with independent preview, explicit import and browser drag/drop into Session/Song, opening on the bundled Starter Pack, with MIDI clip and drum groove import by menu or drag-and-drop; manual-BPM pitch-preserving sample preview and manual-key key-matched preview implemented; searchable plugin browser (stock effects and scanned VST3, by name, maker, category or kind, blocked plugins marked) on the Plugins page and View > Plugin browser. A single WAV/MP3 or MIDI file dragged from Explorer lands the same way. A Detect BPM button estimates a sample's source BPM on a worker and refuses one-shots and audio with no steady pulse (claim #237). A Detect key button estimates the source key the same way and refuses drums, noise and lone tones (claim #246). Plugin preset browsing: Presets... on the Plugins page lists a VST3 plugin's programs and .vstpreset files (user, shared and bundle folders) with search, and loads one under the fault trap; tested against the real test VST3, a Windows check with real plugins pending. Sample preview tempo now uses the Song playhead or stopped cursor tempo-map segment (claim #354), with stale-preview cancellation at effective BPM changes; a tempo change while a matched preview is rendering or still sounding now renders it again at the new tempo (it restarts from the sample's start, on the next beat while playing), so no second Preview is needed, and a project key change or a Song seek matches it again the same way; in the Song a matched preview now follows the tempo map (and loop) through its five seconds, rendered for the beat it will start on in one continuous stretch, and crossing a change does not restart it. Matched previews now wait for a transport quarter-note beat while playing, following Song position through seeks and loop wraps; stopped/unmatched previews remain immediate (claim #373), with Windows listening pending | Windows listening and real-plugin checks pending | - | new browser view; `ClipBin.h` |
| T1-09 | Plugin reliability and coverage | PLUG-01, PLUG-02, INST-10, AUTO-03 | Done in code: VST3 hosting, crash containment, background scans; part 1 a remembered blocklist of plugins that crashed while hosted plus a startup scan for new plugins; part 2 VST3 instruments on Channel Rack channels (INST-10); part 3 plugin parameter automation in Song playback (AUTO-03); part 4 latency compensation for rack instruments (#183); part 5 automation of rack-instrument and master/return/bus plugin parameters (#199); part 6 live MIDI input into rack instruments (#201); part 7 export and freeze tested against live playback with latent, automated plugins and a rack instrument; part 8 one Windows sign-off list for real plugins (Supermassive on a track, return, bus and master; a rack instrument; automation; live MIDI; export/freeze against live) in docs/WINDOWS_AUDIO_CHECKLIST.md. Windows and commercial-plugin checks NOT RUN | Real-plugin sign-off: check tool run (step 1); listening steps 2-10 pending | - | `Plugin*.h`, `RackEngine.h` |
| T1-11 | UI and workspace | UI-01 | Done in code: detachable windows, menus, theme and saved local layouts with monitor-aware restoration and live display/work-area recovery for open windows (claim #375), with hidden/minimized deferral; physical multi-monitor/DPI checks pending | Physical multi-monitor and DPI checks pending | - | `DetachableView.h`, `MainComponent.h` |
| T1-12 | Windows hardware verification | QA-03 | Ongoing; needs people with audio interfaces, MIDI controllers and plugins | This is the testing workstream: needs people with audio interfaces, MIDI controllers and plugins | - | `docs/WINDOWS_AUDIO_CHECKLIST.md` |

**Good first parallel set:** T1-01, T1-02, T1-05, T1-06, T1-07, T1-09, T1-10 and T1-12 touch mostly
separate files. T1-03 and T1-04 should start with a shared design doc, because they change the
project model everyone else builds on.

#### Milestone A: project engine (T1-01 to T1-04)

Prove the skeleton: Project -> universal tracks -> clips -> patterns -> devices -> routing ->
automation -> tempo -> undo/redo -> save/load.

#### The Command Engine (T1-02)

Do not build the Workflow Assistant yet; build the Command Engine. Every user operation should
eventually be a named, undoable command, for example:

```
CreateTrack  DeleteTrack  MoveTrack  RenameTrack  ColorTrack
CreateClip   DuplicateClip  MakeClipUnique
SetParameter  AutomateParameter
CreateBus  RouteTrack  CreateSend
InsertDevice  MoveDevice  RemoveDevice
CreateGroup  AddToGroup
SetTempo  SetChord  SetArrangementSection
```

with **Execute, Undo, Redo, Batch and Preview**. This is not only for AI: it gives reliable
undo/redo, macros, keyboard actions, MIDI controller scripting, user scripting, batch processing
and workflow automation. The eventual assistant becomes a natural-language front end to the same
commands. The implemented first slice wraps the existing undoable track operations, with tests
that a batch is one undo step. Track volume/pan commands extend this foundation; remaining
operations and adoption by the existing UI follow in later slices.

#### Milestone B: MIDI production (T1-06, then Tier 2)

The target is the best compositional environment, not "has a piano roll".

- **Piano Roll V1:** draw, paint, delete, move, resize, split, duplicate, velocity, quantize,
  transpose, scale highlighting, ghost notes, multi-select, copy/paste, undo/redo.
- **Piano Roll V2:** probability, per-note expression, MPE, editing several clips at once,
  humanization, chord detection, chord tools.
- **Piano Roll V3:** generators, Euclidean rhythm, mutation, groove extraction, voice leading,
  harmonization, bass generation.

#### Milestone C: audio engine (T1-07, T1-08)

Audio tracks, recording, monitoring, input routing, waveform rendering, clip trimming, fades,
gain, crossfades, stretching, looping, punch recording, comping, multichannel recording and
latency compensation. When this works well, add warp-style processing.

#### Milestone D: mixer (T1-05)

Track -> insert chain -> sends -> bus/group -> master, plus sidechains, parallel routing,
groups, sends/returns, delay compensation, metering and automation. Later: a traditional mixer
and a node routing view (MIX-06) that edit exactly the same routing graph.

#### Milestone E: Create + Arrange (T1-03)

A pattern made in the Create views is the same object that launches in Perform (Session) and is
placed in Arrange (Song). Editing any representation updates every one of them. This is the
architectural feature to guard most carefully: it unifies the three workflows instead of
cloning them.

### Tier 2: what makes Alien Studio competitive (after Tier 1)

Expand the partly done items first. Emphasis on T2-01 and T2-02: the sampler and racks must be
genuinely integrated rather than checkbox features.

| Order | Workstream | Checklist IDs | Status today | Testing |
| --- | --- | --- | --- | --- |
| T2-01 | Integrated sampler: audio clip -> quick sample -> slice -> multisample -> granular/resynthesis, one audio object throughout (Milestone G) | INST-07, PROD-03 | Partial: eight-pad drum sampler and sample channels; equal and automatic attack slicing to eight pads with shared audio, editable frame boundaries and Undo (format 33); Session audio sliced to pads; equal and attack slicing of a Channel Rack sample into channels (format 37) or onto the keys of one channel (key zones, format 38); multisamples from several files on one channel's keys, by the note in each file's name (format 39); a key zone editor (each zone's keys, root and frames, or remove it, one Undo step each, overlaps and ranges past the file refused; frames no format change, Windows listening pending); Quick Sample shares decoded audio from Session clips and Song audio sources with a new Channel Rack sampler in one Undo step; granular playback of a sample channel: windowed grains from a chosen position while a note is held, with grain length, density and spray (format 42, Windows listening pending); Resettable grain controls with full menu endpoints; Granular playback presets in the Channel Rack; Quick granular sampling from Session clips and Song audio sources; Additive resynthesis of a sample channel: the pitch and first 32 harmonics measured at a chosen position, played as sine waves at any note while it is held (format 46, Windows listening pending) | Windows listening pending |
| T2-02 | Instrument and effect racks with macros; remaining stock effects | RACK-01, FX-01, FX-02 | Partial: eight-slot FX rack per track and return, fifteen stock effects including stereo chorus, phaser, transient shaper, bit crusher, stereo imager, flanger and de-esser; eight macros per track, bus, return and master rack, each moving mapped plugin parameters across their own ranges (RACK-01 part 1, format 40, Windows listening pending); a Song automation lane per macro, played by moving the mapped parameters (RACK-01 part 2, format 41, Windows listening pending); FX rack presets save a rack's effects and macros to a file and load them in place of another rack's in one Undo step (no format change, Windows check pending); layer channels in the Channel Rack, whose notes play up to eight other channels together (instrument racks part 1, format 43, Windows listening pending); instrument layers on a track: up to three more instrument plugins, each playing the notes in its key range at its own level, mixed with the track's instrument before its FX and lined up for plugin latency (instrument racks part 2, format 44, Windows listening pending; the Plugins panel lists layers with their keys and level and adds, opens, sets and removes them; each layer has up to four FX of its own that only it plays through, lined up for latency with the rest of the instrument (instrument racks part 3, format 44); the FX-01 and FX-02 effects are all implemented in code); Instrument rack presets: a track's whole rack (instrument, layers with keys, velocities, transpose, level and FX, effects and macros) saved to a file and loaded in place of another track's rack in one Undo step (no format change, Windows check pending); each instrument layer can also be transposed by -24 to +24 semitones, for example a pad an octave above the instrument (format 45, Windows listening pending); each instrument layer also has a velocity range, so layers can split a track by how hard it is played (format 45, Windows listening pending); Macro variations: a rack keeps up to eight named snapshots of its eight macro values and recalls one as one Undo step; Randomize moves the mapped macros (format 48, Windows listening pending) | Windows listening pending |
| T2-03 | Mixing and mastering environment | FINISH-02 | Partial: stock EQ, compressor, limiter, saturator, filter, reverb, delay; Song export loudness report; **Add mastering chain** on Master FX appends a gentle, editable EQ, compressor and limiter preset as one Undo step (#298, no format change, Windows listening pending); **Analyse and master** renders the Song without Master FX, measures integrated loudness, true peak and a four-band tonal balance, and adds the same chain with small bounded EQ moves toward a broad reference and limiter gain toward -14 LUFS (FINISH-02, no format change, Windows listening pending); a target chooser beside it picks the loudness and balance: streaming -14, pop and electronic -9, hip-hop -10, rock -11, acoustic -18 or speech -16 LUFS, each a broad tilt rather than a measured genre curve (kept for the session, no format change, Windows listening pending); a reference track on Master FX: a WAV or MP3 measured for integrated loudness, matched to the chosen target (or played as it is) and heard in place of the mix with Hear reference, at the same Song position while the transport plays (kept for the session, no format change, Windows listening pending); Compare without Master FX at matched loudness: one toggle on Master FX plays the mix before the chain, turned to the loudness after it, so the chain's sound is judged rather than its level (kept for the session, no format change, Windows listening pending); a live loudness meter on Master FX showing the Master output's momentary, short-term and integrated LUFS (BS.1770 at any device rate) with Reset (no format change, Windows listening pending); a Master spectrum on Master FX: 1/6-octave bands from 20 Hz to 20 kHz of what the Master output plays (the mix or the reference), from an FFT on the interface thread (no format change, Windows check pending); Match the reference track as a mastering target: Analyse and master leans the EQ toward the loaded reference's own four-band balance and the limiter toward its loudness (no format change, Windows listening pending); Gentle, Transparent and Punch presets for Add mastering chain on Master FX; the reference can be matched to the mix's loudness as the Master meter measured it (the default), to the mastering target, or played as it is; the meter pauses while the reference is heard (no format change, Windows listening pending); the Master spectrum also draws the mix's running average and the reference's average spectrum at its playback level, to compare tonal balance (no format change, Windows check pending); a stereo row on Master FX showing correlation, width and balance of the Master output, flagging a mix that cancels in mono (no format change, Windows check pending) | Windows listening pending |
| T2-04 | Chord and arrangement system: chord track, project-wide scale, arrangement sections (Milestone H foundation) | CHORD-01, MIDI-06 | Partial: chord builder and scales inside the Piano Roll; Song sections and chord track; a section moves with its clips to the playhead (#309, no format change, Windows check pending); a section is copied with its clips to the playhead (`CopySongSection`, no format change, Windows check pending); two sections swap places with their clips (`SwapSongSections`, no format change, Windows check pending); a Song MIDI clip's notes fit to the chord track (no format change, Windows check pending); a chord or section's MIDI can be an arpeggio or a bass line (no format change, Windows listening pending); Export named Song sections as WAV; octave bass MIDI generation from Song chords and sections; Navigate to named Song sections from the arrangement; Keyboard navigation between Song section starts; Select clips that overlap a Song section; Up-down MIDI arpeggios from Song chords and sections | Windows check pending |
| T2-05 | Live performance: follow actions, scene capture, record performance to the Song, controller mapping, crossfader, live looping (Milestone F) | LIVE-05, LIVE-02 | Partial: clip and scene launch on the beat or bar, MIDI CC mapping, a Session mixer crossfader with Off/A/B track assignments (assignments and position last for the open project session), and capture of playing Session clips into a new scene in one Undo step; Linked capture of playing Session clips; Record performance to the Song: Record to Song in Session notes what each track plays and, when stopped, places each stretch as a Song clip of its Session cell after what the Song holds, in one Undo step (no format change, Windows live checks pending); Reveal captured scenes in Session; Scene follow actions: after 1 to 64 bars a scene launches the next, previous, first, last or any other scene, or stops every clip, starting exactly on the bar (format 47, Windows live checks pending) | Hardware live checks pending |

Milestone F (Perform) starts only after the shared clip model (T1-03) is stable.

### Tier 3: what could make Alien Studio better than competitors (not scheduled)

- **Source conversion pipeline (CONV-01 to CONV-03):** audio -> stems -> MIDI, chords and
  groove -> sampler or instrument -> editable pattern. Stem separation alone no longer
  differentiates (Ableton Live 12 has it); the pipeline does.
- **Global musical intelligence (INTEL-01):** one chord and scale context in the project
  model feeding the Piano Roll, patterns, bass generator, arpeggiator, Session Players, pitch
  correction and the arrangement, instead of eight disconnected "smart" features. Protect this
  direction in every Tier 1 and Tier 2 design.

### Tier 4: frontier features (not scheduled)

Large native instrument collection (INST-03 to INST-06, INST-09), advanced source separation,
intelligent Session Players (PLAYER-01), the Workflow Assistant (AI-01) and cloud collaboration
and version history (CLOUD-01).

**Advanced audio (Milestone I),** after the above: pitch editing (PITCH-01), spectral editing,
audio to MIDI, stem separation, transient/sustain decomposition, resynthesis and polyphonic pitch.

**Workflow Assistant (Milestone J), explicitly postponed** until the Command Engine is mature. It
then needs no special-purpose hacks: Interpret -> Plan -> Preview -> Execute -> single undo,
through the same commands everything else uses. Add an Explain mode that analyses and suggests
without changing anything: Analyze -> Explain -> Suggest -> Preview -> Apply -> Undo.

**AI composition assistant plan (AI-01, added 2026-11-24, not scheduled):** an optional,
off-by-default assistant for chords, drum patterns, melodies, synth sounds and arrangement,
using the user's own Claude (Anthropic) or OpenAI API key, stored with Windows Credential
Manager and never in projects or the repository. Model output is untrusted: it is checked and
clamped, previewed as a draft, and an accepted proposal is one Undo step through the Command
Engine. Increments J1 to J9 start with offline rule-based chord and drum generators that work
without AI. See [AI_ASSISTANT_PLAN.md](AI_ASSISTANT_PLAN.md).

**Splice connection (BROWSE-01, not scheduled):** an optional Splice tab in the Sample
Browser for Splice subscribers, through Splice's hosted MCP server and the user's own Splice
sign-in. It needs no AI and can ship before the assistant; the assistant can later search Splice
too. Downloads use the user's credits and always need a click; instruments are not covered.
Increments S1 to S5 are in [AI_ASSISTANT_PLAN.md](AI_ASSISTANT_PLAN.md).

## User-requested features (added 2026-12-16, not scheduled)

Gaps found by comparing public feature requests from users of other DAWs with Alien Studio. Sources,
vote counts and their limits are in [USER_REQUEST_RESEARCH.md](USER_REQUEST_RESEARCH.md). These rows
are candidates, not claimed work; counts from different sites cannot be compared. The strongest
request already covered by an open item is ARA 2 (PARITY-38 in the parity audit).

| ID | Request | Priority | Evidence | Builds on |
| --- | --- | --- | --- | --- |
| REQ-01 | MIDI take lanes and comping for loop and repeat recording | High | Strong: Bitwish 240 | Audio take lanes (REC-02); MIDI recording (MIDI-02) |
| REQ-02 | Host third-party MIDI effect plugins ahead of an instrument | High | Strong: Studio Pro 287 | MIDI FX rack (PARITY-09); plugin host |
| REQ-03 | Split a stereo clip or recording into two mono tracks | High | Strong: Studio Pro 289 | Audio clip actions |
| REQ-04 | Dim solo: non-soloed tracks stay audible at a set lower level | High | Strong: Studio Pro 270 | Mixer solo and Cue/PFL (PARITY-26) |
| REQ-05 | Open a project with plugins switched off, and switch off a failing one | High | Medium: Cubase 73, Logic poll 40 | Plugin blocklist; sandbox (PARITY-38) |
| REQ-06 | Show several controller lanes at once in the piano roll | Medium | Medium: Logic poll 70 | CC lanes (PARITY-06) |
| REQ-07 | Link plugin parameters across grouped tracks | Medium | Strong: Studio Pro 209 | Track folders, VCAs |
| REQ-08 | Import chosen tracks, buses and racks from another project | Medium | Strong: Studio Pro 196, Logic poll 33 | Project loading; rack presets |
| REQ-09 | Measure and remove audio dropouts while adding or changing tracks and plugins during playback | Medium | Medium: Cubase 122 | Engine snapshot publication; verify first |
| REQ-10 | Expression and articulation maps | Medium | Medium: Cubase 118 | Piano roll, MIDI output |
| REQ-11 | Time-stretch mode for sampler channels and drum pads | Medium | Medium: Bitwish 107 | Warp engine (PARITY-16) |
| REQ-12 | Colour tracks automatically from their names | Low | Medium: forum poll 53/95 | Manual track colours |
| REQ-13 | Notes attached to a track or a Song position | Low | Medium: forum poll 40/95 | Song markers |
| REQ-14 | Option so the mouse wheel does not move faders and knobs | Low | Medium: Cubase 75 | Mixer controls |
| REQ-15 | Tabbed plugin editor window | Low | Medium: Cubase 51 | Plugin editor windows |
| REQ-16 | Rename a plugin instance in a rack | Low | Weak: Cubase 37 | FX racks |
| REQ-17 | CPU load and latency shown per track | Low | Weak: Logic poll 37 | Latency reporting |
| REQ-18 | Quantize audio to the grid from detected transients | Low | Weak: Bitwish thread | Warp markers |
| REQ-19 | Step recording of notes from a keyboard | Low | Weak: Bitwish thread | Piano roll, Channel Rack |

## Earlier roadmap notes

The integration branch combines the redesigned project/controller UI with drum kits,
arrangement/WAV export, disk-streamed recording and offline tempo matching. Project v6
also stores initial VST3 instrument/FX racks. See README for the supported workflow
and WINDOWS_AUDIO_CHECKLIST.md for unverified hardware/plugin checks.

The Song view (the arrangement tab, now a main view with a Song mode switch that plays the whole song from any view) is a full arrangement timeline (Session clips and Channel Rack patterns, snap/zoom/selection/loop/markers, WAV export of the song or loop; project v8).

Clips on the timeline have fade handles and equal-power crossfades (project v11).

Remaining work: Windows plugin/device listening tests; plugin/send automation and tempo-warped audio clips on the timeline; long-file streaming Session playback; waveform editing; live warp markers;
plugin automation, sidechains/multi-output, freeze and runtime crash isolation.

Tracks can be armed and recorded onto the Song with count-in, punch and latency compensation (REC-02); take lanes and comping for loop recording remain.

## Next: step sequencer, limits and chords (planned October 2026)

Planned, not implemented. Each item is its own branch and pull request, with tests and the Windows
checks it needs; order may change as work lands.

1. **Finish the Channel Rack "Next" items.** Done: multi-channel selection (#67), opening a channel
   straight into the piano roll (#68) and resizable name columns (#71).
2. **Step sequencer v2, together with raising the limits.** Part 1 is in review: project format 12
   adds per-step gate, nudge and ratchets, and the rack grows to 64 channels and 128 steps. The
   Session limits did not need a format change after all (tracks, scenes and notes are already
   variable-length lists in the file); they need new clip storage instead (see *Limits*). The rest:
   - *Per-step expression:* gate (note length), micro-timing nudge, ratchets/retriggers (2-4 hits
     inside a step) and trigger conditions (every Nth pass, first pass only, fill, not first) on
     top of the existing velocity, pan, pitch and chance.
   - *Per-channel timing:* each channel's own length (polymeter) and rate (1/8, 1/16, 1/32,
     triplets), and swing per channel as well as for the rack.
   - *Generators and tools:* Euclidean rhythms, seeded random fill with density, humanise,
     shift row, an undoable "variation" command, step entry from MIDI pads and quantized live
     recording into the rack.
   - *Channels that play notes:* a channel can drive the built-in synth or a VST instrument, with
     its own piano roll and scale-aware pitch steps (FL Studio's channel piano roll).
   - *Sampler controls per channel:* envelope, sample start, reverse, filter and fine tune, also
     drawable per step as graph-editor lanes.
   - *Limits:* rack channels and steps are raised (64 and 128). Still to do: more notes per clip
     than 1,024, more tracks/scenes than 16/32, and MIDI scene mapping beyond scenes 1-4. Every
     clip holds a fixed 1,024-note array (32 KiB), and the song snapshot copies one per track and
     scene (about 16 MiB, three of them in flight), so raising them as they are to, say, 64 tracks,
     128 scenes and 4,096 notes would make each snapshot about 1 GiB. Clips need shared,
     immutable, right-sized note storage (as rack patterns already have) before the limits can
     rise; memory, scheduling cost and real-time safety need their own tests.
   - *Ableton-style extras, later:* a 4x4 pad view of the same channels, note repeat, per-pad
     effects and sends (sends depend on MIX-02 bus routing), A/B pattern variations, pattern
     chaining and "split by channel" when placing a pattern on the Song.
3. **Chord production.** The piano roll already has a single-chord stamp, strum, inversion,
   arpeggiate and scale guides; the new work is about progressions:
   - *Chord pads:* choose a key and scale and get its diatonic chords (I-vii) as pads, playable
     from the mouse, the computer keyboard or MIDI, with voicing controls (spread, octave and
     automatic voice-leading).
   - *Progressions:* common progressions to audition and drop into a clip or onto the Song as
     one undo step.
   - *Chord effect on a track:* one played note sounds a chord.
   - *Chord track on the Song,* followed by other clips and by the rack's pitch steps (last: it
     touches playback, editing and export).
4. **Take lanes and comping** for loop recording (the rest of REC-02).

Historical milestone notes below describe the earlier stacked branches.

# Alien Studio delivery roadmap

Status: first track/mixer and portable-project implementation, pending PR review.
These are incremental milestones, not promises of full commercial DAW parity.
Every milestone retains one shared track/clip/project model and real-time-safe
processing. Each needs automated coverage and Windows listening/device testing.

## Reviewed existing work

PR #22 captures JUCE audio initialization failures and shows a deferred warning
through a SafePointer. It has no review findings and its Windows checks passed.
No confirmed defect was found in this review; it remains a separate unmerged PR.
Do not duplicate its change here or assume it is already on main.

## Implemented in this change

- Independent 16-voice Session synths with per-track presets and basic mixing.
- Project v3 persistence with v1/v2 preset migration and validated mixer values.
- Portable project copies with deduplicated audio and relative media references.
- Corrected README claims and a concrete Windows audio verification checklist.

Remaining boundaries: up to 16 tracks and 32 scenes (the engine pre-allocates
this capacity; raise maxSessionTracks/maxSessionScenes to grow it), 1,024 notes
per clip, 12 factory synth presets, MIDI CC mapping for scenes 1-4 only, live
input on a separate Device rack synth, and no recording or warping. Reordering
or deleting tracks/scenes stops Session playback at the next launch boundary. Audio clips play once at their original duration. A
quantized launch does not tempo-sync their audio. Media is still decoded into RAM
under the existing limits; collection is not streaming.

## Ordered feature milestones

1. **Drum sampler and browser.** Load original/licensed samples into pads, audition
   with velocity, map MIDI notes, and sequence distinct drum voices. Save all pad
   mappings and collect their media. Test polyphony, retrigger/choke, missing
   assets, stop/panic, and bounded rendering. Extend step lengths separately.
2. **Arrangement and WAV export.** Put existing audio/MIDI clips on a common
   timeline; move/duplicate/trim/loop with undo. Capture Session launches into
   arrangement. Render a defined song range and tails to WAV using the same DSP.
   Test timeline boundaries, sample-rate/block-size consistency, cancellation,
   and saved arrangements. Finish a three-minute example song as acceptance.
3. **MIDI recording.** Explicit track input/monitor selection, metronome/count-in,
   timestamped capture, overdub/replace, quantize, sustain, and undo. Preserve held
   note ownership when changing track; test disconnect/stop/loop boundaries.
4. **Audio recording and editing.** Input channels, arm/monitor, disk writer queue,
   latency alignment, trim/fade/crossfade, take lanes and comping. Test disk-full,
   underrun, cancellation, long recordings, and device changes without losing
   existing takes. Never perform filesystem work in the audio callback.
5. **Production mixer.** Parameter automation, insert effects, buses, sends,
   sidechain and delay compensation. Validate routing cycles, bypass/state recall,
   sample-accurate automation, overload behavior, and output/stem rendering.
6. **Plugin hosting.** VST3 SDK/license review, external scan worker, failed-plugin
   recovery, instrument/effect state, automation, latency reporting, and freeze.
   Verify real plugins on Windows; a passing mock host is insufficient.
7. **Advanced editing and assistance.** Quality-evaluated time stretch/warp and
   pitch correction, expressive MIDI/articulations, chord-aware accompaniment,
   stem separation and mastering assistance. Assess algorithm/model licensing,
   CPU cost, audible artifacts, and optional downloads before committing a design.

## Reliability alongside every milestone

Project-wide undo/redo, autosave/recovery and unsaved-changes prompts are in
place; extend them to each new feature (recording takes, arrangement edits,
plugin state). Grow track capacity with bounded audio scheduling. Add hardware
results to WINDOWS_AUDIO_CHECKLIST.md. Keep actual test results distinct from
planned tests, and never label hardware performance verified from CI alone.

## Drum sampler milestone update

Implemented: eight sample pads per track, local file browser, velocity-sensitive
one-shots, fixed 16-voice polyphony, hat choke pair, external MIDI routing,
piano-roll sequencing, v4 kit persistence and portable collection. Focused DSP
and integration tests cover reset, source isolation and allocation-free operation.
Still later: dedicated multi-lane 16/32/64-step drum editor, sample trimming,
streaming, factory sample packs, and more elaborate pad modulation.

## October 2026 implementation update

Implemented foundations now include per-track eight-pad sample kits/browser,
arrangement timeline with WAV export, disk-streamed mono/stereo input takes,
and offline fixed-tempo WSOLA rendering. Audio lab adds explicit input settings,
record state/meter, destination display and a separate tempo-render workflow.
Full recording/editing and warping milestones remain open: streaming playback,
latency compensation, count-in/punch/overdub, trimming/fades, take lanes/comping,
automatic BPM, warp markers and transient-aware algorithms. Windows listening and
visual checks remain separate gates from the passing offline tests.

## T1-03 design entry point

The numbered Core 1.0 priority plan is proposed in PR #100. Start T1-03
(ARCH-01 / LIVE-03) with [the shared clip/pattern model design](SHARED_CLIP_MODEL.md).
The design defines source identity, linked/independent copies, lossless rack data,
real-time publication, project migration and incremental acceptance gates.
It is a proposal; the common model and cross-view migration are not implemented yet.

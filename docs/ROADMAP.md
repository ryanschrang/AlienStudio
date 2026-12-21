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
| T1-01 | Tempo and time-signature map | TEMPO-01 | Done in code on Song (#104, #114); Windows listening pending; the project tempo may have two decimals (for example 174.5; project format 109): right-click the tempo to type it, Ctrl-drag for hundredths, scripts may send a fraction to SetTempo; a Session scene tempo trigger is still a whole number; no listening check yet; a ramp between two tempi is written as a run of small tempo changes (a sixteenth note each) that follow a straight line in beats, so the Song plays, exports and saves it with the existing tempo map and an older build plays it as it is; right-click the ruler after setting the cursor and choose "Ramp tempo from the cursor to here..." (PARITY-24 slice 2); no listening check yet; the project tempo and every Song tempo change now accept 20 to 999 BPM instead of 60 to 200 (PARITY-24 slice 1, whole BPM only; the tempo bar slider, the ruler tempo prompt, Command Engine SetTempo/SetTempoChange and the project load check all use the one range in `timeline::minTempo/maxTempo`; no format change, so an older build refuses a project saved below 60 or above 200 BPM; Windows listening pending); a MIDI clip can carry a groove from the Piano Roll's Groove Pool ("Play <groove> live...": Timing %, Velocity %, Humanize %, Groove Amount %); the clip plays its notes moved and accented by that groove while the notes stay as written, "Bake the live groove into the notes" writes it in as one Undo step and "Remove the live groove" drops it (PARITY-29 part 2); not heard on Windows; after "Separate audio into stems..." finishes, Alien Studio offers to create four tracks (Drums, Bass, Other, Vocals) as one Undo step and load each stem at the start of the Song, so the stems stay lined up with each other (PARITY-35 part 1); and File > "Add stems from a folder..." does the same for four WAVs (Drums, Bass, Other, Vocals) made in another program, with no ONNX model needed; the folder menu item is not tried by hand; a tempo ramp can be curved (PARITY-24 slice 3): "Ramp tempo from the cursor to here" on the Song ruler is a submenu of Straight, Ease in, Ease out and S-curve, still written as sixteenth-note tempo steps as one Undo step, with no format change; TempoRampTests check every shape starts and ends where a straight ramp does, never turns back, keeps to the step limit and takes the time its curve takes; not heard on Windows; the separated stems (PARITY-35 part 2) can start at the Song cursor instead of bar 1, and after "Separate audio into stems..." of a file that a Song clip plays from its first sample (not trimmed, warped or transposed), "Under the original clip" puts them at that clip's start and mutes it, in the same Undo step as the four tracks; File > "Add stems from a folder..." asks the same (without the original-clip choice); StemSeparationTests cover which clip is chosen and the cursor placement; the dialog is not tried by hand and a real model is still not run; a clip trimmed at its end keeps playing its stems to the end of the file; a Session scene tempo trigger now takes the full project range (20 to 999 BPM, two decimals) and can be typed from the scene menu (project format 112; CommandEngineTests cover the bounds, save/load, script and launch; the menu and box not tried by hand) | Windows listening pending | - | `Timeline.h`, `StepClock.h`, `ToneEngine.h`, export |
| T1-02 | Command Engine (see below) | CMD-01 | Partial: structural track commands, track volume/pan/mute/solo, sends, returns, return strips, buses, track output, sidechain keys, plugin devices, master volume, project tempo, Song tempo and time signature changes, and Channel Rack channels, sounds, samples, steps, notes, patterns, grooves and swing, and Song markers, the loop range, the song length, sections, chords and Song clip moves, trims, slips, deletes, gain, fades, crossfades, groups, loop, reverse, splits, duplicates and copies, take comps, warp markers, automation lanes, placing clips and Song paste, and Session and Song clip notes, the live sound, the Session launch timing, the 16-step sequencer's steps, track sounds, Song sample imports, track recording setup (arm, input, monitoring), new Song clips and unique placements, the project key, the recording settings and the drum pads, Execute/Undo/Redo/Batch/Preview; Session track menus, Session/Mixer track volume/pan/mute/solo controls and Mixer send, return, bus and output controls and the Plugins device buttons and sidechain menu and the transport tempo control, Song ruler tempo and time signature editors and Channel Rack channel, sound, sample, step, pattern, groove and swing controls and the channel piano roll and the Song marker strip, loop strip and Loop button and the Song clip drags, keys and clip actions use commands, including gesture grouping; Session MIDI creation and all-type duplication/independence, all-type Session clip delete/clear, clipboard paste/link/independence, Session clip movement, rack pattern creation/assignment, clip audio removal and import, and scene commands; completion audit in T1_02_COMPLETION.md; every audited code item is done (prepared audio takes, prepared plugin presets, cross-family plugin transactions, generic rack and timeline routes and the setClipPattern setter retired); new Tier 2 operations use the command contract as they arrive; WS-1 adds per-track MIDI output command registration and preview/undo coverage; CommandEngineTests build and physical MIDI hardware checks remain pending; fix: the MIDI OUT device list now shows the output ports present at startup (it filled only when the port list changed), and Refresh always rebuilds it; TypingPianoFocusTests check it; multi-port MIDI input delivery and undoable per-track source/channel filters, saved in format 74 (multi-track take capture and physical controller checks pending) | Automated tests; native acceptance pending | - | `CommandEngine.h`, `ProjectController.h`, `DocumentHistory.h` |
| T1-03 | One clip/pattern model shared by Create, Perform and Arrange | ARCH-01, LIVE-03 | Done in code: clip library (A), library-owned Session cells (B1), linked cells (B2a), Song placement clips (B2b), Channel Rack patterns as library clips (C), explicit rack clip launch from Perform (D1), saved Session/Song rack bindings (D2, format 26); D3 overlapping playback instances implemented (format 28); E identity cleanup and measured capacity handoff implemented; Windows cross-view acceptance remains | Windows cross-view acceptance pending | Design doc first; T1-02 helps | `RackModel.h`, `SessionProject.h`, `Timeline.h`, `Arrangement.h` |
| T1-04 | Universal tracks and higher limits | TRACK-01, LIVE-04 | Done in code: A design/baseline and B persistent identity/document adapters (format 29); C1 the callback processes only the track slots in use; C2 Song rack lanes saved apart from track rows (format 32); C3 a build-time capacity setting with a measured 32-track / 64-scene candidate tested in CI; D1 alignment delay lines sized to reported plugin latency, D2 stream voices and sample preview reserved as used, and D3 note state reserved with the slot (engine heap 89 -> 10.5 MiB at 16/32, 23.5 MiB with every slot); D4 peak memory measured during save, open, undo/redo and export; D5 a replaced project's audio freed once the engine lets go of it; D6 old Song and rack snapshots freed one block after the engine leaves them; D7 an open or added track refused with a reason when its slots cannot be prepared; D8 the Channel Rack hit queue reserved per rack channel in use (engine heap 10.9 -> 6.2 MiB); D9 no lost note-offs when a block has more Channel Rack plugin notes than its list holds; D10 unplayed rack hits reported in the status bar and after export; D11 track-instrument MIDI bounded per block, with drops counted and reported; D12 streamed-audio dropouts and unreadable streams reported by track; D13 plugin latency that puts tracks out of step reported; D14 a replaced project's Channel Rack samples freed; D15 Channel Rack instrument delay lines sized to latency; D16 audio no edit can bring back freed during a session; D17 a rack file switched away from freed once no undo step names it; D18 a freeze stopped when a plugin fails during its render, and warned about latency; D19 stem export and freeze peak memory measured, and a freeze at the scene limit refused before rendering; D20 stem and freeze capture delay lines sized to latency; D21 unchanged plugin states shared across undo steps; D22 callback cost measured for silent loaded tracks, sends, audio clips and plugins; D23 silent tracks cost about 40 % less per block, with identical output; D24 repeated measurement shows the callback cost grows linearly from 16 to 32 tracks in use; D25 synth voices about 20 % cheaper when nothing bends them; D26 rack occurrences about 27 % cheaper per block; D27 the fixed cost of a block about halved (alignment lines with nothing to delay, empty group buses); D28 a silent track about 40 % cheaper (the drum sampler visits only voices that can be playing); D29 silent tracks left out of the mixer's sample loop (16 idle tracks about 20 % less); D30 silent tracks skip their per-sample render (16 idle tracks about 8 % less); D31 a tool that times the callback on a real audio device; D32 16 Session clips streamed from disk timed on a device (about 7-13 % more than from memory on the development laptop, no stream ran dry); D33 16 tracks monitoring a stereo input timed offline, and on a device with `--inputs`; D34 16 tracks recording a Song take timed the same way (about the cost of monitoring); D35 that take written to 16 files by the app's recording writer, timed on a device; D36 a VST3 effect on every track timed on a device (`--plugin`); D37 a VST3 instrument playing every track timed the same way (`--instrument`); D38 the 32/64 candidate timed on a device with every row at 32 tracks (about 1.7-2.0 times the 16-track cost; one over-budget callback with 32 Surge XT instances); D39 256, 480 and 512 frames and a real effect on 32 tracks timed on the device with nothing over budget, and the Surge XT overrun found to be a one-off event inside the plugin about 4 s after playback starts; E1 acceptance tests at the compiled limits (structure edits, refusals, undo, reorder and recording in the last cell) and an audit of E's gate against the 32/64 candidate; E2 an audio take with no free cell in a full project refused before it records, and takes on the last track of a full project tested; E3 copy, linked copy, duplicate and make-unique tested at the full grid in the Session and on the Song; supported limits still 16 tracks / 32 scenes until E releases a profile | Audio interface (ASIO), a second machine and hands-on use of a 32-track grid pending; releasing the 32/64 profile is a decision | T1-03 design | `SessionCapacity.h`, `SessionProject.h`, `ToneEngine.h` |
| T1-05 | Mixer routing: groups, buses, sidechain, flexible returns | MIX-03, MIX-04, MIX-05 | Partial: volume, pan, mute/solo, meters, pre/post sends, latency compensation (MIX-01, MIX-02); group buses (MIX-03, #106); stock/VST3 sidechain routing from a track (MIX-04 part 1, #119); up to eight returns that can be added, removed and renamed (MIX-05, format 23); MIX-04 part 2: stock gate, keys after a track's fader and from buses and returns (format 25). MIX-06 first slice: Mixer Routing/Strips switch with track-to-bus/master output nodes using the existing command and identity-safe deferred choices (claim #378); the Routing view also edits sends and their levels, and every sidechain key stage, through the same commands (claims #388 to #478, see MIX-06 in FEATURE_CHECKLIST.md). Done in code; Windows listening checks remain; Track Output menus and the routing graph can send a track after its fader to an enabled physical stereo pair beyond Main. Direct hardware destinations save in format 76 and support Undo. A missing live pair mutes the direct signal while sends stay routed to their returns. Offline stereo exports include direct tracks in Main.; The Mixer Master strip offers a Cue output for the metronome, sample previews and factory preset previews. Enable a physical pair in Audio settings, then select it for Cue. Main is the default, and Off or an unavailable pair silences Cue. Direct track outputs and track Cue buttons remain pending.; Talkback (B5 residual): hold TB on the Master strip to send the current audio-device input to Cue (or Main) and dim the monitor mix by a machine-local preference (default -20 dB); optional MIDI Learn bind is stored with Talkback.json, not the project; ToneEngineTests cover engage/release, dim, Cue routing, no-input refusal and prefs; Windows listening pending | Windows listening pending | - | `TrackMixer.h`, `ToneEngine.h` routing, mixer view |
| T1-06 | Piano Roll V1 completion | PROD-05 | Done in code: transpose, cursor split, ghost notes (#129) and multi-clip editing; Windows listening and manual checks pending; Piano Roll controller lanes (CC and pitch bend) now play in Session and Song playback; they were saved and exported but never sent. A seek takes the values playing there would have left, and stopping centres the bend and lifts the modulation wheel and sustain pedal. ToneEngineTests and PianoRollSequenceTests pass; not heard with a plug-in or hardware. | Windows listening and manual checks pending | - | `PianoRoll*.h` |
| T1-07 | Recording completion | REC-02 | Done in code: loop-pass recording (#107) and waveform take lanes (#121); Windows listening checks pending; clip envelopes (PARITY-18 part 2): an audio clip holds a volume envelope (0 to 2 times its gain) and a pan envelope of up to 64 points, in its content ticks so trim, split and stretch keep them in place (project format 111); edited on the clip itself (click adds, drag moves, right-click deletes), one Undo step each, with a script form (SetSongClipEnvelope); heard in playback and export; TimelineTests, TimelinePlaybackTests, SessionProjectTests, CommandEngineTests and TimelineViewTests cover it; MIDI clip envelopes and independent envelope loop lengths are not built; MIDI clip velocity (0 to 2 times note velocity) and CC1 (0 to 1) envelopes on Song clips (project format 124), edited on the clip, heard in playback and export, with undo and SetSongClipEnvelope targets velocity/cc; CommandEngineTests and SessionProjectTests cover it; not heard or tried by hand; Session clips and linked automation stamps still open; Song MIDI clips take volume and pan envelopes like audio clips, applied to the track instrument ahead of its effects, and any clip envelope can repeat at its own length (every beat, bar, 2 or 4 bars; project format 113; CommandEngineTests cover the edits, save/load and the rendered level; not heard or tried by hand; Session clips have no envelopes) | Windows listening pending | - | `SongRecording.h`, `TimelineView.h` |
| T1-08 | Audio editing completion | EDIT-01, WARP-03 | Done in code: trim, split, slip, gain, fades/crossfades and shapes; musical warp markers, background transient analysis and tempo-following pitch-preserving caches (format 30). Windows listening/quality checks pending; Shift-drag the right edge of a Song audio clip (or "Stretch to double length" / "Stretch to half length" in its menu) time-stretches its audio through warp markers, 1/8 to 8x, one Undo step, script command StretchSongClip (PARITY-16 slice); looped and reversed clips are refused; no listening check yet | Windows listening and quality checks pending | Warp markers need T1-01 | `Timeline.h`, `TimelineView.h`, `TempoWarp.h` |
| T1-10 | Browser for samples, presets and plugins | BROWSE-01, INST-08 | Done in code: searchable factory presets and local WAV/MP3 folders with independent preview, explicit import and browser drag/drop into Session/Song, opening on the bundled Starter Pack, with MIDI clip and drum groove import by menu or drag-and-drop; manual-BPM pitch-preserving sample preview and manual-key key-matched preview implemented; searchable plugin browser (stock effects and scanned VST3, by name, maker, category or kind, blocked plugins marked) on the Plugins page and View > Plugin browser. A single WAV/MP3 or MIDI file dragged from Explorer lands the same way. A Detect BPM button estimates a sample's source BPM on a worker and refuses one-shots and audio with no steady pulse (claim #237). A Detect key button estimates the source key the same way and refuses drums, noise and lone tones (claim #246). Plugin preset browsing: Presets... on the Plugins page lists a VST3 plugin's programs and .vstpreset files (user, shared and bundle folders) with search, and loads one under the fault trap; tested against the real test VST3, a Windows check with real plugins pending. Sample preview tempo now uses the Song playhead or stopped cursor tempo-map segment (claim #354), with stale-preview cancellation at effective BPM changes; a tempo change while a matched preview is rendering or still sounding now renders it again at the new tempo (it restarts from the sample's start, on the next beat while playing), so no second Preview is needed, and a project key change or a Song seek matches it again the same way; in the Song a matched preview now follows the tempo map (and loop) through its five seconds, rendered for the beat it will start on in one continuous stretch, and crossing a change does not restart it. Matched previews now wait for a transport quarter-note beat while playing, following Song position through seeks and loop wraps; stopped/unmatched previews remain immediate (claim #373), with Windows listening pending; Sample browser, drag/drop, preview and audio analysis accept FLAC, AIFF, AIF and OGG alongside WAV and MP3 through src/AudioImportFormats.h (Windows checks pending); import, the sample browser, previews and the sample library accept .m4a and .aac files, decoded through Windows Media Foundation (PARITY-03 part 2; REX still not covered; no format change); AudioClipImportTests cover the extensions, registration and corrupt files; no real M4A file was decoded; Sample library (PARITY-12, no format bump) pins multiple folders as Places, with colour-coded collections, Favorites, filename BPM/key/instrument tags, a saved local index and Find similar. SampleLibraryTests and SampleBrowserTests cover parse, filter, persistence, corrupt-file recovery and the browser filters. Windows listening and a large pack on disk are not verified.; track folders (PARITY-32 part 3): a folder groups Session tracks (saved in the project, format 108); collapsing hides all but its first track in the Song view; start, add to, take out of, rename, collapse and dissolve from the track header menu, each one Undo step (SetTrackFolders); TrackFoldersTests, CommandEngineTests, TimelineViewTests and SessionProjectTests cover it; not seen on screen yet; track versions (PARITY-32 part 3b): a Song track holds up to 16 named versions of its clips with one playing (project format 110); new (copy of the current one), play, rename and delete from the track header menu, each one Undo step, with a script form (EditTrackVersion); TimelineTests, CommandEngineTests, TimelineViewTests and SessionProjectTests cover it; automation is not versioned; PARITY-03 REX/REX2 first slice — `.rex`/`.rx2` in AudioImportFormats; REX1 AIFF+MARK and open uncompressed RX2 PCM import with slice bounds on SessionAudioClip; proprietary compressed RX2 and `.rcy` refused (docs/AUDIO_REX.md); RexImportTests; REX Shared Library not bundled; Windows listening pending | Windows listening and real-plugin checks pending | - | new browser view; `ClipBin.h` |
| T1-09 | Plugin reliability and coverage | PLUG-01, PLUG-02, INST-10, AUTO-03 | Done in code: VST3 hosting, crash containment, background scans; part 1 a remembered blocklist of plugins that crashed while hosted plus a startup scan for new plugins; part 2 VST3 instruments on Channel Rack channels (INST-10); part 3 plugin parameter automation in Song playback (AUTO-03); part 4 latency compensation for rack instruments (#183); part 5 automation of rack-instrument and master/return/bus plugin parameters (#199); part 6 live MIDI input into rack instruments (#201); part 7 export and freeze tested against live playback with latent, automated plugins and a rack instrument; part 8 one Windows sign-off list for real plugins (Supermassive on a track, return, bus and master; a rack instrument; automation; live MIDI; export/freeze against live) in docs/WINDOWS_AUDIO_CHECKLIST.md. Windows and commercial-plugin checks NOT RUN; A4 first slice — macOS Audio Unit hosting via JUCE_PLUGINHOST_AU (scan folders, load gate, UI); VST3 unchanged; CLAP/ARA still open under PARITY-38; PluginScanTests and StockEffectsTests cover format gates and AU discovery; C10/PARITY-41 first MIDI 2.0 slice adds header-only UMP parse and MIDI 1.0 downscale route (Midi2Ump.h); Midi2UmpTests cover note/poly-pressure/CC/program-bank order/pitch-bend and live-pipe handoff. Device UMP I/O, SysEx7/8, clip events and high-res plugin delivery remain pending. Hardware MIDI 2.0 checks NOT RUN.; Live MIDI 1.0 polyphonic aftertouch and program changes are routed to monitored VST3 instruments and configured MIDI outputs. CC 0/32 use the existing controller route and retain order with program changes. MidiInputTests covers ordering, gate isolation, stale device events and allocation. To check on Windows, route a controller to a monitored track, send CC 0, CC 32 and a program change, then hold a key and vary its pressure while watching the MIDI output or using a compatible instrument. Hardware and VST3 checks pending. Clip events, general SysEx and MIDI 2.0 UMP remain pending.; MIDI-10 App SDK endpoint open — WindowsUmpInputBackend opens a real Windows MIDI Services input endpoint when the App SDK is linked (ALIEN_WINDOWS_MIDI_SERVICES) or a test SDK bridge is injected; StubWindowsMidiServicesSdk + Midi2UmpInputTests cover enumerate/open/feed without hardware; clean refuse when SDK absent; SysEx librarian, MIDI-CI, high-res plugin delivery and UMP output remain; Windows hardware listening NOT RUN; MIDI-10 first slice — Midi2UmpInput.h feeds device/fixture UMP words through Midi2Ump into MidiInputPipe (MIDI 1.0 channel-voice + system realtime); WindowsUmpInputBackend probes Windows MIDI Services and refuses cleanly when UMP open is unavailable (no App SDK link / non-Windows); Midi2UmpInputTests cover fixture streams without hardware; SysEx librarian, MIDI-CI, high-res plugin delivery and UMP output remain; MIDI-10 UMP out panel — MidiOutputPanel lists UMP-capable endpoints (ump: ids) beside MIDI 1.0 ports; HybridMidiOutputBackend drains MidiOutputPipe through Midi2UmpOutput encode (MIDI 1.0 or opt-in MIDI 2.0 packets) into the #886 fixture/Windows backend; clean refuse when UMP probe/open fails; Midi2UmpOutputTests pipe round-trip + no-alloc drain; MIDI 1.0 path unchanged; App SDK output open, MIDI-CI, SysEx-over-UMP and high-res plugin delivery remain; no MIDI 2.0 hardware tested; MIDI-10 output slice — Midi2UmpOutput.h encodes MIDI 1.0 channel-voice and system-realtime messages as UMP words (MIDI 1.0 packets, or upgraded to MIDI 2.0 packets with min-center-max scaling) and defines an output backend contract with a fixture backend and a Windows MIDI Services probe that refuses cleanly (no App SDK); Midi2UmpOutputTests round-trip every message through the existing input decoder without hardware. Not routed into the MIDI Out panel; SysEx over UMP, MIDI-CI and per-note controllers remain; no MIDI 2.0 device tested.; optional pinned MDA JUCE VST3 build for 24 effects and instruments, scanned through the existing plugin host; see docs/MDA_PLUGINS.md.; Clip controller lanes now hold channel pressure and program change as well as CC and pitch bend: drawn in the Piano Roll, played to the plug-in instrument and hardware MIDI output, and imported from and exported to .mid files (project format 114). PianoRollSequenceTests, SessionProjectTests, MidiClipExportTests and ToneEngineTests pass; not tried with hardware or a plug-in. SysEx in clips and MIDI 2.0 clip events are still not built.; A SysEx librarian (MIDI settings, SysEx...): capture dumps from the MIDI inputs that are on, save and load .syx files, and send them to a MIDI output. SysExLibraryTests pass; not tried with hardware. SysEx inside clips is still not built. | Real-plugin sign-off: check tool run (step 1); listening steps 2-10 pending | - | `Plugin*.h`, `RackEngine.h` |
| T1-11 | UI and workspace | UI-01 | Done in code: detachable windows, menus, theme and saved local layouts with monitor-aware restoration and live display/work-area recovery for open windows (claim #375), with hidden/minimized deferral; physical multi-monitor/DPI checks pending; C6 localisation first slice — English/Spanish catalogue for application menus, toolbar chrome, Appearance panel and window keymap labels; language lives in Appearance.json (machine-local); LocalisationTests cover catalogue completeness, prefs round-trip and Spanish menu bar; editors and most panels still English; not verified on screen or by a native Spanish reviewer; a Height button on the Song toolbar cycles every track row between Small (30 px), Normal (46 px) and Large (74 px), and Ctrl+Shift+wheel sets any height from 28 to 120 px (PARITY-32 slice 1; one height for all rows, kept as a view setting, so no project format change and it is not saved with the project; collapsible track folders, per-track heights and track playlists are not done; Windows visual check pending); custom keymap, light / high-contrast / JSON skins and a 75%–200% UI scale (PARITY-40) saved on this computer; AppearanceTests cover chords, conflicts, corrupt files and palette fallback; not checked on screen or on Windows DPI; The transport toolbar separates the metronome from the view switch and recording options at supported window widths.; First Contact procedural startup splash (starfield, orbital halo arcs, 24-band spectrum backdrop, 4-stage telemetry and 16-step LED progress bar, booted in the saved theme), six additional built-in studio themes (Nebula Cyan-Magenta, Roswell Bio-Lab, Deep Space OLED, Analog Hardware 1984, Outrun Synthwave and Frost Studio), JSON skin export and live DWM title-bar refresh (no format change; Windows 11 visual/DPI check pending); track playlists first slice (PARITY-32): Song tracks reuse format-110 versions as named playlists (Playlist N); project format 123 saves them as `playlists` (format 110–122 `versions` still open); header menu creates/switches/renames/deletes; inactive playlist lanes (view only) and CompTrackPlaylist pull a range into the active arrangement; TimelineTests, SessionProjectTests, CommandEngineTests, TimelineViewTests and TimelinePlaybackTests cover save/load, comp and active-playlist playback; unlimited Ableton-style take lanes and Session-view playlists are not done; Windows visual check not run; Localisation second slice: the Piano Roll's buttons, labels, tool and scale choices, Edit menu and lane names are in Spanish when the language is Spanish. Tooltips, status messages, dialogs and the other panels are still English; not checked on screen or by a native speaker. | Physical multi-monitor and DPI checks pending | - | `DetachableView.h`, `MainComponent.h` |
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
| T2-01 | Integrated sampler: audio clip -> quick sample -> slice -> multisample -> granular/resynthesis, one audio object throughout (Milestone G) | INST-07, PROD-03 | Partial: eight-pad drum sampler and sample channels; equal and automatic attack slicing to eight pads with shared audio, editable frame boundaries and Undo (format 33); Session audio sliced to pads; equal and attack slicing of a Channel Rack sample into channels (format 37) or onto the keys of one channel (key zones, format 38); multisamples from several files on one channel's keys, by the note in each file's name (format 39); a key zone editor (each zone's keys, root and frames, or remove it, one Undo step each, overlaps and ranges past the file refused; frames no format change, Windows listening pending); Quick Sample shares decoded audio from Session clips and Song audio sources with a new Channel Rack sampler in one Undo step; granular playback of a sample channel: windowed grains from a chosen position while a note is held, with grain length, density and spray (format 42, Windows listening pending); Resettable grain controls with full menu endpoints; Granular playback presets in the Channel Rack; Quick granular sampling from Session clips and Song audio sources; Additive resynthesis of a sample channel: the pitch and first 32 harmonics measured at a chosen position, played as sine waves at any note while it is held (format 46, Windows listening pending); Clear stored Channel Rack resynthesis measurements; Set custom density and spray for granular playback; Set a custom length for granular playback; Set a custom position for granular playback; Measure sample resynthesis at a custom position; Keep granular windows inside the sample; Audition grains at the measured resynthesis position; Resynthesize from the current granular position; Quick multisample: two or more selected Song audio clips become one multisample on a new Channel Rack channel's keys, sharing their decoded audio, in one Undo step (no format change, Windows listening pending); Quick resynthesis from Session clips and Song audio: a new Channel Rack channel shares the clip's decoded audio, with its pitch measured and resynthesis on, in one Undo step (no format change, Windows listening pending); Quick slice at attacks: a Session clip or Song audio source becomes a Channel Rack sampler sliced into a channel per detected attack (no format change, Windows listening pending); Quick slice: a Session audio clip or Song audio source goes to the Channel Rack as a sampler plus 4, 8 or 16 equal slice channels sharing its decoded audio, in one Undo step (no format change, Windows listening pending); Session multisample: a scene's or a track's decoded audio clips become one multisample on a new Channel Rack channel's keys, sharing their audio, in one Undo step (no format change, Windows listening pending) | Windows listening pending |
| T2-02 | Instrument and effect racks with macros; remaining stock effects | RACK-01, FX-01, FX-02 | Partial: eight-slot FX rack per track and return, fifteen stock effects including stereo chorus, phaser, transient shaper, bit crusher, stereo imager, flanger and de-esser; eight macros per track, bus, return and master rack, each moving mapped plugin parameters across their own ranges (RACK-01 part 1, format 40, Windows listening pending); a Song automation lane per macro, played by moving the mapped parameters (RACK-01 part 2, format 41, Windows listening pending); FX rack presets save a rack's effects and macros to a file and load them in place of another rack's in one Undo step (no format change, Windows check pending); layer channels in the Channel Rack, whose notes play up to eight other channels together (instrument racks part 1, format 43, Windows listening pending); instrument layers on a track: up to three more instrument plugins, each playing the notes in its key range at its own level, mixed with the track's instrument before its FX and lined up for plugin latency (instrument racks part 2, format 44, Windows listening pending; the Plugins panel lists layers with their keys and level and adds, opens, sets and removes them; each layer has up to four FX of its own that only it plays through, lined up for latency with the rest of the instrument (instrument racks part 3, format 44); the FX-01 and FX-02 effects are all implemented in code); Instrument rack presets: a track's whole rack (instrument, layers with keys, velocities, transpose, level and FX, effects and macros) saved to a file and loaded in place of another track's rack in one Undo step (no format change, Windows check pending); each instrument layer can also be transposed by -24 to +24 semitones, for example a pad an octave above the instrument (format 45, Windows listening pending); each instrument layer also has a velocity range, so layers can split a track by how hard it is played (format 45, Windows listening pending); Macro variations: a rack keeps up to eight named snapshots of its eight macro values and recalls one as one Undo step; Randomize moves the mapped macros (format 48, Windows listening pending); FX-03 stock Utility, Auto Pan and Overdrive plus PWM and unison synth modes (no format change, Windows listening pending); remaining stock effects FX-04: Alien Ring Modulator, Soft Clipper and Vinyl (no format change, Windows listening pending); remaining stock effects FX-05: Alien Auto Filter with free-running LFO on cutoff (no format change, Windows listening pending); every track, bus, return and master rack now takes up to 32 FX instead of 8 (PARITY-25; format 103: FX 9 to 32 are bound and reported as slots 23 to 46 after the layers' own FX, so the slot numbers older projects, automation lanes and macro targets use do not change; an older build refuses a project that has more than eight FX in a rack; the host Dry/Wet mix per slot was already saved with each effect (`hostWet`) and with rack presets; Windows listening and CPU checks with a long chain pending); Rack macros: the envelope follower's level can be bent by a response curve and cut by a threshold before it moves the macro, so quiet signals open a macro early (or late) and noise below the threshold is ignored (PARITY-34 part 3, format 107); command and script only, no listening yet; Rack macros: each macro can follow the level of a Session track (an envelope follower with attack, release, depth that can run the other way, and sensitivity) so every parameter the macro moves follows how loud that track is; it adds to the knob and to the macro's LFO (PARITY-34 part 2, format 105); no Windows listening yet; Rack macros: each macro can carry an LFO (sine, triangle, saw, square or random; free-running in Hz or synced to the tempo; depth and phase) that moves it around the knob while the audio runs, so every parameter the macro moves follows (PARITY-34 part 1, format 104); no Windows listening yet; Rename saved rack macro variations in place with Undo and Redo; Release CI compiles one project at a time to avoid overlapping compiler memory use; Update stored rack macro variations in place; the envelope follower on a rack macro has on-screen Response curve and Threshold choices in the macro's menu (PARITY-34 part 4; five curves from Square to Square root and thresholds Off, 5, 10, 25 and 50 % of full level), each one Undo step through SetMacroFollower, no format change; RackMacroCommandTests check the choices are valid and that the command takes each one; not tried by hand, Windows listening pending; Alien Beat Repeat stock effect (tempo-synced grid interval, gate, variation, mix; no format bump); StockDspTests and StockEffectsTests cover it; Windows listening pending. Grain Delay and SF2 remain deferred.; Alien Cabinet/Amp stock effect (drive into speaker-cabinet filter bank; character/cab/tone/mix/output; no format bump); StockDspTests and StockEffectsTests cover it; Windows listening pending. Beat Repeat, Grain Delay and SF2 remain deferred.; Alien Grain Delay stock effect (grain size, pitch with per-grain scatter, density, mix; catalog after Beat Repeat; no format bump); StockDspTests and StockEffectsTests cover it; Windows listening pending. SF2 remains deferred. | Windows listening pending |
| T2-03 | Mixing and mastering environment | FINISH-02 | Partial: stock EQ, compressor, limiter, saturator, filter, reverb, delay; Song export loudness report; **Add mastering chain** on Master FX appends a gentle, editable EQ, compressor and limiter preset as one Undo step (#298, no format change, Windows listening pending); **Analyse and master** renders the Song without Master FX, measures integrated loudness, true peak and a four-band tonal balance, and adds the same chain with small bounded EQ moves toward a broad reference and limiter gain toward -14 LUFS (FINISH-02, no format change, Windows listening pending); a target chooser beside it picks the loudness and balance: streaming -14, pop and electronic -9, hip-hop -10, rock -11, acoustic -18 or speech -16 LUFS, each a broad tilt rather than a measured genre curve (kept for the session, no format change, Windows listening pending); a reference track on Master FX: a WAV or MP3 measured for integrated loudness, matched to the chosen target (or played as it is) and heard in place of the mix with Hear reference, at the same Song position while the transport plays (kept for the session, no format change, Windows listening pending); Compare without Master FX at matched loudness: one toggle on Master FX plays the mix before the chain, turned to the loudness after it, so the chain's sound is judged rather than its level (kept for the session, no format change, Windows listening pending); a live loudness meter on Master FX showing the Master output's momentary, short-term and integrated LUFS (BS.1770 at any device rate) with Reset (no format change, Windows listening pending); a Master spectrum on Master FX: 1/6-octave bands from 20 Hz to 20 kHz of what the Master output plays (the mix or the reference), from an FFT on the interface thread (no format change, Windows check pending); Match the reference track as a mastering target: Analyse and master leans the EQ toward the loaded reference's own four-band balance and the limiter toward its loudness (no format change, Windows listening pending); Gentle, Transparent and Punch presets for Add mastering chain on Master FX; the reference can be matched to the mix's loudness as the Master meter measured it (the default), to the mastering target, or played as it is; the meter pauses while the reference is heard (no format change, Windows listening pending); the Master spectrum also draws the mix's running average and the reference's average spectrum at its playback level, to compare tonal balance (no format change, Windows check pending); a stereo row on Master FX showing correlation, width and balance of the Master output, flagging a mix that cancels in mono (no format change, Windows check pending); Limiter true peak: the stock Alien Limiter has a True peak switch that holds the ceiling between samples too, measured with the same BS.1770-5 Annex 2 filter as the export's true-peak report, with no added latency and no format change (off for projects saved before it); Add mastering chain and Analyse and master turn it on, so a chain set to -1 reads -1 dBTP (Windows listening pending); Reset the Master spectrum mix average independently; Read Master spectrum frequency and levels on hover; Optional peak hold on the Master spectrum for brief peaks in each frequency band; Master spectrum hover compares mix and reference average levels at the selected band; Toggle the live Master spectrum trace during average comparison | Windows listening pending |
| T2-04 | Chord and arrangement system: chord track, project-wide scale, arrangement sections (Milestone H foundation) | CHORD-01, MIDI-06 | Partial: chord builder and scales inside the Piano Roll; Song sections and chord track; a section moves with its clips to the playhead (#309, no format change, Windows check pending); a section is copied with its clips to the playhead (`CopySongSection`, no format change, Windows check pending); two sections swap places with their clips (`SwapSongSections`, no format change, Windows check pending); a Song MIDI clip's notes fit to the chord track (no format change, Windows check pending); a chord or section's MIDI can be an arpeggio or a bass line (no format change, Windows listening pending); Export named Song sections as WAV; octave bass MIDI generation from Song chords and sections; Navigate to named Song sections from the arrangement; Keyboard navigation between Song section starts; Select clips that overlap a Song section; Up-down MIDI arpeggios from Song chords and sections; Song view: Ctrl+Alt+wheel over a track row resizes only that track (28 to 120 px); Ctrl+Shift+wheel and the Height button still size every row alike (PARITY-32 part 2, view setting not saved with the project); no Windows visual check yet; Create a Song chord from selected clips; Keyboard navigation between Song chord starts; Navigate to Song chords from the Chords menu; Copy a Song chord to the playhead; Fit an existing Song chord to selected clips; Fit a Song section to selected clips; Join touching Song chords with matching harmony; Join adjacent Song sections; Loop a Song chord from the Chords menu; Done in code: Move/Swap Song chords; section move/copy/swap carry wholly-contained chords (no format change, Windows checks pending); Create Song sections from selected clips; Loop named sections from the Song Sections menu; Export track and return stems for named Song sections; Select Song clips that overlap a chord; Split Song sections at the play position; Split a Song chord at the play position; Transpose chords contained in a Song section; Frame Song sections and chords from the header menus; Zoom to a Song chord from its context menu; Frame Song sections in the timeline; six more Song chord qualities for chord detection and the chord track (format 126, Windows listening pending); Finished in code: project key and scale, Song chord track and arrangement sections (formats 34 to 36, plus later commands with no format change). Global Song row height is PARITY-32. Windows listening and DPI checks are separate. | Windows check pending |
| T2-05 | Live performance: follow actions, scene capture, record performance to the Song, controller mapping, crossfader, live looping (Milestone F) | LIVE-05, LIVE-02 | Partial: clip and scene launch on the beat or bar, MIDI CC mapping, a Session mixer crossfader with Off/A/B track assignments (assignments and position last for the open project session), and capture of playing Session clips into a new scene in one Undo step; Linked capture of playing Session clips; Record performance to the Song: Record to Song in Session notes what each track plays and, when stopped, places each stretch as a Song clip of its Session cell after what the Song holds, in one Undo step (no format change, Windows live checks pending); Reveal captured scenes in Session; Scene follow actions: after 1 to 64 bars a scene launches the next, previous, first, last or any other scene, or stops every clip, starting exactly on the bar (format 47, Windows live checks pending); Song automation editor: a Pencil toggle draws freehand; a drag across the lane becomes points on the Song grid, replacing that stretch of the lane, in one Undo step (PARITY-33 part 2, no format change); no Windows check yet; Select any supported Session follow-action duration; Clip follow actions: after 1 to 64 bars a Session clip launches the next, previous, first, last or any other clip on its track, or stops the track, starting on the launch boundary (format 50, Windows live checks pending); Copy a Session scene follow action and duration from the previous scene; MIDI Learn can map a CC to the Session crossfader (no format change, Windows live checks pending); Session crossfader assignments and position saved with the project (format 101, Windows live checks pending); Disable configured Session scene and clip follow actions directly from their menus; Probabilistic A/B scene follow actions (format 102): a scene's follow action menu adds an Otherwise second action and a 0-100% chance of the first action (plus Play this scene again), saved with the scene and run on the bar boundary (CommandEngineTests and SessionViewTests pass; Windows live checks pending); External sync core, MIDI Clock input/output and Ableton Link follow are implemented with bounded callback messaging; automated timing tests pass, physical MIDI hardware and peer-to-peer Link checks remain pending.; Show the configured Session follow action and duration together; More follow-action durations for Session clips and scenes; Live looping: a loop record length (1 to 16 bars) ends a Session MIDI take by itself and the clip plays on; into an empty clip the clip takes that length, as one Undo step with the notes (kept for the session, no format change, Windows live checks pending); Live looping part 1: a Session audio clip can loop (Loop audio in its menu, SetClipAudioLoop, one Undo step) instead of playing once; saved with the clip (format 49, Windows listening pending); Live looping part 3: Overdub one pass of the track's input on a playing Session audio loop adds the input to the loop from the next launch boundary without stopping or restarting it, heard from the next pass, and the layered loop replaces the cell's audio as one Undo step (no format change, Windows live checks pending); Live looping part 4: Overdub the track's input until stopped layers pass after pass on a playing Session audio loop, and Stop overdubbing keeps every layer (the last pass perhaps in part) as one Undo step (no format change, Windows live checks pending); Live looping part 2: Record audio loop here (1 to 16 bars) on an empty Session cell records the track's audio input from the next launch boundary, plays it on as a loop without a gap, and saves it in the cell, looping, as one Undo step (no format change beyond part 1, Windows live checks pending); Select a Session scene without launching it | Hardware live checks pending |

Milestone F (Perform) starts only after the shared clip model (T1-03) is stable.

### Tier 3: what could make Alien Studio better than competitors (not scheduled)

- **Source conversion pipeline (CONV-01 to CONV-03):** audio -> stems -> MIDI, chords and
  groove -> sampler or instrument -> editable pattern. Stem separation alone no longer
  differentiates (Ableton Live 12 has it); the pipeline does. CONV-02 turnkey plan (PARITY-35):
  download MIT-licensed HT-Demucs ONNX on first use, then separate a clip into tracks;
  see [STEM_SEPARATION_PLAN.md](STEM_SEPARATION_PLAN.md).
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
| REQ-01 | MIDI take lanes and comping for loop and repeat recording | High | Strong: Bitwish 240; Built: with one armed track that has a plugin instrument, Record in the Song view records notes onto the timeline; each loop pass is a take in the take lanes and can be comped (project format 117). Notes only: no controllers, pitch bend, MPE or punch, and one track at a time. Tracks playing the built-in sounds still record audio when armed. Tested with simulated key presses, not a real MIDI keyboard. | Audio take lanes (REC-02); MIDI recording (MIDI-02) |
| REQ-02 | Host third-party MIDI effect plugins ahead of an instrument | High | Strong: Studio Pro 287; Built: a track can hold one third-party MIDI effect plugin (Devices, "Use as MIDI effect") that runs over the track's MIDI before its plugin instrument and layers (project format 116). In-process only, its parameters cannot be automated, and built-in sounds are not affected. Tested with a fake transposing plugin only; no real third-party MIDI effect has been tried. | MIDI FX rack (PARITY-09); plugin host |
| REQ-03 | Split a stereo clip or recording into two mono tracks | High | Strong: Studio Pro 289; Built: a Song clip's menu splits a stereo audio clip into two mono tracks panned hard left and right, and mutes the original. Effects and automation are not copied. Sound unverified by ear. | Audio clip actions |
| REQ-04 | Dim solo: non-soloed tracks stay audible at a set lower level | High | Strong: Studio Pro 270; The Master strip offers Solo: mute, -12, -18 or -24 dB, so tracks a solo leaves out can stay audible at a lower level. It is a monitoring choice for the running app: not saved, and exports are not affected. Listening check pending. | Mixer solo and Cue/PFL (PARITY-26) |
| REQ-05 | Open a project with plugins switched off, and switch off a failing one | High | Medium: Cubase 73, Logic poll 40; File > Open project with plugins off... leaves every third-party plugin unloaded and keeps its saved state; File > Load switched-off plugins loads them. Stock plugins load as usual. An export made while they are off does not include them. | Plugin blocklist; sandbox (PARITY-38) |
| REQ-06 | Show several controller lanes at once in the piano roll | Medium | Medium: Logic poll 70; Built: the Piano Roll shows up to four controller lanes at once (Lane below the notes > Add lane). The choice is not saved in the project. Appearance unverified by eye. | CC lanes (PARITY-06) |
| REQ-07 | Link plugin parameters across grouped tracks | Medium | Strong: Studio Pro 209; Built: a track folder can link plugin parameters; turning one by hand sets the same parameter on the same plugin in the same rack position on the folder's other tracks (project format 115). Automation, controller mappings, bypass and presets are not linked. Unverified with real third-party plugins. | Track folders, VCAs |
| REQ-08 | Import chosen tracks, buses and racks from another project | Medium | Strong: Studio Pro 196, Logic poll 33; Built: File > Import tracks from project... adds chosen tracks of another project in one Undo step: name, colour, mixer strip, Session clips, Song clips at the same positions, drum pads, instrument and effect racks, and their group buses while a bus is free. Not included: Channel Rack patterns, returns (sends are set to zero), VCAs, automation, track folders and sidechain inputs; frozen tracks must be unfrozen first. Tested on saved projects without third-party plugins. | Project loading; rack presets |
| REQ-09 | Measure and remove audio dropouts while adding or changing tracks and plugins during playback | Medium | Medium: Cubase 122; Partial: adding or changing a plugin used to stop audio while every plugin in the project was loaded again; only the racks that changed are now reloaded. Audio still pauses while the changed rack loads, and Channel Rack instruments are still all reloaded. Tested with stock effects; no measurement on a real audio device or with third-party plugins. | Engine snapshot publication; verify first |
| REQ-10 | Expression and articulation maps | Medium | Medium: Cubase 118; Partial: each track has a list of named key switches (piano roll menu, Articulation); a note stores one, and playback, plug-in instruments, MIDI output and MIDI file export send the key switch before the first note that needs it. Built-in instruments ignore it. A note set to None sends nothing, and changing a key in the list leaves notes already set on the old key. No vendor map import. Not tested with a real sample library or hardware. | Piano roll, MIDI output |
| REQ-11 | Time-stretch mode for sampler channels and drum pads | Medium | Medium: Bitwish 107; Partial: a drum pad can keep its length when tuned and be stretched to 50-200% of its length (pad sound menu), live and in exports. The copy is rendered the first time on the message thread, so a long sample pauses the window briefly. Samples that stream from disk play unchanged. Each different setting tried stays in audio memory until the project is closed. Drum pads only. Not checked by ear. | Warp engine (PARITY-16) |
| REQ-12 | Colour tracks automatically from their names | Low | Medium: forum poll 53/95; Partial: track menu "Colour tracks by name" (kick, snare, hat, drum, bass, vocal, guitar, keys, synth, pad, fx and common spellings; one Undo step), and an option, off by default, to colour a track when renaming it while it still has the colour its position gave it. Whole English words only; the keyword table is not editable. Session track menu only. | Manual track colours |
| REQ-13 | Notes attached to a track or a Song position | Low | Medium: forum poll 40/95; Partial: notes on a track (Session track menu and Song view track header menu) and on a Song marker ("Note..." in the marker menu; a dot and a tooltip show it), up to 2000 characters, saved with the project (format 121). A bare Song position is noted by adding a marker first. No list of all notes, and none on returns, buses or clips. | Song markers |
| REQ-14 | Option so the mouse wheel does not move faders and knobs | Low | Medium: Cubase 75; Partial: "Mouse wheel moves faders and knobs" in the Appearance window, on by default. Off, sliders and the Session, Channel Rack and EQ/filter wheel controls ignore the wheel; lists, the piano roll, the Song view and waveforms still scroll and zoom. | Mixer controls |
| REQ-15 | Tabbed plugin editor window | Low | Medium: Cubase 51; Partial: an option in the Appearance window, off by default, opens plugin editors as tabs of one window, sized to the editor in front, with a "Close tab" button. The tabbed window cannot be resized by hand. Sandboxed plugins keep their own windows. Tested with stand-in plugins only, not with real VST3 editors. Also fixes editors under the MIDI Learn bar not being destroyed when their window closed. | Plugin editor windows |
| REQ-16 | Rename a plugin instance in a rack | Low | Weak: Cubase 37; Partial: "Rename..." in the plugin panel gives one plugin in a rack a name of the user's own (up to 64 characters), saved with the project (format 122), one Undo step, shown in the rack, undo labels and fault reports. Renaming does not reload the plugin. Instrument layers and pad inserts cannot be renamed yet. | FX racks |
| REQ-17 | CPU load and latency shown per track | Low | Weak: Logic poll 37; Partial: each Mixer track strip shows "CPU 3%  12 ms" once the track has a plugin: the smoothed share of an audio block its instrument and FX take, and the delay they add. The audio thread reads the clock twice per track and stores one number. Buses, returns, the master and pad inserts have no readout yet. | Latency reporting |
| REQ-18 | Quantize audio to the grid from detected transients | Low | Weak: Bitwish thread; Partial: a warped audio clip's menu has "Quantize audio to grid (from transients)": it finds the clip's transients and snaps their warp markers onto the grid in one Undo step, leaving the clip's ends in place. Source file untouched. How it sounds on real loops, and quantizing only a selected range, are not done. | Warp markers |
| REQ-19 | Step recording of notes from a keyboard | Low | Weak: Bitwish thread; Step recording in the Piano Roll (Edit > Step recording): each key or chord played on a MIDI input or the on-screen or typing keyboard is written at the cursor, one snap long, and the cursor moves on; Right arrow adds a rest, Left arrow steps back. Check with a real controller pending. | Piano roll, Channel Rack |

## Owner requests (added 2026-12-18, not scheduled)

Asked for directly while using Alien Studio. Plan: [SAMPLE_CLEANUP_AND_PLUG_STUDIO_PLAN.md](SAMPLE_CLEANUP_AND_PLUG_STUDIO_PLAN.md). Not scheduled ahead of Tier 1. MP3 import already works; cleanup and a homemade plugin studio do not.

| ID | Request | Priority | Evidence | Builds on |
| --- | --- | --- | --- | --- |
| REQ-20 | Import an MP3 or other sample and clean it up, with an optional AI cleanup filter | Medium | Owner request 2026-12-18 | Audio import; stock EQ, gate, de-esser; PARITY-39 for a later spectral editor |
| REQ-21 | Plug Studio: a graphical window to build a personal effect from stock tools and reuse it like a plugin | Medium | Owner request 2026-12-18 | FX rack presets; rack macros; plugin browser; detachable editors |

## Wish-list requests (added 2026-12-20, not scheduled)

Public wishes for other DAWs, quoted by the owner on 2026-12-20, ranked by effort in [STEM_SEPARATION_PLAN.md](STEM_SEPARATION_PLAN.md) (feasibility table). Not scheduled ahead of Tier 1. The stem separation request is PARITY-35 (see CONV-02), not a REQ row. First wave: REQ-22, REQ-23, PARITY-35.

| ID | Request | Priority | Evidence | Builds on |
| --- | --- | --- | --- | --- |
| REQ-22 | CPU load shown per plugin, sorted by cost | Medium | Owner-quoted forum reports 2026-12-20; no counts. Built: click a Mixer track's CPU readout to list its plugins, dearest first (smoothed share per plugin; instruments, layers, FX, MIDI effect). Track strips only: returns, buses and the master are measured but have no list yet. Tested with stand-in plugins; not checked with real plugins or by eye. | REQ-17 per-track CPU |
| REQ-23 | Hover a control and move a hardware knob to map it, with no MIDI-learn step | Medium | Owner-quoted forum reports 2026-12-20; no counts. Built: the Mixer's Map MIDI button turns on hover-to-map; point at a track's volume, pan, mute or solo and move a knob, fader or pad (a fader takes a CC only, a button a CC or a note). Each link is one Undo step and the mode stays on for the next. Mixer track controls only: plug-in windows keep their Learn bar, and the Session view, rack macros and sends are not hoverable yet. Logic tested; not tried with real hardware or checked by eye. | MIDI Learn bar; PluginMidiLearn; MidiControllerMappings; HoverMidiMap |
| REQ-24 | Custom session folder layout and file-naming wildcards per template | Low | Owner-quoted forum reports 2026-12-20; no counts. | Portable projects; export settings |
| REQ-25 | Cached audio preview of a closed project, heard before heavy plugins load | Low | Owner-quoted forum reports 2026-12-20; no counts. A browser preview is not possible from a desktop app: plan is a preview file saved beside the project, played from the Open dialog. | Song export (WavExport) |
| REQ-26 | Branching, searchable undo history with named snapshots | Medium | Owner-quoted forum reports 2026-12-20; no counts. | DocumentHistory (linear, 200 steps, shared-content snapshots) |
| REQ-27 | Post-fader insert slots and Control Room monitor routing | Low | Owner-quoted forum reports 2026-12-20; no counts. | Mixer routing (T1-05); cue/PFL (PARITY-26) |
| REQ-28 | FL-style piano roll entry: single-click notes, right-click delete, polyphonic slides | Low | Owner-quoted forum reports 2026-12-20; no counts. Slides need a note-model change. | Piano Roll |
| REQ-29 | Attach LFOs, envelopes and audio-rate modulators to any plugin parameter | Low | Owner-quoted forum reports 2026-12-20; no counts. | PARITY-34 (rack macro modulation) |
| REQ-30 | Open and save projects in the open DAWproject interchange format | Low | Owner-quoted forum reports 2026-12-20; no counts. AAF/OMF are not planned: reported unreliable for tempo, routing and automation. | Project loading; Command Engine |
| REQ-31 | Record plugin versions in the project and warn on mismatch | Low | Owner-quoted forum reports 2026-12-20; no counts. Installing or sandboxing old versions depends on vendors and is out of scope. | Plugin library; blocklist |
| REQ-32 | Real-time online co-editing of one session | Low | Owner-quoted forum reports 2026-12-20; no counts. Tier 4 research only. | PARITY-42; CLOUD-01 |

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

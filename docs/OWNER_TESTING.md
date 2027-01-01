# Owner testing

The code for these is in. Each needs hands, ears or hardware that only the owner has. Compiled 2026-12-21;
none of it has been tried by hand. Record results in `WINDOWS_AUDIO_CHECKLIST.md`.

| Kind | What to try |
| --- | --- |
| Test build | Shell clean-up, `build-test/shell-declutter`: Sync, Tap and -/+ sit under the transport display, the position readout keeps its last digit at about 1300 px wide, and the bar is 6 px shorter. |
| Hardware: MIDI and sync | A real synth or drum machine on a track's MIDI output (WS-1). An Ableton Link peer, an MTC/SMPTE source, a MIDI clock device and a real OSC app (WS-2, PARITY-19). A Mackie, HUI, FLkey or Launchpad surface; Push is unconfirmed (WS-3, PARITY-21). Physical MIDI controllers, multi-port input and take capture (T1-02). An MPE controller (INST-09, MIDI-08). Hardware MIDI 2.0 (T1-09). |
| Hardware: audio and screens | An ASIO interface, a second machine and hands-on use of a 32-track grid (T1-04). Multi-monitor and DPI changes, and the Windows visual check (T1-11, PARITY-32). |
| Real plug-ins | Commercial VST3 and real CLAP plug-ins, including scan failures and editors (PLUG-01, T1-09, T1-10, MIX-02, MIX-04). |
| Listening: core | Tempo map (T1-01), mixer routing and sends (T1-05), Piano Roll (T1-06), loop-pass recording, take lanes and clip envelopes (T1-07), audio editing, warp, Live Stretch and Live Re-Pitch (T1-08, PARITY-16), Song sections and chord fit (T2-04), follow actions and Record to Song (T2-05). |
| Listening: sound design | Quick sample, slice, granular and additive resynthesis (T2-01). Macros, FX rack presets, instrument layers and variations, the FX-03 to FX-05 effects, Beat Repeat, Cabinet/Amp, Grain Delay, and the CPU of a 32-effect chain (T2-02, PARITY-34). FM, additive and wavetable presets (INST-03, INST-04). |
| Listening: mastering | Add mastering chain, Analyse and master, the loudness targets, a reference track with matched-loudness compare, the loudness meter, Master spectrum, stereo row and true-peak limiter (T2-03). |
| Listening and trying: newer tools | Tempo ramps (PARITY-24), groove extraction from audio (PARITY-29), automation Pencil, Flip, Reverse and Tilt (PARITY-33), audio to MIDI on real recordings (CONV-01), chord detection (CONV-03), Clean sample (REQ-20) and Plug Studio (REQ-21). |
| Needs outside software | Stem separation with a real ONNX model (CONV-02, PARITY-35). MP3 and M4A export with FFmpeg (PARITY-36). |
| Try once by hand | REQ-01, 02, 03, 05, 07, 08, 09, 10, 11, 12, 14, 15, 16, 17, 18, 19. |
| Mixer and racks | Sends, returns, a multi-output instrument's Outputs... and sidechain keys with real plug-ins (MIX-02, MIX-04). Routing view edits match the mixer strips (MIX-06). Dim solo (REQ-04). Load a .sf2 on a Channel Rack channel and pick a preset (T2-02). |
| Synths and pitch | Imported and drawn wavetables, FM and additive sliders, struck material and string settings, preset favourites (INST-03, 04, 05, 08). Second-layer settings with an MPE controller (INST-09). Note pitch editing in an audio clip and chord detection from audio (PITCH-01, CONV-03). |
| Session and recording | Scene capture, Record to Song, crossfader, and live looping and overdub with a real interface (LIVE-05). Session clip envelopes and linked automation stamps (T1-07). Undo and redo after script and menu commands (CMD-01). |
| Editing and projects | Several controller lanes (REQ-06), line and step drawing (PARITY-06), CC envelope controller picker (PARITY-18), track and marker notes (REQ-13), right-drag erase and polyphonic slides (REQ-28), Ctrl-drag tempo ramp (PARITY-24). |
| Tools and windows | Plug Studio build, edit a block, save and insert (REQ-21). Insert a device with macros as one slot: open the slot's window and turn a knob, listen with the slot on and off, Undo, save and reopen the project; compare with Insert blocks (REQ-21). Hover a mixer control and move a hardware knob (REQ-23). File naming patterns with a real recording (REQ-24). Save preview and play it from Open (REQ-25). Undo history search and snapshots (REQ-26). |
| Mastering and stems | Run Analyse and master twice, reopen the project to check settings, export with a loudness target (T2-03). Separate a selected range and replace the original with stems, using a real model (CONV-02, PARITY-35). |
| Parity backlog | Import, preview, drag in and relink FLAC, AIFF, OGG, M4A and REX1 files (PARITY-03). Capture, save and send a SysEx dump with a hardware synth (PARITY-41). Track playlists, versions and folders by eye (PARITY-32). Parallel effect chains by ear (PARITY-37). |
| Live warp | Live Slices on drum loops and Live Cycles, slower and faster than the clip's own tempo, and while turning the tempo (WARP-04). |
| Video, interchange and assistant | Camera and phone files, the video preview window and picture/sound sync (PARITY-43). Exchange a DAWproject file with another DAW (REQ-30). The chord features by ear and one live request to an online provider (INTEL-01). Rescan plug-ins in the app and note any that still do not load (PLUG-01): the BandLab shell should finish scanning after more than a minute, Groove Agent SE and HALion Sonic should load and play, and DrumReplacer should say which library it needs. |
| The standing pass | QA-03, the Windows hardware verification pass across Tier 1, is the ongoing workstream these feed into. |

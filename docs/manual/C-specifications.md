# Specifications

This appendix lists the capacities and technical limits of Alien Studio.

## Project capacity

| Item | Limit |
| --- | --- |
| Session tracks | 512 (a limit on what a project holds, not on what plays in real time) |
| Session scenes | 128 |
| MIDI notes per clip | 4,096 |
| Return tracks | 8 (a new project starts with 4) |
| Group buses | 8 |
| VCAs | 8 |
| Channel Rack channels | 64 |
| Steps per Channel Rack pattern | 128 |
| Drum Sampler pads per track | 128, one per MIDI note |
| Pad Bank pads | 4, 8, 12 or 16 |
| Visible controller lanes in the Piano Roll | 4 |
| Track and marker notes | 2,000 characters |
| Undo history | 200 states, including branches |
| Parallel chains per rack | 4 |
| Macros per rack | 8 |
| Track delay | -500 to +500 ms |

## Audio

| Item | Specification |
| --- | --- |
| Plugin formats | VST3 (including ARA 2) and CLAP, 64-bit (x64) |
| SoundFonts | `.sf2`, in the Channel Rack |
| Export formats | WAV, FLAC, AIFF; optional Ogg Vorbis, MP3 (128 to 320 kbps, or variable) and M4A/AAC (256 kbps stereo, 128 kbps mono) copies |
| Export bit depths | 16-bit, 24-bit, 32-bit floating point |
| Export sample rates | 44.1, 48, 88.2 and 96 kHz |
| Recording | Streams to disk as WAV |
| Drum pad sample stretch | 50% to 200% |
| Solo dim levels | Mute, -12, -18, -24 dB |

## MIDI and synchronisation

| Item | Specification |
| --- | --- |
| MIDI 1.0 | Notes, controllers, pressure, program change, pitch bend, MPE, SysEx (librarian) |
| MIDI 2.0 | Not available in this version; use the device's MIDI 1.0 port if it has one |
| Control surfaces | Mackie Control (MCU), HUI, Launchpad X, Ableton Push 2 (clips and scenes); dedicated profiles for Akai MPK mini, MPK mini Plus, MPK mini IV and MPD218, and Novation FLkey 2 Mini |
| Synchronisation | Ableton Link, MIDI clock, MIDI Time Code (sent at 30 fps, non-drop), OSC |
| MIDI file exchange | Standard MIDI File (.mid), MusicXML |
| Video reference | MP4, MOV and M4V; exports MP4 with AAC audio |
| Timecode display | 23.976, 24, 25, 29.97, 29.97 drop, 30 and 60 fps |
| Project exchange | Imports and exports Ableton Live (.als), FL Studio (.flp) and DAWproject |

## Feature status in this edition

Alien Studio is developed in the open and changes often. Every feature in this manual is included in the edition described in Chapter 1 and is covered by automated tests. Some recently added features have not yet been tested by hand with all hardware:

- The hardware profiles for the Akai MPD218 and the Novation FLkey 2 Mini have been tested with automated MIDI tests, not with every physical unit.
- The Ableton Push 2 profile has not been tried on Push hardware.
- Ableton Link, MIDI clock, MIDI Time Code and OSC have been tested with test fixtures. Test them with your own devices and peer applications before a performance.
- Of the MDA plugin suite, DX10 and Delay have passed the Windows compatibility check. The other plugins in the suite have not yet been checked individually.
- Live Stretch, the plugin library, separate-process plugin hosting, synth sound editors, Session envelopes and note-pitch editing, and track grooves have been tested with automated tests. They have not all been listened to or tried on real recordings, hardware or plugin collections.
- The Drum Bus, Echo, Frequency Shifter, Looper and Vocoder effects, parallel chains, the macro modulation sources, the synth filter, modulation and effect settings, and note timing editing have passed automated tests but have not been checked by ear.
- CLAP hosting has been tested with test plugins, not with a range of commercial plugins. CLAP plugins that have no editor window of their own show no editor.
- Project import has been tested with a small number of files. Ableton Live import has not been tested with a set saved by Live, and DAWproject files have not been exchanged with other programs.
- ARA hosting has been tested with the ARA test plugin, not with a commercial one such as a pitch editor. Turning a plugin's notes into a MIDI track has been tested with automated tests only.
- Video playback and video export have not yet been run on a Windows computer. Check an exported file from start to end before you deliver it.
- The audio clip editor, its spectrogram edits, operator FM sounds, and the mute, bypass and Channel Rack automation lanes have passed automated tests but have not been checked by ear.
- The chord assistant's own ideas have passed automated tests but have not been judged by ear. Its online part has not yet been used with a live request to either provider.
- The parts that session players write have passed automated tests but have not been judged by ear.
- The chord pads, chord voicings and the newer chord qualities, **Follow the chord track**, backings made from an audio loop, the genre templates, the drum kits, the factory presets and **Live Stretch: Complex**, **Live Slices** and **Live Cycles** have passed automated tests but have not been judged by ear. The step grid of the Piano Roll has not been tried by hand.
- Alien Denoise, formant moves in note-pitch editing, the audio-rate LFO, the Walking bass style and its fills, and the Alien Echo's start on its settings have passed automated tests but have not been checked by ear.
- The backup folder has not been tried with a synced folder, a network share or a USB drive. The Merge window has not been tried on real projects from two computers.
- Plugin version warnings have not been checked with real plugins. Switching to a second pair of speakers has not been tried on an interface with four outputs.
- Crossfades between clips that an ARA plugin renders have been tested with the ARA test plugin only.
- The DJ module has not been checked by ear, with a headphone cue output on a real interface, or with a physical controller. Its installer has not been tried on a clean computer.
- A project can hold 512 tracks, but a computer cannot necessarily play that many. Offline measurements on the development computer, with a 256-sample buffer, fitted about 64 to 100 playing MIDI tracks in real time, and 512 tracks did not fit even with no clips. The audio engine uses one processor core. Some automated checks use a build limited to 32 tracks.
- Separate-process hosting of instruments has not been run with a wide range of real instruments.
- Stem separation downloads its model on first use, and is in the 64-bit Windows version only. Its sound quality has not been judged by ear.

If you find a problem with any feature, please report it as described in Section B.5.

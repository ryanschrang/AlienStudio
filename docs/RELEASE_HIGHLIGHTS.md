# What's new in Alien Studio
## Start here
![Steps workspace — an easy first pattern.](manual/screenshots/steps.png)
Alien Studio is an original Windows DAW built around production, arrangement and performance. This edition is tied to merged main commit 5ffeb3fe on December 18, 2026. Its comparison baseline is the previous feature summary introduced in commit 5ee033b2 on October 19, 2026.

Launch the app, open Audio settings (Ctrl+,), select a suitable output, then click Steps or Rack and press Play. Use MIDI to enable your controller. Save with Ctrl+S; use Save portable when transferring media and projects. The supported release profile is 32 tracks / 64 scenes.

Use the [repository](https://github.com/ryanschrang/AlienStudio) and the full manual for complete instructions. This booklet groups important additions by workflow. The change register at the end of this booklet lists every merged PR in the comparison range.

## Drum Sampler and pad playback
![Drum Sampler with 128-pad kit support shown in groups of 16.](manual/screenshots/drums.png)
| Earlier behavior | Current addition |
| --- | --- |
| Small drum kit and brief auditions | Expanded 128-note sampler, banked 16-pad display and hold/release repair (#851) |
| Simple fixed samples | Waveform ranges, equal/automatic slicing, velocity layers, choke groups, pad inserts, sends and sample stretch |
| Basic note triggers | Gate plays until release or slice end, with an early-release fade; one-shot plays through |

Open More > Drums, select a track/pad, load a sample and open Pad sound. Enable Gate and set release for hold-to-play behavior. The sample boundary still limits playback. Use MIDI input to select the target track.

## Controllers and MIDI Pad Bank
![Current Pad Bank component preview, with connection shortcuts for the three newer profiles.](manual/screenshots/current-pad-bank.png)
| Hardware | Setup and mapping |
| --- | --- |
| MPK mini IV | USB performance port; Connect Mini IV; channel 10 notes 36–51 (both 8-pad groups) |
| MPD218 (#895) | Connect MPD218; 48 pads, three 16-pad banks and 18 knobs; bank notes 36–83 on channel 10 |
| FLkey 2 Mini (#899) | Connect FLkey; 16 pads; optional Ch 10 notes 84–99 layout, Learn for other configurations; separate HUI DAW port |

Open Devices > MIDI > Pad Bank. Choose 4/8/12/16 pads, Drum samples, Session clips or Synth / instrument. MIDI Learn maps the next struck note. Hardware acceptance remains pending.

## Recording and external hardware
![Audio lab offers direct disk take recording and tempo matching.](manual/screenshots/audio-lab.png)
- Microphone: USB microphone, or XLR microphone through a compatible interface exposed to Windows. Enable the input under Audio settings.
- Electronic drums: use USB MIDI for editable note events or module audio output through an interface for the actual drum sound.
- Audio lab: choose a Session destination, input channel, Record take and a WAV filename. Stop and save the take. Recover takes supports interrupted recordings.
- Track workflow: input channel, arm, monitor mode and recording options. Recent work includes realtime bounce (#840), MIDI takes (#857), playlists (#878), audio quantize (#876) and REX import (#885).

Hardware and latency acceptance depends on the attached interface and driver; test a short take first.

## Mixing and FX device dock
![Current-source FX dock. Two example stock cards show the compact parameter and mix controls.](manual/screenshots/current-fx-dock.png)
Show FX (#896) displays the selected track's effect chain beneath the editor, or Master FX, return and bus racks. Add stock or scanned FX, bypass, move, remove, open the full editor and control dry/wet mix. Stock cards expose two automatable parameters and live values.

New stock effects include cabinet/amp (#870), beat repeat (#879) and grain delay (#882). The envelope follower now has response curves and threshold choices (#903). The Mixer supports return sends, group routing, VCAs and a performance crossfader. Native listening remains pending for new DSP and dock workflows.

## Production and MIDI editing
![Rack step rows and graph editor for channel-specific controls.](manual/screenshots/rack.png)
- #852 adds Piano Roll step recording. Edit > Step recording inserts a note/chord at the cursor; Right adds a rest and Left steps back.
- #844/#845/#846/#854 expand MIDI clip envelopes, controller playback, pressure/program and controller lanes.
- #887/#893 add groove files and audio groove extraction; #884 adds bass-line generation.
- #843 adds fractional scene tempo; #878 adds track playlists; #857 adds MIDI takes/comp workflows.
- #899 and #895 add device-specific profile behavior and note/pressure routing.

Use the manual's Channel Rack, Piano Roll and Session chapters for the full workflows.

## Arrangement, automation and synchronization
![Song arrangement with ruler, tracks, automation and clip placement.](manual/screenshots/song.png)
| Addition | Interaction |
| --- | --- |
| #902 curved tempo ramps | Song ruler > Ramp tempo from the cursor to here > Straight, Ease in/out, S-curve |
| #901 automation transforms | Automation tools > Flip upside down, Reverse, Tilt |
| #892 OSC clock sync | External sync setting for compatible peer workflows |
| #886/#894/#897 MIDI 2.0 UMP | Encoder/backend and output panel; optional compatible Windows MIDI Services endpoints |
| #874 / #859 tracks | Plugin-track CPU/latency readout; import selected tracks from a project |
| #871 / #867 plugin management | Instance renaming and editor tab work |

UMP fixture tests exist; physical MIDI 2.0, controller and peer-sync validation remains pending. Use standard MIDI 1.0 for known compatible hardware.

## Plugins and MDA
The current Windows plugin host scans VST3 effects and instruments with compatibility checks. Open More > Plugins, scan a folder or standard folders, then assign the plugin to an instrument or FX rack. Review blocked plugins in the safety logs.

[Draft PR #907](https://github.com/ryanschrang/AlienStudio/pull/907) adds an optional build of 24 MDA JUCE VST3 plugins (four instruments, twenty effects). Delay and DX10 passed actual Windows quick compatibility tests including audio and state restoration. All 24 processor sources passed syntax checks and package targets generated; the other 22 binaries and editors await runtime testing. This is draft work at the baseline.

The separate [PlugInGuru MDA effects archive](https://github.com/pluginguru/mda-effects) uses legacy VST2 wrappers. Further VST3 ports are future work. See the full manual for the suite list and optional build commands.

## Release status and resources
| Status | Meaning |
| --- | --- |
| Merged | Present in the stated main commit; tests vary by feature |
| Software verified | A focused fixture, build or compatibility test passed |
| Hardware/listening pending | Physical MIDI, interface, driver or musical listening acceptance remains |
| Draft or partial | Feature branch, optional adapter or unfinished integration |

This booklet uses actual core installed-build screenshots and component-rendered previews from main for Pad Bank and FX dock. Controls in earlier screenshots can differ from the current release. The previous feature-summary PDF remains an archive. Use the new full manual, release register and linked repository docs for current setup.

- [Full User Manual PDF](https://github.com/ryanschrang/AlienStudio/blob/main/docs/Alien_Studio_User_Manual.pdf)
- [Full documentation repository](https://github.com/ryanschrang/AlienStudio/tree/main/docs)
- [Feature checklist](https://github.com/ryanschrang/AlienStudio/blob/main/docs/FEATURE_CHECKLIST.md)
- [MIDI Pad Bank](https://github.com/ryanschrang/AlienStudio/blob/main/docs/MIDI_PAD_BANK.md)
- [Windows audio checklist](https://github.com/ryanschrang/AlienStudio/blob/main/docs/WINDOWS_AUDIO_CHECKLIST.md)
- [Plugin compatibility](https://github.com/ryanschrang/AlienStudio/blob/main/docs/PLUGIN_COMPATIBILITY.md)

# What's new in Alien Studio
## Start here
![The step grid of the Piano Roll — an easy first pattern.](manual/screenshots/step-grid.png)
Alien Studio is an original Windows DAW built around production, arrangement and performance. This edition is tied to merged main commit d045401b on December 31, 2026. Its comparison baseline is the previous feature summary introduced in commit 5ee033b2 on October 19, 2026.

Launch the app, open Audio settings (Ctrl+,), select a suitable output, then open the Piano Roll, click Steps, draw a few notes and press Play. Use MIDI to enable your controller. Save with Ctrl+S; use Save portable when transferring media and projects. The supported release profile is 512 tracks / 128 scenes; how many tracks play in real time depends on the CPU.

Use the [repository](https://github.com/ryanschrang/AlienStudio) and the full manual for complete instructions. This booklet groups important additions by workflow. The change register at the end of this booklet lists every merged PR in the comparison range.

The next section, Newest additions, covers what was merged after the previous edition of December 25, 2026. The sections after it cover December 23 to 25 and December 19 to 23. The later sections cover the rest of the comparison range.

## Newest additions (December 26 to 31, 2026)
### Highlights
- Play the chords of your key from pads, number keys or single notes (#1210).
- Add drums, bass and keys behind a chord idea with one button, or make a whole backing from an audio loop (#1212, #1261).
- Have parts change their notes when you change a chord (#1257).
- Use 29 chord types, and choose the voicing, inversion and bass note of a chord (#1250).
- Export a project as an Ableton Live set or an FL Studio project (#1141, #1147).
- Try five new stock effects and a new instrument (#1209, #1213 to #1216, #1231).
- Start effects and instruments from factory presets, and load a complete drum kit (#1191, #1222 to #1224, #1235).
- Start a song from an EDM, Pop, Rock or Punk template (#1225).
- Use ASIO audio devices (#1242).
- Hide the advanced mixer and clock controls with one Simple button (#1272).

### Chords and players
| Addition | Interaction |
| --- | --- |
| #1210 chord pads | Tools > Chord pads...: the seven chords of the project key, or of a key you choose, on pads and on number keys 1 to 7. One key plays a chord turns a single note from a MIDI keyboard into a chord while the window is open. What you play can be recorded into clips. |
| #1217 finding chords | The chord assistant has Key and Style choices, two more moods (Dark and Uplifting) and a circle of fifths that you can hear. Drag a row out of the window as MIDI. My progressions saves a row for use in any project and moves it to that project's key. |
| #1212 backing track | Add backing track in the chord assistant writes the row on the chord track and adds drums, bass and keys on new tracks. It is one Undo step. |
| #1250 richer chords | The chord track knows 29 chord types (was 15). A chord's menu has Voicing and bass note... for the voicing, inversion and bass note. The players and the assistant play the chord as you set it. |
| #1257 follow the chords | Follow the chord track in a track's menu: change a chord and the part plays the new one. The written notes stay as they are, so turning it off gives the part back. Drum kits and Session clips do not follow. |
| #1261 backing from a loop | Make backing from this loop, in an audio clip's menu in the Song, reads the key and the chords and adds drums, bass, keys and a pad. |
| #1217 chords in the Piano Roll | Edit > Add chords under the selected notes writes one chord for each bar. The status bar names the chord you play, and the Piano Roll names the chord you select. |
| #1244, #1246 players on your own track | An empty synth track chosen for the drummer becomes a drum kit, and an empty kit track chosen for bass or keys becomes a synth. Before, drums could play as low synth notes that sounded like distortion. |

### Steps, templates and the window
| Addition | Interaction |
| --- | --- |
| #1255 step entry | The Steps workspace is now a Notes / Steps switch in the Piano Roll. It edits the open clip, one bar at a time. A project with an old step loop offers it there as Step loop. New projects no longer start with a four-note loop. |
| #1225 templates | File > New from template: EDM, Pop, Rock and Punk. Each is an 8-bar loop with drums, bass, keys, an empty track for your recording and a guide melody. |
| #1272 Simple | The Simple button in the top bar hides the clock source, the tempo nudges, the Routing view and each strip's delay, phase, VCA and output. A control that is in use stays in view. The sound and the project do not change. |
| #1267 version number | Help > About Alien Studio... shows a real version, 1.0 followed by the build number. A newer build has a higher number. |

### Effects, instruments and presets
| Addition | Interaction |
| --- | --- |
| #1209 Alien Ley Lines | Up to 24 tuned strings that ring behind a track, in the scale of the project |
| #1213 Alien Vortex | Eight filters that keep sweeping one way, in time with the song or free |
| #1214, #1230 Alien Premonition | Plays the last slice backwards so that it ends on the grid line. It holds up to 16 seconds. |
| #1215, #1230 Alien Doppelganger | Adds up to three harmony voices in the scale of the project. The menus name each interval. |
| #1216 Alien Afterglow | Freezes a moment of sound, with Hold, Blur, Melt, Shimmer, Shift and Tilt. The frozen sound is saved with the project. |
| #1231 Alien Whistler | New instrument: a one-voice lead that glides between overlapping notes |
| #1191, #1222 to #1224 factory presets | Stock effects have presets to start from |
| #1235 drum kits | Load kit... in the Drum Sampler fills pads 1 to 16 with an Acoustic, EDM, Trap, Pop and house, or Percussion kit |
| #1198 your own patches | Manage... in the preset browser renames, tags and deletes saved synth patches |
| #1199, #1204 Plug Studio | Hear a device on a track with Audition before you insert it, drag tools into place, and rename or delete saved devices with Manage... |

### Field Station looks
The optional Field Station look now covers these stock effects too: Auto Filter, Auto Pan, Beat Repeat, Bit Crusher, Cabinet/Amp, Chorus, Convolution Reverb, De-Esser, Delay, Denoise, Drum Bus, Filter, Flanger, Frequency Shifter, Gate, Grain Delay, Limiter, Looper, Multiband Compressor, Overdrive, Phaser, Pitch Correct, Ring Modulator, Saturator, Soft Clipper, Stereo Imager, Transient Shaper, Utility, Vinyl and Vocoder. The External Audio Effect and External Instrument have one as well (#1116, #1118, #1121, #1122, #1140, #1143, #1155, #1158 to #1182).

The Edit synth window has its own look, with a picture that fits the kind of sound: wavetable, FM, struck, pulse, unison, additive, string and drum sounds (#1123, #1126, #1129, #1130, #1183 to #1188). The look is off by default and does not change the sound.

### Audio, warping and export
| Addition | Interaction |
| --- | --- |
| #1141, #1147 other DAWs | File > Export project for another DAW... offers Ableton Live (.als) and FL Studio (.flp) beside DAWproject. A report lists what did not come across. |
| #1242 ASIO | ASIO devices appear in Audio settings. Windows Audio stays the default, and an ASIO device that cannot open falls back to it. |
| #1266 Windows Audio | Choosing a Windows Audio device takes seconds. It could stop the app from responding for more than a minute. |
| #1152, #1156, #1251 Live Stretch | Works on transposed, detuned and reversed clips, and has a Complex mode for full mixes |
| #1197, #1202, #1205, #1248 long files | Clips that play from the disk can be reversed, looped, re-pitched live and read for groove, tempo and chords. They no longer go silent after a jump or a loop. |
| #1236, #1238 sample rate | Stem export and track freeze use the sample rate that you last chose in Export song |
| #1239 sample rate conversion | Clips recorded at another sample rate are converted with a proper filter |
| #1195, #1207 playlists | Right-click a Session track name > Playlists: keep several versions of a track's clips and switch between them. Playlists can hold audio clips. |
| #1233 MIDI timing | Recorded notes keep the time at which they arrived, and MIDI output is timed more exactly |

### Plugins
- The Plugin Library covers CLAP files: it shows their folder and reports a file that is missing (#1201).
- Plugins that an older version could not scan are tried again, and Open editor says why when a window cannot open (#1254).
- A plugin that reports a change by itself no longer marks a project as unsaved right after you save it (#1190).
- A CLAP plugin's window opens safely a second time (#1136).
- ARA crossfade tails follow changes to the insert's settings straight away (#1131).

### Accessibility, language and small screens
- Screen readers say what is selected in the Song timeline, Piano Roll, Channel Rack and Steps grids (#1120).
- The Mixer strips, the plugin panel, the Piano Roll toolbar and the preset names are available in Spanish (#1137, #1150, #1157, #1226).
- The Mixer, plugin and Song views keep all their controls in the smallest main window (#1138, #1142).
- The Edit synth window stays on the screen on small displays, and you can turn Cutoff by dragging its number (#1124).
- The workspace header follows the chosen theme (#1115), and older saved window layouts load more reliably (#1117).

### Other fixes
- Shortcuts that the Song timeline uses can be given to other commands again (#1145, #1146).
- Lock to timecode in a marker's right-click menu locks the marker again, instead of opening its note (#1144).
- In My progressions, the row that is playing shows Stop (#1271).

### Before you update
Projects that you save now cannot be opened by the December 25 version, because the project format has moved on (#1207, #1250, #1251, #1257). Keep a copy of a project that you still need in an older version.

### Not yet checked by hand
Everything in this section has passed automated tests, but most of it has not been tried by hand. The new effects, Alien Whistler, the factory presets, the drum kits, the templates' parts, the Complex stretch mode and the parts that follow chords have not been judged by ear. Exported Live and FL Studio projects have not been confirmed in those programs. ASIO has not been confirmed on a range of audio interfaces.

## Additions of December 23 to 25, 2026
### Highlights
- Get three chord progressions the moment the chord assistant opens, with no account and nothing sent anywhere (#1107, #1111).
- Add a drummer, a bassist and a keyboard player that follow your sections and chords (#1094, #1100).
- Take a steady noise out of a track while it plays with Alien Denoise (#1091).
- Copy every save to a backup folder on another drive, a network share or a synced folder (#1092).
- Merge your project with a copy somebody else changed (#1082, #1096).
- Write JavaScript programs in the Script Console (#1093).
- See the name of every note, and give each note name its own colour (#1088).
- Open stock effects in the optional Field Station look (#1104, #1109, #1110, #1113).
- Work with 128 Session scenes and 4,096 notes in a clip (#1103).

### Chords, notes and players
| Addition | Interaction |
| --- | --- |
| #1107, #1111 chord assistant | Tools > Chord assistant... shows Safe, Colour and Bold rows made on your computer. Pick a Part, a Mood and a Length, hear a row on a track, Lock or Swap single chords, then click Add to song. An online AI can add a fourth row. It is off by default and set up under Settings. |
| #1094 session players | Tools > Session players...: drums, bass or keys in six styles, with Busyness, Loudness, Swing, Drum fills and Another take. The parts are ordinary MIDI clips. |
| #1100 players that follow | Follow makes a part strike where another track's notes start. With Keep following the chords on, a bass or keys part is rewritten when you edit a chord, until you edit its clips by hand. |
| #1106 walking bass | Piano Roll tools > Bass line: the Walking style, and Fill before chord changes |
| #1088 note names and colours | Every Piano Roll and Steps note block shows its note name. Options > Theme, shortcuts and scaling > Note colours sets a colour for each note name. Default note colours puts them back. |
| #1086 formants | Edit note pitch... has a third slider for each note. It moves the formants (the colour of the vowel) by up to 12 semitones without changing the pitch. |

### Mixer, effects and modulation
| Addition | Interaction |
| --- | --- |
| #1091 Alien Denoise | Add it before effects that change the level, play a stretch that holds only the noise and learn it. The learned noise is saved with the project. The effect delays the sound by 2,048 samples and the other tracks are lined up with it. |
| #1090 speaker sets | With a second pair of outputs switched on in Audio settings, the Master strip shows an Alt key and a list of pairs. Mono, Dim and Mute act on the pair that is playing. Meters and exports do not change. |
| #1101 audio-rate LFO | Macro menu > LFO > Audio rate: a free-running LFO up to 1000 Hz. It uses more processing power. |
| #1104 Field Station look | Options > Theme, shortcuts and scaling > Field Station look for stock effects that have one. It is off by default and changes neither the controls nor the sound. The High contrast theme keeps the standard windows. |
| #1104, #1109, #1110, #1113 the four looks | Alien Compressor: The Silencers. Alien Echo: Missing Time. Alien EQ: 6EQUJ5. Alien Reverb: Hollow Moon. Each picture shows what the effect is doing, in the colours of the theme. |
| #1109 knob values | Stock effect knobs show times and frequencies from 100 up as whole numbers, such as 552 ms |
| #1108 Alien Echo | A new or reset Echo starts on its settings, so the start of a sound no longer comes back before the first repeat |
| #1085 Patcher view | The view grows when a cable adds a column, scrolls when it is larger than the screen allows, and writes a cable's level clear of the boxes |

### Projects, files and scripts
| Addition | Interaction |
| --- | --- |
| #1092 backup folder | File > Backup folder > Choose backup folder... Every later save is also copied there. Each project keeps its newest 20 dated files and stores each sound once. A backup opens like any project, on another computer too. |
| #1082, #1096 merge | Tools > Script Console... > Merge...: choose the version you both started from and the other copy, pick Mine or Theirs where both changed the same thing, then save a new project file. The window lists files that cannot be found. |
| #1093 JavaScript | The Script Console runs JavaScript programs as well as JSON. A program can use loops and read the open project. It cannot reach your files or the internet, and it is stopped after one second. Changes are previewed and are one Undo step. |
| #1089 plugin versions | Every save records the version of each plugin. When you open a project, the status line and Plugins > Library say which plugins differ on this computer, and when the installed one is older. |
| #1103 capacity | 32 tracks, 128 Session scenes (was 64) and 4,096 MIDI notes in a clip (was 2,048). Older versions of Alien Studio refuse projects that go past their limits. |
| #1098 Export song window | The fields are laid out in two columns, so the buttons no longer cover the Title field |

### ARA plugins
- #1095: clips that an ARA plugin renders keep their clip gain, fades and volume and pan envelopes. They also play at the same level as other audio clips, where they used to play 6 dB louder.
- #1099, #1105: where two clips crossfade and an ARA plugin renders one or both, the outgoing clip's tail now plays through the crossfade, in playback, export and freeze.

### Not yet checked by hand
Everything in this section has passed automated tests. The chord ideas, the players' parts, Alien Denoise, formant moves, the audio-rate LFO and the walking bass have not been judged by ear. The backup folder, the Merge window, plugin version warnings and speaker sets have not been tried with real drives, shared projects, plugins or a four-output interface. No live request has been made to an online AI service. The specifications appendix of the manual lists the full feature status.

## Additions of December 19 to 23, 2026
### Highlights
- Open projects from Ableton Live (.als), FL Studio (.flp) and DAWproject files, and export to DAWproject (#1054, #1060, #1062).
- Mix complete tracks on two decks with the optional DJ module, which has its own installer (from #958).
- Score to picture: a video that follows the Song, SMPTE timecode, hit points and video export (#1071).
- Edit an audio clip in its own window, on the waveform or in a spectrogram (#1069, #1076).
- Use ARA plugins on the clips of a track, and turn the notes they detect into MIDI (#1070, #1072, #1080).
- Draw the connections between the effects of a rack in the Patcher view (#1079).
- Use CLAP instruments and effects beside VST3 plugins (#956, #1036, #1047, #1058).
- Add five new stock effects: Alien Drum Bus, Echo, Frequency Shifter, Looper and Vocoder (#1048 to #1052).
- Build FM sounds with four or six operators (#1063).
- Shape the built-in synth with a filter envelope, two LFOs, a modulation matrix and built-in effects (#1022, #1026, #1028).
- Clean, denoise, retune and retime audio clips without leaving Session (#939, #942, #1046, #1057).

### Projects and files
| Addition | Interaction |
| --- | --- |
| #1054, #1060, #1062 project exchange | File > Import project from another DAW... and File > Export to DAWproject... A report lists what did not come across. FL Studio plugins load with default settings. |
| #1005 branching undo history | Edit > Undo history...: search every state, return to any branch, and name a state as a snapshot. It lasts for the session. |
| #1004 project preview | The Open dialog plays the first 20 seconds of a project. Export the Song, or choose File > Save preview for the Open dialog. |
| #1009 file naming | File > File naming... sets names for takes, loops, renders, exports and stems with wildcards such as {project} and {bpm} |
| #1045 project comparison | Tools > Script Console... > Compare... lists the differences between the open project and a saved one |

### Beats, notes and chords
| Addition | Interaction |
| --- | --- |
| #1012 Steps note grid | Draw notes on pitch rows beside a keyboard, with a velocity lane and Snap to key |
| #1017 faster Rack editing | Shift-drag a step for pitch, Alt-drag for velocity, Ctrl-drag to select, or use the arrow keys. The Pitch tab shows note names. |
| #975, #976 SoundFonts | Channel menu > Sound > Load sample file..., then SoundFont preset |
| #977 Piano Roll entry | Right-drag to erase notes. A slide note bends only the nearest voice. |
| #1011 controller drawing | Lane menu > Draw controllers: Freehand, Steps on the grid, or Line, click to click |
| #1044, #1067 key pressure | Lane menu > Key pressure draws polyphonic aftertouch, with one lane for each key |
| #1007, #1015, #1024 controller points | Controller points follow the notes you move, copy or delete, also when you edit several clips |
| #944 chords from the scale | Chord stamp > Chord from scale |
| #1064 suggestions | Chord track menu > Suggest next chord or Suggest a replacement. Piano Roll tools > Suggest a pattern. |
| #1064 chord assistant | Tools > Chord assistant... It is off by default and needs your own Claude or OpenAI key. You see what will be sent, then accept or reject the proposal. |

### Audio clips
| Addition | Interaction |
| --- | --- |
| #939 clean sample | Session audio clip menu > Clean sample: Speech, Vocal, Field recording or Music (gentle) |
| #1069 audio clip editor | Session audio clip menu > Edit audio...: cut, fade, gain, reverse and normalise a selection, then save it as a new clip |
| #1076 spectrogram | Edit audio... > Spectrogram: draw a box around a sound, then lower it by 12 dB or remove it |
| #942 denoise | Session audio clip menu > Denoise...: name a stretch that holds only the noise |
| #1057, #1066 note pitch | Edit note pitch... now also sets vibrato depth and keeps the tone colour of a voice |
| #1046, #1057 note timing | Edit note timing... moves notes and changes their length |
| #1033 stretch modes | Song audio clip menu > Warp mode > Live Stretch: Tones, Beats or Texture. They also work on audio that streams from disk. |
| #968, #1041 audio grooves | Song audio clip menu > Groove audio (from transients), with Strength and Humanize |
| #952, #962 stems | Replace the original clip with its stems, or separate only a selected time range |

### Song, automation and export
- #1071: right-click the Song ruler > Timecode and video to load a video, show timecode, add hit points and export the video with your mix.
- #1068: automate the volume, pan and mute of Channel Rack channels, mute for tracks, the Master, returns and buses, and the bypass of each rack plugin.
- #964, #1039: automate the Master volume and the volume and pan of returns and buses, and record fader moves with Write, Latch or Touch.
- #1030, #1029: automate built-in synth settings, or control them from hardware with the MIDI map's Synth list.
- #951: Time skew bends the timing of automation without moving its ends.
- #974: edit one linked automation stamp, then choose Update linked clip from this range to change every copy.
- #1077: click Tempo below the Song timeline to open the tempo lane. Click to add a tempo change, drag to move it, right-click to remove it, or Shift-drag to draw.
- #997: Ctrl-drag on the Song ruler to draw a tempo ramp.
- #1008: normalize an export to a loudness target from -14 to -23 LUFS.
- #949, #966: choose the MP3 bit rate, including variable rates, and add album, copyright and tempo tags.
- #1043, #1038: export left and right as two mono files, or add Ogg, MP3 and M4A copies to stems.

### Mixer, effects and modulation
| Addition | Interaction |
| --- | --- |
| #1048 Alien Drum Bus | Drive, compression, transient control and low-end boost in one effect |
| #1050 Alien Echo | Filtered and modulated repeats with stereo spread |
| #1051 Alien Frequency Shifter | Shift, fine tune, stereo spread and mix |
| #1052 Alien Looper | Four lanes with overdub and undo. Loops are saved in the project. |
| #1049, #1055 Alien Vocoder | 4 to 32 bands, a sidechain modulator and formant shift |
| #1034, #1035, #1037 rack routing | Plugins > Chains...: frequency split, Mid / Side chains, or the Patcher for free connections |
| #1079 Patcher view | Plugins > Chains... > Show the Patcher view... while the Patcher is on. Drag between boxes to connect them, press Delete to remove a cable, and right-click a cable to set its level. |
| #994 post-fader effects | Plugins > Chains... > Run FX n and after post-fader |
| #985 monitor keys | Mono, Dim and Mute on the Master strip change only what you hear |
| #1032 track delay | Up to 500 ms either way on each track strip, in ms or samples |
| #1040 collapsed folders | A folder that is collapsed in the Song also folds in the Mixer |
| #948 plugin CPU | Click the CPU readout on a strip to list the load of each plugin |
| #954, #967, #981, #983, #998, #1042 macro sources | Move a macro, or one parameter, with an LFO, follower, note envelope, Shaper or Formula |
| #1002, #1003 channel macros | Rack channel menu > Macros... for a channel that plays a plugin |
| #990, #1006 mastering assistant | Strength and compressor character. Running it again replaces its earlier effects, and the project saves its settings. |

### Instruments, plugins and content
- #1063: operator FM with 16 routings, feedback and an envelope for each operator. Start from FM6 Tine Piano, FM6 Tower Bell, FM6 Slap Bass, FM6 Drawbar Organ or FM4 Brass.
- #1070, #1072, #1074: load an ARA plugin into the first effect slot of a track, then right-click a Song clip > Edit in ARA plug-in. Edits are saved, exported and kept when you undo a delete.
- #1080: right-click a Song clip that plays through an ARA plugin > Notes from the plug-in to a new MIDI track. The notes land at the clip's position. Give the new track an instrument to hear them.
- #1022, #1026, #1028: Edit synth gains filter resonance, a filter envelope, two LFOs, four modulation slots, drive, bit crush and chorus.
- #950, #1013, #1067: the built-in synth follows volume (CC 7), expression (CC 11), the sustain pedal (CC 64) and key pressure.
- #956, #1036, #1047, #1058: CLAP effects and instruments load like VST3 plugins, with embedded or floating editors. The scan button is now called Scan plugins...
- #941, #953: Plug Studio builds your own effect from stock tools, with up to eight macros.
- #1018: the Starter Pack adds EDM and pop samples, loops, MIDI clips and 14 synth presets.

### DJ module
The DJ module has its own installer. It installs beside Alien Studio and opens from Tools > DJ module...

- #961, #965: two decks with keylock, tempo and key analysis, sync and quantized start.
- #970, #972: eight hot cues, loops, beat jump, EQ with kills, filter and three effect slots for each deck.
- #980, #982, #984: gain, headphone cue mix, set recording, key matching, bend, slip, roll, brake and reverse.
- #986, #999: eight sampler pads.
- #993: MIDI Learn, a ready-made MPK mini IV layout and keyboard control.

### Appearance
- #1075: a new Midnight theme, and a startup screen drawn in the colours of your theme.

### Controllers and synchronization
- #1025: an Ableton Push 2 profile launches Session clips and scenes.
- #973: Mixer > Map MIDI links a knob or pad to the control under the pointer.
- #1014, #1016: Ableton Link sends tempo and play and stop as well as following them.
- #1019, #1023: a track's MIDI output can send MIDI clock and MIDI Time Code.
- #959, #1001: the project saves its sync source, and OSC feedback reaches your custom addresses.

These additions pass automated tests. Most have not yet been checked by ear or with physical hardware. The specifications appendix of the manual lists the details.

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
- #920/#926 add Session MIDI clip envelopes: Edit velocity envelope... and Edit CC envelope... in the clip menu, with optional independent repeats. #992 lets the CC envelope drive any controller.
- #936 plays a Groove Pool groove on a whole Session track (Groove Pool > Play <groove> on the whole track...); the groove is saved with the project (format 131).
- #916 adds Edit note pitch... to a Session audio clip: move each detected note up to 12 semitones and render a new clip.
- #914 adds six chord qualities (Major 6, Minor 6, Diminished 7, Half-diminished 7, Minor-major 7, 7sus4) to chord detection, the Song chord track and the Piano Roll chord stamp.
- #904 lets stems land at the cursor, at the start or under the original clip.

Use the manual's Channel Rack, Piano Roll and Session chapters for the full workflows.

## Instruments and sound design
| Addition | Interaction |
| --- | --- |
| #906/#911 saved patches in use | Preset browser > Use on track (Session) or Use on rack (Channel Rack) |
| #917 additive harmonics | Edit synth > a drawbar for each of the first eight harmonics |
| #930 user wavetables | Edit synth > Import WAV..., draw up to eight frames, Add frame, Remove, Built-in |
| #934 struck-sound material | Edit synth > Material (Wooden bar, Metal bar, Glass, Membrane) |
| #935 second layer | Edit synth > Layer wave, Layer pitch, Layer detune, Layer mix, Layer pressure |
| #931 favourites | Preset browser > Favourite / Unstar, and a Favourites toggle |

Every control auditions as you change it, and Save keeps the sound in the user preset library. None of this has been listened to in a long session yet.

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
| #921/#918 Live Stretch | Audio clip menu > Warp mode > Live Stretch: real-time pitch-preserving stretch that follows tempo changes and marker edits |
| #937 notes list | Song ruler and marker strip menu > Notes (n): every track and marker note in one list |
| #905 custom OSC addresses | Options > OSC remote control... > Custom addresses, one mapping per line |

#932 corrects how a MIDI 2.0 program change is read and adds System Exclusive over UMP as a building block (not yet wired to a device). UMP fixture tests exist; physical MIDI 2.0, controller and peer-sync validation remains pending. Use standard MIDI 1.0 for known compatible hardware.

## Plugins and MDA
The current Windows plugin host scans VST3 and CLAP effects and instruments with compatibility checks. Open More > Plugins, scan a folder or standard folders, then assign the plugin to an instrument or FX rack. Review blocked plugins in the safety logs.

- #927/#929 add the Plugin Library (Plugins > Library): one searchable list of every plugin file with its state, remembered scan folders (Add folder...), and Rescan, Allow, Show in folder and Remove from list per plugin.
- #924 and earlier work add optional separate-process hosting. Scan plugins... > Run effect plugins in a separate process (experimental) and Run instrument plugins in a separate process (experimental, stereo output only) are off by default; a crashed worker restarts with the plugin's recent settings. Not yet run on Windows with real instruments.
- #907 adds an optional build of 24 MDA JUCE VST3 plugins (four instruments, twenty effects). Delay and DX10 passed actual Windows quick compatibility tests including audio and state restoration; the other 22 binaries and editors await runtime testing.

The separate [PlugInGuru MDA effects archive](https://github.com/pluginguru/mda-effects) uses legacy VST2 wrappers. See the full manual for the suite list and optional build commands.

## Help, documentation and capacity
- #910 adds Help > User manual and Help > What's New, which open the PDFs shipped beside the program.
- #933 adds a CI-only 64-track, 128-scene candidate profile. The release profile stays at 32 tracks. #1103 raises its scenes from 64 to 128.

## Release status and resources
| Status | Meaning |
| --- | --- |
| Merged | Present in the stated main commit; tests vary by feature |
| Software verified | A focused fixture, build or compatibility test passed |
| Hardware/listening pending | Physical MIDI, interface, driver or musical listening acceptance remains |
| Draft or partial | Feature branch, optional adapter or unfinished integration |

The workspace screenshots in this booklet were taken from a Release build on December 23, 2026. The Pad Bank and FX dock pictures are component-rendered previews from main and are older. The previous feature-summary PDF remains an archive. Use the new full manual, release register and linked repository docs for current setup.

- [Full User Manual PDF](https://github.com/ryanschrang/AlienStudio/blob/main/docs/Alien_Studio_User_Manual.pdf)
- [Full documentation repository](https://github.com/ryanschrang/AlienStudio/tree/main/docs)
- [Feature checklist](https://github.com/ryanschrang/AlienStudio/blob/main/docs/FEATURE_CHECKLIST.md)
- [MIDI Pad Bank](https://github.com/ryanschrang/AlienStudio/blob/main/docs/MIDI_PAD_BANK.md)
- [Windows audio checklist](https://github.com/ryanschrang/AlienStudio/blob/main/docs/WINDOWS_AUDIO_CHECKLIST.md)
- [Plugin compatibility](https://github.com/ryanschrang/AlienStudio/blob/main/docs/PLUGIN_COMPATIBILITY.md)

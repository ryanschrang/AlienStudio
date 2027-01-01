# Factory presets for effects and instruments: plan

Status: **plan only; the owner answered the open questions on 2026-12-28 (section 7)**. Since then factory presets and drum kits have been built. What is left: [REMAINING_WORK.md](REMAINING_WORK.md). Surveyed at
`origin/main` 681c52bc (2026-12-28), with draft PR #1154 (JUCE 9) read but not touched.

## Summary

- **The built-in synth already has this.** 75 factory sounds, a searchable browser with audition and
  favourites, and saved user patches. It needs no new presets for now.
- **The stock effects have none.** Of 35 effects, 28 would benefit; 7 would not. The "Presets" button on a
  stock effect today answers "Alien Studio's stock effects have no plugin presets."
- **Drum kits** from the Starter Pack are also wanted.
- **Proposal:** a small built-in table of parameter values per effect, opened from that same button, applied
  as one Undo step, with English and Spanish names. No project format change.
- 82 presets in all. Their sound can only be judged by ear, so every one needs your listening check.

## 1. What exists today

| Thing | Factory presets | User presets | How it is saved in a project |
|---|---|---|---|
| Built-in synth (`SynthEngine.h`) | 75 (`presets`, `presetNames`) | `user-synth-presets.json`, up to 256 (`UserSynthPatch.h`); favourites | Preset number, plus the custom patch as JSON if edited |
| Synth browser (`PresetBrowser.h`) | search, audition, favourites, "Edit synth..." | yes | - |
| Drum and string settings (`SoundSettings.h`) | relative to the synth preset | no | per track / channel |
| Channel Rack granular | 3 (`granularPresets` in `ChannelRackView.h`) | no | numbers |
| Channel Rack SoundFont | the file's own presets | - | preset number in the file |
| Stock effects (`StockEffects.h`) | **none** | only inside an FX rack preset | `PluginState.stateBase64`: the effect's parameters as XML (plus extra data such as a loaded impulse response) |
| Mastering chain (`MasteringChain.h`) | 3 characters (EQ, compressor, limiter together) | no | ordinary devices |
| FX rack / instrument rack presets (`RackPreset.h`) | none | `.alienrack` files | ordinary devices |
| MIDI effects (`MidiFxPresets.h`) | 8 chains | `.midifxpreset` files | per-track chain |
| Third-party VST3 (`PluginPresets.h`) | the plugin's own | `.vstpreset` folders | plugin state |

No roadmap item or open pull request claims stock-effect presets. INST-08 (preset browser) and
T2-02 (racks and stock effects) are both finished in code; this is an addition next to them.

## 2. Instruments

| Instrument | Presets? | Why |
|---|---|---|
| Built-in synth (subtractive, FM, wavetable, additive, modal, drum, string, MPE) | Already done | 75 sounds cover each engine. Add more only for a named gap (see the limit in section 3). |
| Drum pads / drum sampler | **Yes: kits** (item I) | A "preset" here is a kit: pad samples, chokes and levels, built from the bundled Starter Pack drums. It points at files, so it is its own item, not a parameter table. |
| Channel Rack samples, granular, resynthesis | No | They depend on the person's sample. The 3 granular presets already exist. |
| SoundFont | No | The file brings its own presets. |
| External Instrument (stock) | No | Settings belong to the person's hardware. |
| Third-party VST3 / CLAP | No | They ship their own; the preset browser already lists VST3 ones. |

## 3. Effects

Each preset sets every *sound* parameter of the effect (unlisted ones go back to their defaults), so it
always sounds the same. Names are proposals; the values are chosen during implementation and tuned by ear.

| Effect (`id`) | Proposed presets (purpose) | Parameters that matter |
|---|---|---|
| EQ (`eq`) | **Low cut and air** (clean up and open a vocal); **Warm lows** (body for thin parts); **Less mud** (cut 300 Hz build-up); **Presence boost** (bring a lead forward) | lowFreq/Gain, m1Freq/Gain/Q, m2Freq/Gain/Q, highFreq/Gain |
| Compressor (`compressor`) | **Vocal levelling**; **Drum punch** (slow attack, fast release); **Bus glue** (low ratio); **Parallel smash** (hard settings at partial mix) | threshold, ratio, attack, release, knee, makeup, mix |
| Reverb (`reverb`) | **Small room**; **Vocal plate-style** (bright, with pre-delay); **Large hall**; **Dark wash** | size, damping, width, preDelay, mix |
| Delay (`delay`) | **Slapback**; **1/8 ping-pong**; **Dotted 1/8**; **Dark 1/4 repeats** | sync, division/time, feedback, pingPong, tone, mix |
| Limiter (`limiter`) | **Safety ceiling** (-1 dBTP, no gain); **Loud master**; **Track peak catcher** | gain, ceiling, release, truePeak |
| Filter (`filter`) | **Telephone**; **Muffled (next room)**; **Low-cut rumble** | mode, slope, cutoff, resonance, mix |
| Saturator (`saturator`) | **Gentle warmth**; **Tape-style glue**; **Hard drive** | drive, character, tone, mix, output |
| Gate (`gate`) | **Drum tightener**; **Vocal noise floor**; **Sidechain chop** (needs a key chosen by hand) | threshold, range, attack, hold, release |
| Chorus (`chorus`) | **Subtle widener**; **80s synth**; **Deep swirl** | rate, depth, mix |
| Phaser (`phaser`) | **Slow sweep**; **Funk guitar**; **Intense** | rate, depth, feedback, mix |
| Flanger (`flanger`) | **Gentle**; **Jet** | rate, depth, feedback, mix |
| Transient Shaper (`transient`) | **More attack**; **Less room** (sustain down); **Fat drums** | attack, sustain, mix, output |
| Bit Crusher (`bitcrusher`) | **12-bit sampler**; **8-bit game**; **Lo-fi blend** | bits, reduction, mix |
| Stereo Imager (`imager`) | **Mono**; **Slightly wider**; **Extra wide** | width, mix, output |
| De-Esser (`deesser`) | **Gentle**; **Strong** | frequency, threshold, reduction, mix |
| Multiband (`multiband`) | **Gentle master**; **Tame lows**; **Bright control** | three thresholds, ratio, attack, release, mix |
| Auto Pan (`autopan`) | **Slow drift**; **Tremolo** (phase 0); **Fast ping** | rate, depth, phase, shape, mix |
| Overdrive (`overdrive`) | **Edge of breakup**; **Crunch**; **Full drive** | drive, tone, dynamics, mix, output |
| Ring Modulator (`ringmod`) | **Robot voice**; **Metallic bell** | frequency, fine, width, mix |
| Soft Clipper (`softclip`) | **Master shave**; **Drum clip** | drive, ceiling, mix, output |
| Vinyl (`vinyl`) | **Old record**; **Warped** | wow, flutter, noise, mix |
| Auto Filter (`autofilter`) | **Slow sweep**; **Wobble**; **Fast rhythmic** (free-running rate) | mode, cutoff, resonance, rate, depth, shape, mix |
| Cabinet/Amp (`cabinet`) | **Clean combo**; **Crunch stack**; **Hot lead** | drive, character, cab, tone, mix |
| Beat Repeat (`beatrepeat`) | **1/8 fill**; **1/16 stutter**; **Occasional glitch** | interval, gate, variation, mix |
| Grain Delay (`graindelay`) | **Shimmer** (pitch up); **Cloud**; **Octave down** | size, pitch, density, mix |
| Drum Bus (`drumbus`) | **Punchy kit**; **Crunchy**; **Big low end** | drive, crunch, comp settings, transients, boomHz/Db, mix |
| Echo (`echo`) | **Tape-style**; **Dub**; **Wide wobble** | time, feedback, hpHz, lpHz, modRate/Depth, spread, mix |
| Frequency Shifter (`freqshift`) | **Slight detune**; **Alien voice** | fs_shift, fs_fine, fs_spread, fs_mix |

**No presets (7, agreed):**

| Effect | Why not |
|---|---|
| Convolution Reverb | Only tone, output and mix; the sound is the impulse response. (A preset elsewhere must never remove a loaded one.) |
| Pitch Correct | Key, scale and speed depend on the song. Could be revisited with "Natural" / "Hard tune" that set speed and mix only. |
| External Audio Effect | Hardware-specific latency and levels. |
| Looper | Holds the person's recordings; its controls are live buttons. |
| Vocoder | Needs a sidechain modulator chosen by hand; revisit after listening. |
| Denoise | Depends on the learned noise profile. |
| Utility | Each control is a direct action (gain, mono, invert); presets add nothing. |

### Drum kits (Starter Pack)

Five kits, approved by the owner (2026-12-28). Pads 1 to 4 are always kick,
snare, closed hat, open hat, so the existing hat choke pair (pads 3 and 4) keeps working.

| Kit | Made from |
|---|---|
| **Acoustic** | Kick, Snare, Hat Closed, Hat Open, Hat Pedal, both toms, Crash, Ride |
| **EDM** | Big Room Kick, EDM Snare, EDM Hat Closed and Open, EDM Clap, EDM Shaker, Crash |
| **Trap** | 808 Kick, Trap Kick, Trap Snare, Trap Hat, Finger Snap |
| **Pop and house** | Pop Kick, House Kick, Pop Snare, Tight Clap, Hat Closed Soft, Hat Half Open |
| **Percussion** | congas, bongos, agogos, shaker, tambourine, cowbell, claves (no kick/snare rule) |

Loading a kit replaces pads 1 to 16 of the selected drum track as one Undo step; later banks stay. It loads
each sample the way a single Starter Pack sample is loaded today, so item I first confirms how a project
keeps that audio. A missing Starter Pack refuses with a message and changes nothing. Kit names and tooltips
are English and Spanish.

### Limit found on the synth side

A synth preset is saved in projects **by its number**, so factory sounds may only be appended, never
reordered or removed. Also, `ChannelRackView.h` gives menu ids `synthBase` (200) up to `outputMaster`
(300), so there is room for only **25 more** before that numbering has to move.

## 4. Shared mechanism

**Storage and build.** A compile-time table in new headers (for example `src/presets/`), as
`MidiFxPresets.h` and `MasteringChain.h` already do: `{effect id, stable preset id, name string id,
tooltip string id, [(parameter id, plain value)]}`. Nothing to install or package, and a test can check
every id and range. Files on disk would add installer work and a way to fail at run time with no gain.

**Listing.** The existing "Presets" button in the plugin panel. For a stock effect with presets it opens a
short list (name, tooltip); a tick marks a preset whose values match the current ones. No change to the
effect editors or skins. An effect without presets has the button disabled with a tooltip saying why.

**Applying.** Reuse the path third-party presets use (`SetPluginPreset`, `PluginPresetCommands.h`):
capture the current state, set the values on an isolated copy, install the result. Needed changes:
- `preset_edit::targetRefusal` accepts stock effects as well as VST3 (file presets stay VST3 only).
- Start from the current state, not a new instance, so non-parameter data (impulse response, noise
  profile, loops) survives.
- Set parameters of all three kinds (number, switch, choice). `mastering::device` sets only the first two.
- On a **return track**, a reverb, delay, echo or grain delay preset loads with **mix 20%** (owner's
  choice). Note: a return then also carries 80% of the dry signal sent to it, on top of the track's own.

**Undo.** One step, "Load preset". Before it, the running knob positions are captured, so Undo brings
back exactly what was there. A frozen track refuses, as today. Automation lanes and rack macros keep
driving the parameters they drive.

**User-saved presets.** **Later**, not in the first version (item G). A whole rack can already be saved
as an `.alienrack` file. The later item adds "Save preset..." per effect as small JSON files in
`%APPDATA%\Alien Studio\Effect Presets\<effect>\`, copying `MidiFxPresets.h`.

**Localisation.** Preset names **and** tooltips are `locale::Id` entries with English and Spanish rows in
`UiLocale.h`. The stable preset id never changes with the language. No other languages. The existing 75
synth names and 8 MIDI effect names are translated too (item H), for display only: the English name stays
the stored key, so favourites keep working.

**Compatibility.**
- Projects store only the resulting effect state, so there is **no format bump**. Older builds open these
  projects normally, and renaming or retuning a preset never changes a saved project.
- The project does not remember which preset was chosen.
- Parameter ids in the table become a contract; a test fails if one disappears.
- **JUCE 9 (PR #1154)** changes `PluginPresets.h`, `PluginHost.h`, `StockEffectEditors.h`,
  `MainComponent.h` and `StockEffectsTests.cpp`. The wiring work should start after it merges. Whether
  stock-effect state saved by JUCE 8 loads unchanged under JUCE 9 was **not verified** here; item A adds
  a test with a state saved before the upgrade.

## 5. Testing

Automated (in a new `StockPresetTests`, run by Debug CI):
- every entry names a real effect and real parameters, values inside their ranges, ids unique, English
  and Spanish text present;
- loading sets the values; unlisted sound parameters return to default; non-parameter data is kept;
- one Undo restores the previous state exactly; save and reopen keeps the result; a frozen track refuses;
- each preset processes a test signal without NaN, without unexpected silence and within a peak bound.

Local builds only through `tools/agent_build.sh`. A passing test says nothing about how a preset sounds.

**By ear (owner):** load each preset on a suitable source (vocal, drums, synth, full mix), compare with
bypass, and report "keep", "change (how)" or "drop". Also check that loading during playback has no
unacceptable gap: the existing preset path briefly detaches the audio callback.

## 6. Work items

| Item | Content | Depends on | Files |
|---|---|---|---|
| **A. Core** | Table format, apply and Undo path, panel list, all approved names in English and Spanish, tests; first presets for EQ, compressor, reverb, delay | Approval of this plan; #1154 merged | new `src/presets/`, `PluginPresetCommands.h`, `PluginPanel.h`, `MainComponent.h`, `UiLocale.h`, tests |
| **B. Dynamics** | limiter, gate, transient, de-esser, multiband, drum bus, soft clipper | A | one new table file |
| **C. Modulation and pitch** | chorus, phaser, flanger, auto pan, auto filter, ring mod, freq shifter | A | one new table file |
| **D. Colour and space** | filter, saturator, overdrive, cabinet, bit crusher, vinyl, imager, echo, grain delay, beat repeat | A | one new table file |
| **E. Listening fixes** | Retune from the owner's notes | B, C, D and the listening pass | table files |
| F. Optional: scripts | `SetPluginPreset` with a factory preset id, so scripts and the assistant can load one | A | Command Engine |
| **G. Later: user presets** | Save and delete per-effect presets | A, E | `MidiFxPresets`-style store |
| **H. Translate existing names** | Synth and MIDI effect names, display only | A | `PresetBrowser.h`, `MidiFxPanel.h`, `UiLocale.h` |
| **I. Drum kits** | The kits above, loaded from the drum panel | A | `DrumSamplerPanel.h`, new kit table, `UiLocale.h`, tests |

H and I also add strings to `UiLocale.h`, so run them one after the other, not at the same time.
B, C and D can run at the same time: item A puts all strings in `UiLocale.h` up front, so each later
item only adds its own table file (and its line in the list of tables, which A can also create empty).

## 7. Owner's answers (2026-12-28)

| Question | Answer |
|---|---|
| Preset names and the 7 effects without presets | Yes |
| Save your own preset for one effect | Later |
| Spanish preset names as well as tooltips | Both |
| Where to choose a preset | The panel button; can change later |
| Translate existing synth and MIDI effect names | If thought necessary; this plan includes it (item H), so the language is consistent |
| Drum kits from the Starter Pack | Yes |
| Mix when loading on a return track | 20% |
| Listening check by the owner | Yes |

The five drum kits in section 3 are approved as listed. No questions remain open.

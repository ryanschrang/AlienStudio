# Five new stock effects and five new instruments: plan

Status: **the owner approved all ten ideas and names on 2026-12-29** (question 1 in section 8). Questions 2 to 7
were not answered, so their proposals are not decisions yet. This document changes no app code. IDs: `FX-02` (effects),
`INST-12` (instruments, a new ID; `INST-11` is already used for the PWM and unison synth sounds).
Surveyed at `origin/main` 42c6b671 (2026-12-28).

Names, numbers and CPU figures below are proposals and targets. Nothing here has been measured or heard.
**Since built:** the five effects and Whistler. What is left: [REMAINING_WORK.md](REMAINING_WORK.md).

## The ten ideas

| # | Name | One line |
|---|---|---|
| E1 | **Alien Ley Lines** | Hidden strings tuned to your song's scale ring along with whatever you play into it |
| E2 | **Alien Vortex** | A sweep that seems to rise (or fall) forever |
| E3 | **Alien Premonition** | Reversed swells of what you just played, arriving on the beat |
| E4 | **Alien Doppelganger** | A ghost choir singing harmony with your voice or lead, in key |
| E5 | **Alien Afterglow** | Catches a moment of sound and holds it as a glowing, slowly melting pad |
| I1 | **Alien Whistler** | A lead that glides and whistles like radio noise from the upper atmosphere |
| I2 | **Alien Starglass** | Rubbed glass and singing bowls that bloom and shimmer while you hold them |
| I3 | **Alien Sirens** | A wordless voice choir that morphs between vowels as you play |
| I4 | **Alien Orrery** | Hold a chord and small planets orbit it, chiming a looping star pattern in time |
| I5 | **Alien Deep Field** | A living pad whose overtones drift and gather like a slow galaxy |

## 1. What exists today (so nothing below repeats it)

**35 stock effects** (`src/StockEffects.h`): EQ, Compressor, Reverb, Delay, Limiter, Filter, Saturator, Gate,
Chorus, Phaser, Transient Shaper, Bit Crusher, Stereo Imager, Flanger, De-Esser, Multiband Compressor,
Convolution Reverb, Pitch Correct, External Audio Effect, Utility, Auto Pan, Overdrive, Ring Modulator, Soft
Clipper, Vinyl, Auto Filter, Cabinet/Amp, Beat Repeat, Grain Delay, Drum Bus, Echo, Frequency Shifter, Looper,
Vocoder, Denoise.

**Instruments:**

- One stock instrument-slot device: External Instrument (plays the owner's hardware).
- The built-in synth (`src/SynthEngine.h`), 75 factory sounds: saw, square, sine, pulse, unison, two-operator
  and six-operator FM, wavetable, additive, struck models (wood, metal, glass, membrane), plucked and bowed
  strings, drum voices, MPE and layered patches.
- Channel Rack sample channels with granular and resynthesis, SoundFont playback, drum pads and drum sampler.
- Third-party VST3 and CLAP instruments.

**Already planned or in flight:** factory presets for the stock effects (`docs/FACTORY_PRESETS_PLAN.md`, draft
PR #1189; first presets merged in PR #1191), including a "Shimmer" preset on Grain Delay. The roadmap lists a
"large native instrument collection" under Tier 3, not scheduled. No roadmap item or open pull request claims
any of the ten devices below.

All ten are original designs built from common signal processing. None copies a particular product's
controls, name or look.

## 2. What all ten share

| Topic | Plan |
|---|---|
| Where they live | New files under `src/devices/`, one per device, so `StockEffects.h` does not grow. Each adds one line to `catalog` or `instrumentCatalog`. Append only: `catalog[n]` indices are used by name in several files. |
| State saving | The existing path: parameters as XML in `PluginState`. **No project format change.** A build older than the device will not have it. |
| Automation and macros | Every control is an ordinary host parameter, so lanes and rack macros work as they do today. Choices and switches included. |
| Latency | **All ten report zero.** Where part of the wet sound is late, the lateness is part of the sound; dry is never delayed. |
| Tempo | Read from the play head, as Delay and Beat Repeat do. Stopped transport: run free at the project tempo. |
| Key and scale | The project scale's pitch classes (`stock::projectScaleClasses`). No project scale: chromatic. |
| Real-time safety | All memory set in `prepareToPlay`; no allocation, lock or file access in `processBlock`. |
| Repeatable export | Anything random is seeded from the note and song position, so two exports of one project match. |
| Presets | 4 each, using the factory preset tables from PR #1191. Instruments need that path extended (item G2). |
| Localisation | `locale::Id` rows with English and Spanish for each device's name, tooltip, control labels, choice names and preset names and tooltips. Id prefix given per device. Stable device and parameter ids never change with language. |
| Plain panel first | Each device ships with a standard panel; its skin is a separate pull request. |
| Skins | The house style: dark metal frame with cut corners and screws, alien badge, wide title with the skin name under it, glowing ringed knobs, a lit recessed screen, colours from `src/StudioTheme.h`. Part of the optional Field Station pack; High contrast stays plain. |

## 3. Effects

### E1. Alien Ley Lines (`leylines`, strings `ley*`)

- **Sound and use:** play drums, noise, a vocal or a dull chord into it and a harp-like halo rings underneath,
  always in the song's key. Turns a plain drum loop into a melodic one.
- **Different because:** no current effect adds pitched ringing. Reverb smears everything; Filter and Vocoder
  do not follow the scale.
- **DSP:** 24 damped, tuned delay lines with a low-pass in the loop (string models), spread over 2 to 4 octaves
  on the project scale's notes, panned alternately. The input, high-passed, excites them; a soft limiter in
  the loop keeps them bounded. Retuning on a scale change crossfades.
- **Controls:** Ring (decay), Brightness, Low note, Span (octaves), Tuning (Project scale / Octaves / Fifths),
  Drift (slow detune), Width, Mix.
- **Presets:** *Harp Behind the Drums* (ring 1.2 s, bright, mix 30%); *Temple Floor* (ring 6 s, low, dark);
  *Fifth Gate* (Fifths, medium ring); *Frost Strings* (high, bright, drift on).
- **Skin:** a map screen with glowing lines between stones; a line lights as its string rings.
- **Engine:** no MIDI. Needs the scale set. Tail = ring time (cap 30 s). CPU low (24 short delays); under 1 MB.

### E2. Alien Vortex (`vortex`, strings `vortex*`)

- **Sound and use:** a sweep that keeps climbing or sinking and never arrives. Build-ups, breakdowns, dreamy
  guitar and pads.
- **Different because:** Phaser, Flanger and Auto Filter sweep up and back. This only goes one way, forever.
- **DSP:** 8 band-pass or notch filters spaced an octave apart, all moving in one direction; each fades in at
  one end of the range and out at the other (a bell-shaped loudness curve), so the wrap is not heard. Optional
  short feedback echo whose repeats enter the sweep again.
- **Controls:** Direction (Up / Down), Speed (free Hz or synced 1 to 32 bars), Shape (Peaks / Notches), Focus
  (width), Spiral (echo feedback), Stereo offset, Mix.
- **Presets:** *Endless Lift* (up, 8 bars); *Falling In* (down, 4 bars, spiral 50%); *Slow Orbit* (notches,
  free, very slow); *Saucer Spin* (fast, wide offset).
- **Skin:** a tunnel of rings on the screen flowing inward or outward at the set speed.
- **Engine:** no MIDI; tempo sync locked to song position. Short tail (spiral echo only). CPU low; under 1 MB.

### E3. Alien Premonition (`premonition`, strings `premonition*`)

- **Sound and use:** what you just sang or played comes back backwards, swelling up into the next beat, as if
  the song knew it was coming. Vocals, snares, piano phrases, transitions.
- **Different because:** Delay and Echo repeat forwards; Beat Repeat loops forwards in place. Nothing plays
  audio backwards live.
- **DSP:** record into a ring buffer in grid-length slices; play the previous slice reversed, with a rising
  envelope and short crossfades, timed to end on the grid line. Optional second reversed layer an octave up,
  and feedback for stacked swells.
- **Controls:** Length (1/8 to 2 bars), Swell (envelope curve), Octave (amount), Feedback, Tone, Duck (lower
  the swell while you play), Mix.
- **Presets:** *Breath Before* (1/2 bar, vocal); *Snare Omen* (1/4, sharp swell); *Tides* (2 bars, feedback
  40%); *Star Echo* (octave 60%, 1 bar).
- **Skin:** a waveform screen read by a hand sweeping anticlockwise, with a countdown ring to the beat.
- **Engine:** tempo and song position. A transport jump or loop clears the slice. Tail = 2 slices plus
  feedback. CPU low; about 6 MB at 48 kHz, 25 MB at 192 kHz (longest slice capped at 16 s).

### E4. Alien Doppelganger (`doppelganger`, strings `doppel*`)

- **Sound and use:** one voice or lead becomes a small ghostly choir harmonising in key, each singer slightly
  late and adrift. Hooks, choruses, solo lines.
- **Different because:** Pitch Correct moves your note; Grain Delay shifts by fixed semitones; Chorus detunes
  in unison. This picks harmony notes from the scale as you play.
- **DSP:** reuse the pitch tracker and delay-line shifter of `src/PitchCorrect.h`. Up to 3 voices, each a
  number of **scale steps** from the tracked note, with its own delay, slow drift, pan and tone. Unpitched or
  quiet input fades the voices out.
- **Controls:** Voice 1, 2, 3 interval (-8 to +8 scale steps, Off), Glide, Drift, Lag, Spread, Tone, Mix.
- **Presets:** *Twin from Elsewhere* (third up); *Ghost Choir* (third, fifth, octave down, wide); *Under the
  Floor* (octave and fifth down, dark); *Flicker* (heavy drift and lag).
- **Skin:** a dim figure in a lit capsule with up to three translucent copies beside it, each brightening when
  it sings.
- **Engine:** no MIDI. Monophonic input only, 70 Hz to 1 kHz (the tracker's limit; say so in the tooltip).
  Voices are about 20 ms late, as Pitch Correct's shifter is. Tail short. CPU low to medium; under 1 MB.

### E5. Alien Afterglow (`afterglow`, strings `afterglow*`)

- **Sound and use:** press Hold and the sound of that instant hangs in the air as a soft endless pad you can
  play over. Or leave it flowing, and everything leaves a long glowing blur behind it.
- **Different because:** reverbs decay; Looper replays a recording with a loop point. This freezes the tone of
  one moment with no loop.
- **DSP:** short-time Fourier transform (4096 frame, four times overlap; the same method Denoise uses with a 2048 frame).
  Keep and smooth bin loudness, advance phases with a little randomness, rebuild. Melt lets highs fade first;
  Shift transposes the held spectrum by octaves or fifths.
- **Controls:** Hold (switch), Blur (smoothing when not held), Melt, Shimmer (phase movement), Shift (-12, 0,
  +7, +12), Tilt (dark to bright), Width, Mix.
- **Presets:** *Hold the Sunset* (Hold ready, warm); *Vapour Trail* (flowing blur); *Ice Cathedral* (+12,
  bright); *Low Hum from the Hangar* (-12, dark, slow melt).
- **Skin:** an aurora screen drawn from the held spectrum; a large lit Hold button.
- **Engine:** Hold is automatable. **The held spectrum is saved with the project** (tens of kilobytes), so a
  reopened or exported project sounds the same. Stopping the transport does not release it (open question 3).
  Tail reported as 30 s, the app's limit. CPU medium (FFT); under 1 MB.

## 4. Instruments

All five go in a track's instrument slot (Session and Song) and take: notes with velocity, sustain pedal,
pitch bend (including per-note MPE bend), mod wheel, pressure, slide (CC74), all-notes-off. Channel Rack
channels and instrument layers refuse stock instruments today (open question 4). Each needs a tail equal to
its release, and freeze and export work through the existing plug-in path.

### I1. Alien Whistler (`whistler`, strings `whistler*`)

- **Sound and use:** a pure, gliding, slightly eerie lead with a breath of static; notes slur into each other.
  Melodies, sci-fi hooks, sirens and drops.
- **Different because:** the synth's leads are fixed waveforms; this is a one-voice instrument built around
  glide, vibrato and a noise "whistle" that follows the note.
- **DSP:** one sine with adjustable fold for extra colour, plus noise through a very narrow tracking band-pass.
  Legato (overlapping notes) glides; a detached note can "fall in" from above.
- **Controls:** Glide, Fall (start offset), Vibrato rate and depth, Static (noise level), Colour, Attack,
  Release, Space (built-in short echo).
- **Presets:** *Upper Atmosphere*; *Saucer Theme* (slow glide, deep vibrato); *Clean Signal*; *Lost
  Transmission* (much static).
- **Skin:** an oscilloscope screen tracing the pitch as a glowing line over a radio dial.
- **Engine:** mono with note stack. Release plus echo tail. CPU and memory very low.

### I2. Alien Starglass (`starglass`, strings `glass*`)

- **Sound and use:** wet-finger-on-crystal and singing bowls: slow bloom, gentle beating, long ring. Meditative
  beds, film cues, a magical top line.
- **Different because:** the synth's glass is **struck** and its bowing is for **strings**. This keeps rubbing
  the glass, so it swells and evolves while held.
- **DSP:** per voice, 6 pairs of slightly split resonators at bowl-like ratios, driven by a friction model (a
  soft stick-slip curve fed by rub speed). Pressure and mod wheel press harder; release lets it ring. Level
  bounded inside the loop.
- **Controls:** Rub (speed), Press, Glass (Thin / Bowl / Deep bowl), Beat (split amount), Bloom, Ring (release),
  Sparkle, Width.
- **Presets:** *Wet Fingertip*; *Bowl Circle* (deep, slow beat); *Frozen Chandelier* (thin, sparkle); *Night
  Meditation*.
- **Skin:** concentric glowing rims seen from above, rippling with level.
- **Engine:** 8 voices with stealing. Tail up to 20 s. CPU medium (about 100 resonators); under 1 MB.

### I3. Alien Sirens (`sirens`, strings `siren*`)

- **Sound and use:** wordless "aah / ooh / ee" voices, solo or choir, sliding between vowels. Chords, ethereal
  hooks, film-like swells.
- **Different because:** nothing built in sings. Vocoder needs an outside voice.
- **DSP:** per voice, a soft glottal pulse plus breath noise into 5 resonant formant filters; vowel shapes are
  our own tables, interpolated. Choir adds up to 3 detuned singers per note with separate vibrato.
- **Controls:** Vowel (continuous), Vowel motion (mod wheel / slide amount), Voice (Low / Middle / High /
  Otherworldly), Breath, Choir size, Vibrato, Attack, Release.
- **Presets:** *Distant Sirens*; *Cathedral Visitors*; *Solo Envoy*; *Whisper Swarm* (mostly breath).
- **Skin:** a vowel map on the screen with a glowing dot, and faint singer silhouettes that multiply with Choir.
- **Engine:** 8 notes. MPE slide morphs each note's vowel. CPU medium; under 1 MB.

### I4. Alien Orrery (`orrery`, strings `orrery*`)

- **Sound and use:** hold one chord and get a music-box sky: several "planets" circle at their own speeds and
  chime a chord tone each time they pass, in time with the song, lining up again every few bars.
- **Different because:** the arpeggiator steps through notes in order. This layers independent cycles with its
  own bell voice, giving polyrhythms that keep changing.
- **DSP:** up to 7 planets with periods in simple tempo ratios; each crossing triggers a small FM or modal bell
  on a note from the held chord, spread upward in octaves. Planet position is computed from the song position,
  so it is repeatable.
- **Controls:** Planets (1 to 7), Orbit length (1/2 to 8 bars), Ratios (Simple / Wide / Comet), Octaves, Bell
  (soft to metallic), Ring, Gravity (nearer planets louder), Width.
- **Presets:** *Music Box Sky*; *Slow Gas Giants*; *Comet Shower* (fast, high); *Moon Phases* (3 planets).
- **Skin:** a brass-and-glow orrery on the screen; each planet flashes as it chimes.
- **Engine:** tempo and song position; keeps time free-running when stopped, so keys can audition it. A loop
  jump must not double a chime. 48 bell voices with stealing. CPU medium; under 1 MB.

### I5. Alien Deep Field (`deepfield`, strings `deep*`)

- **Sound and use:** a huge slow pad that is never the same twice within a note: overtones drift, cluster and
  spread. Ambient beds, intros, under vocals.
- **Different because:** the synth's additive and wavetable pads move as one; here each partial wanders alone.
- **DSP:** per voice, 32 sine partials in two stereo groups; each has a slow seeded random walk in level, pitch
  and pan. Gravity pulls partials toward harmonic or chord intervals; Tide is a tempo-synced swell.
- **Controls:** Drift, Gravity, Brightness, Cluster, Tide (depth and length), Attack, Release, Width.
- **Presets:** *Deep Field*; *Slow Galaxy* (tide 8 bars); *Dust Cloud* (low gravity, hazy); *Bright Nursery*.
- **Skin:** a starfield whose points are the partials, brightening with their level.
- **Engine:** 6 voices (192 partials). Tail up to 15 s. CPU medium to high, the heaviest of the ten; under 1 MB.

## 5. Build items (one session and one pull request each)

| Order | Item | Content | Depends on |
|---|---|---|---|
| 1 | **G1. Device groundwork** | `src/devices/` layout and registration; shared helpers for tempo and song position, scale steps (including the root note, not stored for effects today), seeded random and smoothing; a generic "all devices" test harness; update the fixed count in `StockEffectsTests` | Plan approval |
| 2 | **G2. Instrument groundwork** | Stock instrument base (output only, MIDI in), voice allocator, sustain, bend, MPE, pressure, panic; presets for stock instruments (`PluginPresetCommands.h`, `PluginPanel.h`, preset tables); standard instrument panel. Proven with a test-only instrument | G1 |
| 3 | E1 Ley Lines | DSP, controls, presets, strings, manual, tests | G1 |
| 4 | I1 Whistler | same, first real instrument | G2 |
| 5 | E2 Vortex | same | G1 |
| 6 | I2 Starglass | same | G2 |
| 7 | E3 Premonition | same | G1 |
| 8 | I4 Orrery | same | G2 |
| 9 | E4 Doppelganger | same | G1 |
| 10 | I3 Sirens | same | G2 |
| 11 | E5 Afterglow | same, plus saving the held spectrum | G1 |
| 12 | I5 Deep Field | same | G2 |
| 13+ | **K. Skins** | One pull request per device, after its sound is approved | that device |

The order puts the simplest and most striking first, alternating effect and instrument, so there is something
to listen to early. Every item adds lines to the catalog, `UiLocale.h` and the manual, so run at most two at a
time and have the later one merge `origin/main` first. Each item adds one `docs/changes/` note.

## 6. Tests

**G1 and G2:** helper unit tests; test-only instrument covering voice stealing, sustain, bend, MPE, all-notes-off
with no stuck notes, state round trip, preset apply and Undo.

**Every device** (in a new `StockDevicesTests`, plus the existing catalogue loops):

- output stays finite and under a peak bound at extreme settings, with silence, noise and NaN input;
- sample rates 44.1 to 192 kHz and block sizes 1 to 4096;
- silence in gives silence out after the reported tail;
- no allocation in `processBlock`; reports zero latency;
- state save and reload; every parameter automatable; English and Spanish text present;
- a measured CPU time against a budget, and memory against the capacity test's budget.

**Specific:**

| Device | Extra test |
|---|---|
| Ley Lines | ringing frequencies match the scale; scale change does not click |
| Vortex | no level jump at the wrap; position follows the song |
| Premonition | output is the previous slice reversed and ends on the grid; transport jump |
| Doppelganger | a sung C in C major with +2 steps gives E; unpitched input adds nothing |
| Afterglow | held level stays steady for a minute; held state survives reload |
| Whistler | legato glides, detached notes do not; note stack |
| Starglass | self-excitation stays bounded at maximum Press |
| Sirens | formant peaks move with Vowel |
| Orrery | same chimes on two renders; none doubled or lost across a loop |
| Deep Field | two renders identical; voice limit holds |

Builds and tests run only through `tools/agent_build.sh`. Passing tests say nothing about whether a device
sounds magical: **every device needs the owner's listening check**, and each item ends with a test build and a
short list of what to try.

## 7. Risks

- **Sound quality is the real risk.** Friction (Starglass), formants (Sirens) and spectral freeze (Afterglow)
  can easily sound cheap. Expect one retuning pass per device after listening.
- **Pitch tracking** (Doppelganger) glitches on breathy or chordal input, and the two-tap shifter colours large
  intervals.
- **CPU:** several Deep Fields or Afterglows in one project add up. Measure before fixing voice counts.
- **Feedback loops** (Ley Lines, Starglass, Premonition) must be bounded or they can get dangerously loud.
- **Shared files** (catalog, `UiLocale.h`, `StockEffectEditors.h`) make parallel pull requests conflict.
- **DJ window and Plug Studio** list the effect catalogue automatically; G1 checks the five behave there.
- **Priority:** this is new scope beside the Tier 1 roadmap work; the roadmap has a large instrument collection
  in Tier 3, unscheduled.

## 8. Questions for the owner

1. Do you like the ten ideas and names? **Answered 2026-12-29: all ten approved.**
2. Should device names be translated in Spanish (existing effect names stay English)? Labels, tooltips and
   preset names are translated either way. Proposal: keep device names English, for consistency.
3. Should Afterglow's Hold keep sounding when the transport stops? Proposal: yes, until Hold is switched off.
4. Are track instrument slots enough, or must the new instruments also play in the Channel Rack and as layers?
   Proposal: track slots first; Channel Rack as a later item.
5. Is the build order right, or is there one you want to hear first?
6. Skins: after each sound is approved (proposed), or with each device?
7. Should this wait until Tier 1 is finished?

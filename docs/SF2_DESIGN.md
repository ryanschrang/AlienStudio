# SoundFont (SF2) support (T2-02)

SF2 is the one stock-instrument item T2-02 still lists as deferred. This is the plan and what part 1 delivers.

## Part 1 (this PR): `src/Sf2.h`, no JUCE, tested by `Sf2Tests`

* **Reader.** `sf2::parse` reads an .sf2 held in memory (RIFF `sfbk`: `INFO`, `sdta/smpl`, `pdta` tables phdr, pbag, pgen,
  inst, ibag, igen, shdr). Every read is bounds-checked; a truncated or damaged file, a table with the wrong size, a
  zone index out of range, or an SF3 (version 3, Ogg-compressed samples) is refused with a reason. 24-bit `sm24` data
  is ignored (the 16 high bits play). Files over 512 MiB are refused.
* **Zones.** `sf2::forEachZone(file, preset, key, velocity, visit)` resolves a note to the zones that sound: preset zone
  and global preset zone, then the instrument's zones and its global zone; key and velocity ranges; the preset's
  generators add to the instrument's except for ranges, offsets, sample choice, root key and loop mode. No allocation.
* **Player.** `sf2::Player` is 64-voice polyphonic: one voice per sounding zone, linear interpolation, tuning (root key,
  scale tuning, coarse and fine, the sample's own correction), loop modes (none, continuous, until release), sample start
  and end and loop offsets (including the coarse parts), initial attenuation, pan (equal power), velocity, and a volume
  envelope (attack, hold, decay, sustain, release; 60 dB in the stated time). Oldest voice is stolen when full.
  `render` allocates nothing.
* **Not supported, ignored without error:** modulators, filters, LFOs, effects sends, exclusive classes, the envelope's
  delay stage, key-number and velocity generators, stereo linking beyond each half panning on its own.

## Part 2a (this PR): a SoundFont plays on a Channel Rack channel

* Load a `.sf2` with the channel's "Load a sample or SoundFont" chooser (the rack's picker now lists `*.sf2`). The rack's
  decoder (`decodeRackAudioClip`, `SoundFontImport.h`) reads it into a `SessionAudioClip` with no PCM of its own that
  carries the parsed file (`soundFont`, `soundFontPreset`). Session audio and the other pickers still refuse an `.sf2`.
* No project format change: the channel's sample path is the `.sf2` file, so saving, relinking, the missing-file list and
  Undo all work as for any sample. Project load decodes it like any other rack file.
* `RackPlayer` plays it: each voice owns an 8-zone `sf2::Note`; the step's velocity picks zones and scales the level once;
  the gate releases it; the voice frees itself when the preset's own release has died away. It renders a sample at a time
  like the built-in synth voices, with no allocation on the audio thread.
* **Plays preset 0** (the first preset in the file). Choosing another preset needs a saved field: part 2b.
* Memory: the file's 16-bit samples count against Session audio memory; a file over 128 MiB is refused.

## Part 2b (done): choosing the preset

Done in this PR: field `soundFontPreset` on the channel (format 135), `SetRackChannelSoundFontPreset` with Undo/script, and a menu picker. Remaining below.

## Part 2b leftovers

1. A channel field for the preset (bank, program) is a project format bump, with the older-build refusal.
2. `SetRackChannelSoundFontPreset {channel, bank, program}` with Undo; script and command console entries.
3. A preset picker listing the file's presets (name, bank, program) in the channel's panel.
4. A SoundFont channel's piano-roll notes are not yet checked for polyphony limits beyond the 64-voice rack pool.
5. Windows listening check with a real SoundFont (yours).

## Part 2 plan as first written
### Part 2: playing it from a track

1. **Where it plugs in.** A Channel Rack instrument: a channel whose source is an SF2 preset, next to the built-in synths
   and the sample channels. The channel keeps the file path, bank and program. The audio thread holds a
   `shared_ptr<const sf2::File>` published like other decoded audio (decode off the audio thread).
2. **Project format.** A channel field (path, bank, program) is a format bump, so it needs a claim and a `formatVersion`
   change with the usual older-build refusal. Missing file on load: the channel stays, silent, with the path shown.
3. **Command and UI.** `SetRackChannelSoundFont {channel, path, bank, program}` with Undo; a preset picker listing the
   file's presets (name, bank, program) in the channel's panel; the same through the script and command console.
4. **Rendering paths.** Live playback, export, freeze and bounce all go through the channel's note path, so they get it
   for free; the offline test renders a note from a test font.
5. **Limits.** A large file stays on disk until used; sample data is shared between channels that use the same file.
6. **Licence.** The player is our own code. Individual SoundFonts have their own licences; the file picker does not bundle
   any.

## Verification

Part 1: `Sf2Tests` builds an SF2 in memory (two looping sine samples, key and velocity zones, global zone, preset tuning),
checks pitch by counting cycles, zone choice, looping, release, velocity, the voice limit, and that damaged files never
crash the parser or the player. Part 2 and everything audible needs a listening check on Windows with a real SoundFont.

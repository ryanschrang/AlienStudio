# Drum Sampler and Pad Bank

The Drum Sampler is a multi-pad sample player for drums, one-shots and sliced loops. Each track has its own kit of up to 128 pads, and each pad responds to one MIDI note. The Pad Bank is a compact performance page that plays the Drum Sampler, Session clips or an instrument from virtual or hardware pads.

## Drum Sampler overview

![The Drum Sampler, with track and pad selectors, the sample range, waveform and sixteen visible pads.](screenshots/drums.png)

Choose **More › Drums** to open the Drum Sampler. The kit shows sixteen pads at a time. Use the pad group selector to show the other groups.

| Pads | MIDI notes |
| --- | --- |
| 1–16 | 36–51 |
| 17–128 | 52–127, then 0–35 |

The default note layout for pads 1–16 matches the standard General MIDI drum range used by most pad controllers.

## Loading samples

1. Choose the **Track** and the **Pad** that you want to load.
2. Browse to a sound in the file browser and click **Load selected file**.
3. Confirm that the pad name and waveform show the new sound.
4. Click the pad, or hold **Play pad**, to audition it.
5. Choose the **MIDI input** that should play this track.
6. Save the project.

To remove a sound, select the pad and click **Clear pad**.

### Loading a whole kit

Click **Load kit...** and choose a kit to fill pads 1 to 16 with sounds from the Starter Pack:

| Kit | Sounds |
| --- | --- |
| **Acoustic** | Kick, snare, hi-hats, toms and cymbals |
| **EDM** | Big kick, snare, hi-hats, clap, shaker and crash |
| **Trap** | Kick, snare, hi-hat, 808 and snap |
| **Pop and house** | Two kicks, snare, hi-hats and clap |
| **Percussion** | Congas, bongos, agogos and shakers |

The kit replaces what is on those pads and clears the pads that it does not use. One Undo brings the old sounds back. If the track is frozen, unfreeze it first.

> **Tip:** When you test a new controller, load a known Starter Pack kick or snare first. If the Starter Pack sound plays, the controller and routing work.

## Playback modes: Gate and One-shot

Each pad plays in one of two modes:

- **One-shot** plays the whole sample, or the whole slice, after a single short hit. This is the normal mode for drums.
- **Gate** plays only while you hold the pad or key. When you release it, the sound fades out over the release time. The sound also stops at the end of the sample or slice.

To use Gate mode:

1. Select a loaded pad and open **Pad sound**.
2. Enable **Gate** and set the release time.
3. Hold the pad briefly and release it. Then hold it until the end of the sample.

> **Note:** Gate mode does not loop the sample. A sound that ends at the end of its sample or slice while you hold the pad is working correctly.

## Sample range and slicing

You can play only part of a sample, or split one sample across several pads.

1. Enter the **Start frame** and **End (exclusive)** values and click **Apply range**. The end frame is the first frame that is not played.
2. Click **Whole sample** to restore the full sample.
3. Click **Slice to 8 pads** to split the sample into eight equal slices on eight pads.
4. Click **Auto slice** to place a slice at each detected attack.
5. Audition each new pad.

## Pad sound settings

**Pad sound** contains the sound-shaping controls of the selected pad:

- **Envelope**, **filter**, **tuning**, **volume** and **pan**.
- **Velocity layers**, which play different samples for soft and hard hits. Test each layer with soft and hard strikes.
- **Choke groups**. A hit on one pad stops the other pads in the same group. Pads 3 and 4 start as a choke pair, for example for closed and open hi-hats.
- **Sends** and **insert effects** for each pad, including VST3 effects.
- **Sample stretch**, which changes the length of a pad's sample between 50% and 200%, and can keep the original length while you change the tuning.

> **Note:** The first render of a new stretch setting can pause the interface briefly. Stretching applies to samples that are loaded into memory. Long samples that stream from disk play unchanged.

## The Pad Bank

![The Pad Bank with sixteen pads and the controller Connect buttons.](screenshots/current-pad-bank.png)

Open **Devices › MIDI › Pad Bank**. Choose 4, 8, 12 or 16 pads, and select a mode:

| Mode | Function |
| --- | --- |
| **Drum samples** | Plays the Drum Sampler sounds on the selected track. Select a pad and click **Browse** to load a sample. |
| **Session clips** | Launches consecutive clip slots on the selected track. Choose a **Bank**, or click **Use selected clip** to start at the selected cell. |
| **Synth / instrument** | Plays consecutive notes starting at C4. |
| **Mouse only (drums)** | Plays the pads with the mouse only, without the hardware pad mapping. |

### Mapping hardware pads with MIDI Learn

1. Select a virtual pad.
2. Click **MIDI Learn**.
3. Strike a pad on your controller. Alien Studio stores its note and MIDI channel.
4. Click **Unmap** to remove the mapping.

The pad count, colours and learned mappings are stored on this computer. The Pad Bank shows a small performance page. Use the Drum Sampler to edit the complete kit. Chapter 11 lists the settings for supported controllers.

## Troubleshooting pads

| Symptom | What to check |
| --- | --- |
| The sound stops while the pad is held | The end frame, the slice length or a choke group |
| The sound continues after release | The pad uses **One-shot**, or the envelope release is long |
| The mouse plays the pad but the controller does not | The performance port, the **MIDI input** of the track and the controller's note mode |
| The wrong sound plays | The controller's bank, note and channel, the profile and the learned mapping |
| A processed pad is silent | Bypass the pad's insert effects and check the original sample |

If a note hangs, release the sustain pedal, stop the transport and click **Refresh** in the MIDI settings.

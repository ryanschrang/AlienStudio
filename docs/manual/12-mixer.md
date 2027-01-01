# Mixer, routing and effects

The Mixer combines all tracks into the final stereo mix. It sets the level and position of each track, routes tracks to buses and return effects, and hosts the effect chains of tracks, returns, buses and the master output.

## Mixer overview

![The Mixer, with track strips, return controls and the Master strip.](screenshots/mixer.png)

Click **Mixer** on the toolbar. Each track has a channel strip with a fader, pan control, **Mute**, **Solo**, sends and an output selector. The **Master** strip on the right controls the final output.

| Strip type | Purpose | Maximum |
| --- | --- | --- |
| Track | One instrument or audio source | 32 |
| Return | A shared effect, fed by sends | 8 (a new project has 4) |
| Bus | A group of tracks that is processed together | 8 |
| VCA | Scales the faders of the assigned tracks without passing audio | 8 |
| Master | The final stereo output | 1 |

Click **Add return** or **Add bus** to add a strip. Open **Routing** to see how tracks, buses and returns are connected.

## Levels, panning and solo

1. Set the faders so that the most important part of the mix is clear and the **Master** meter stays below 0 dB.
2. Use the pan controls to place each track in the stereo field.
3. Click **Solo** to hear one track alone, or **Mute** to silence it.

The **Solo dim** selector on the Master strip sets what happens to tracks that are not soloed: they can be muted, or lowered by 12, 18 or 24 dB. Solo dim is a monitoring setting. It does not affect exports.

### Stereo image, polarity and delay

Each track strip has controls for the stereo image and timing of the track:

- **Balance** is the normal pan mode. Click the button to change it to **Split L/R**, which places the left and right channels separately.
- **WIDTH** sets the stereo width. 0% is mono, 100% is the original width and 200% is the widest setting.
- The **Ø** button inverts the polarity of both channels.
- The track delay plays a track up to 500 ms late, or early with a negative value. Click **ms** to enter the delay in samples instead. Double-click the value to reset it. A negative delay works by holding back the other Session tracks.

### Monitor keys

The **Mono**, **Dim** and **Mute** keys on the Master strip change only what you hear from the main speakers. **Mono** lets you check the mix in mono, **Dim** lowers the speakers by 20 dB and **Mute** silences them. Meters, exports, the cue output and direct hardware outputs do not change. The keys are off each time Alien Studio starts.

If your audio interface has a second pair of outputs switched on in the Audio settings, an **Alt** key appears above them. Choose the outputs your second speakers are on in the list beside it, then use **Alt** to switch between the two pairs. **Mono**, **Dim** and **Mute** act on whichever pair is playing. The list is remembered on this computer. If the second pair is not available, the main speakers play.

> **Caution:** Always clear all solo and mute buttons and listen to the full mix before you export.

### Talkback

Hold **TB** on the Master strip to speak to a performer: your audio input goes to the cue output (or the main output) and the mix is turned down while you hold it. Choose how far it is turned down beside the button. Right-click **TB** to assign it to a controller with MIDI Learn. Talkback needs an audio input device.

## Routing, buses and sends

- **Output:** Each track sends its audio to the **Master**, to a bus or to an enabled hardware output pair.
- **Buses:** Route several tracks, for example all drum tracks, to one bus to process and control them together. Buses feed the Master.
- **Sends:** A send feeds a copy of the track's audio to a return. Use returns for effects that several tracks share, such as reverb and delay.
- **VCAs:** Assign tracks to a VCA to change their levels together while keeping their balance.
- **Crossfader:** Assign tracks to side A or B of the performance crossfader to blend between two groups during a live set.

### Example: a shared reverb

1. Add a reverb to **Return A**.
2. Raise the send to Return A on a vocal or snare track.
3. Balance the return level against the track.

Send effects process a copy of the signal. Insert effects, described in the next section, process the track's signal directly.

## The FX device dock

![The FX device dock, showing an EQ and a reverb with their mix, parameter and editor controls.](screenshots/current-fx-dock.png)

Click **Show FX** to open the device dock below the editor. The dock shows the effect chain of the selected Session track. You can also choose **Master FX**, a return or a bus. The cards are shown in processing order and show which effects run in parallel.

1. Select the track or rack.
2. Click **+ FX** and choose a stock effect or a scanned plugin effect.
3. Adjust the dry/wet **Mix** and the parameters shown on the card. Each stock effect card shows two automatable parameters with live values.
4. Click **On** to bypass the effect and compare the sound with and without it.
5. Click **Editor** to open all of the effect's controls.
6. Use the arrow buttons to move the effect earlier or later in the chain. Click **Remove** to delete it.

The order of effects changes the sound. For example, distortion before a reverb sounds different from distortion after it. The dock and the **Plugins** workspace edit the same effect chains.

### Parallel chains

A rack can split its signal into parallel chains, process each one with different effects and mix the results. Choose **More › Plugins**, select the rack and click **Chains...**.

| Choice | What each chain receives |
| --- | --- |
| **No parallel chains (series)** | All effects run one after another |
| **2 parallel chains** to **4 parallel chains** | A copy of the full signal |
| **Mid / Side chains (2)** | The centre of the stereo image, and the sides |
| **Frequency split** | One frequency band each, with 2 to 4 bands. Set the upper edge of each band in the same menu. |

To move an effect to another chain, select it and choose **Move FX n to chain**. Each chain has a level, a pan position and a mute. **Chain selector** plays one chain at a time or blends between neighbouring chains.

### The Patcher

![The Patcher view. The input feeds an EQ and a reverb in series, and a delay beside them at a lower level.](screenshots/patcher-view.png)

The **Patcher** connects the effects of a rack freely. The rack input, each effect and the rack output are boxes, and you draw the cables between them.

1. Choose **Chains... › Patcher › Patcher off (turn on)**. The effects start connected one after another.
2. Click **Chains...** again and choose **Show the Patcher view...**.
3. Drag from one box to another to connect them.
4. Click a cable to select it, and press `Delete` to remove it.
5. Right-click a cable to set its level, from -12 dB to +12 dB. A level other than 0 dB is shown on the cable.

Each change is one undo step. Connections that would create a feedback loop are refused. An effect that you add while the Patcher is on starts without cables, so connect it before you expect to hear it. The view grows as you connect more effects in a row. A chain that is too long for it can be scrolled, and it also scrolls when you drag a cable to its edge.

You can also edit the connections in the **Chains...** menu, which lists every connection while the Patcher is on. The Patcher is available for racks of effects, not for Channel Rack channels.

### Effects after the fader

The effects of a track normally run before its fader. To run the last effects of a track after the fader and pan, select the first of them and choose **Chains... › Run FX n and after post-fader**. To return to the normal order, choose **Run every FX pre-fader**. Post-fader effects are available on tracks only, and not together with parallel chains.

## Stock effects

Alien Studio includes the following stock effects. Each effect has a full editor, and its main parameters can be automated.

| Category | Effects |
| --- | --- |
| Equalisation and filters | **Alien EQ** (four bands with shelves and bells), **Alien Filter** (low-pass, high-pass, band-pass and notch, 12 or 24 dB/oct), **Alien Auto Filter** (filter with an LFO), **Alien Vocoder** (shapes one sound with another, see below) |
| Dynamics | **Alien Compressor**, **Alien Multiband Compressor** (three bands), **Alien Gate** (can be keyed from another track), **Alien Limiter** (look-ahead peak limiter), **Alien Transient Shaper**, **Alien De-Esser**, **Alien Soft Clipper**, **Alien Drum Bus** (drive, compression, transients and low-end boost in one effect), **Alien Denoise** (learns a steady noise and takes it out, see below) |
| Distortion and character | **Alien Saturator** (soft, warm or hard), **Alien Overdrive**, **Alien Cabinet/Amp**, **Alien Bit Crusher**, **Alien Vinyl** (wow, flutter and crackle) |
| Space and time | **Alien Reverb**, **Alien Convolution Reverb**, **Alien Delay** (tempo sync and ping-pong), **Alien Echo** (filtered, modulated repeats with stereo spread), **Alien Grain Delay**, **Alien Beat Repeat**, **Alien Looper** (four loops, see below), **Alien Ley Lines** (strings tuned to the project scale, see below), **Alien Premonition** (reversed swells on the beat, see below), **Alien Afterglow** (holds a moment of sound, see below) |
| Modulation | **Alien Chorus**, **Alien Phaser**, **Alien Flanger**, **Alien Auto Pan**, **Alien Ring Modulator**, **Alien Frequency Shifter** (moves every frequency by the same number of hertz), **Alien Vortex** (a sweep that only goes one way, see below) |
| Pitch and stereo | **Alien Pitch Correct** (pulls a monophonic voice to a key and scale), **Alien Doppelganger** (harmony voices in the project scale, see below), **Alien Stereo Imager**, **Alien Utility** (gain, balance, width, mono and polarity) |
| Hardware | **External Audio Effect** (sends the chain to outboard gear and returns it with delay compensation), **External Instrument** (plays a hardware synth through MIDI and returns its audio) |

### Using the Alien Vocoder

A vocoder gives one sound (the carrier) the changing tone of another (the modulator), for example to make a synth speak.

1. Add the **Alien Vocoder** to the track that plays the carrier, such as a sustained synth chord.
2. In the **Plugins** workspace, set the effect's sidechain input to the track that carries the voice.
3. Play both tracks. **Bands** sets how much detail of the voice comes through. **Formant** moves its tone colour up or down.

### Using Alien Ley Lines

**Alien Ley Lines** puts up to 24 tuned strings behind a track. Drums, noise, a voice or a dull chord ring them, always in the project scale. Set a scale for the project first; without one, the strings are tuned to every semitone.

**Ring** sets how long the strings sound, **Brightness** their tone, **Low note** and **Span** the range they cover. **Tuning** chooses the project scale, only the root in octaves, or root and fifths. **Drift** detunes the strings slowly and **Width** spreads them left and right. The effect adds no delay to the dry sound.

### Using Alien Vortex

**Alien Vortex** sweeps a sound up, or down, without ever reaching the end. **Direction** picks which way. With **Sync** set to a number of bars the sweep follows the song; one turn moves it one octave. Set **Sync** to **Free** to use **Speed** instead.

**Shape** chooses bright peaks or hollow notches and **Focus** how narrow they are. **Spiral** feeds an echo back into the sweep and **Stereo offset** puts the right side ahead of the left.

### Using Alien Premonition

**Alien Premonition** plays the last stretch of your track backwards, so it swells up and ends exactly on the next grid line. **Length** sets that stretch, from an eighth note to two bars (at most sixteen seconds, which is two bars at 30 BPM; a longer one is halved). Nothing is heard until one whole stretch has played.

**Swell** shapes the rise, **Octave** adds a second reversed layer an octave up, **Feedback** stacks swells, **Tone** darkens them and **Duck** lowers them while you play. Moving the playhead or looping clears what was recorded.

### Using Alien Doppelganger

**Alien Doppelganger** adds up to three voices that sing along with a voice or lead. Each **Voice** is a number of steps of the project scale above or below the note you play, so +2 is a third; without a scale the steps are semitones. The menu names each one, such as **+4 (major third up)** in semitones, or **+2 (minor or major third up)** in a scale, where the quality depends on the note you play. It follows one note at a time, from 70 Hz to 1 kHz, and stays silent on chords, noise and very quiet sound.

**Glide** smooths the voices' jumps, **Drift** and **Lag** make them unsteady and late, **Spread** and **Tone** place and colour them. The voices are about 20 ms late; your own sound is not delayed.

### Using Alien Afterglow

**Alien Afterglow** keeps the tone of a moment sounding. Switch **Hold** on while the sound you want is playing: it hangs on until you switch **Hold** off, also when the transport is stopped. With **Hold** off, **Blur** leaves a soft trail behind everything.

**Melt** lets the high notes of a held sound fade first, **Shimmer** keeps it moving, **Shift** transposes it, **Tilt** makes it darker or brighter and **Width** spreads it. The project saves what is held. **Hold** can be automated.

### Using Alien Denoise

**Alien Denoise** takes out a steady noise, such as hiss, hum or a fan. It must hear the noise on its own first.

1. Add **Alien Denoise** to the track, before effects that change the level, such as a compressor.
2. Click **Learn noise** and play a part that holds only the noise. About one second is enough.
3. Click **Stop learning** before the music starts. The effect now takes that noise out.
4. Raise **Amount** if some noise is left. Lower it if the sound turns watery. **Reduction** limits how far the noise is turned down.

Switch on **Noise only** to hear what is being taken away. If you can hear music in it, lower **Amount**. **Forget** drops the learned noise.

The project saves the learned noise. The effect delays the sound by 2,048 samples (about 43 ms at 48 kHz). Alien Studio lines up the other tracks, but do not monitor a live input through it.

> **Note:** Do not learn while music plays. The effect then treats the music as noise and takes it out.

### Using the Alien Looper

The **Alien Looper** records up to four loops from the signal that reaches it.

1. Add the **Alien Looper** to a track with a live input or an instrument, and open its editor.
2. Click **Record** on a lane to start recording. Click it again to close the loop, and again to overdub.
3. Use **Undo** to remove the last overdub, **Mute** to silence a lane and **Clear** to empty it. **Stop all** stops every lane.

Each loop can be up to 30 seconds long. **Feedback** sets how much of the loop remains on each pass, and **Dry** sets the level of the direct signal. The loops are saved in the project. A lane that is too long to save shows a message. You can assign the buttons with MIDI Learn to a footswitch that sends control changes and springs back when you release it.

## Macros and modulation

Rack macros control several device parameters with one knob. Map the parameters to a macro, then turn the macro or automate it in the Song workspace.

Each macro can also move by itself. In the **Plugins** workspace, click a macro's name to open its menu.

| Source | What moves the macro |
| --- | --- |
| **LFO** | A repeating wave, free-running or **Synced to the tempo** |
| **Envelope follower** | The level of a track, a return or the Master |
| **Note envelope** | An attack, decay, sustain and release that starts with each note on a chosen Session track |
| **Shaper** | A pattern of steps that repeats in time with the tempo, with **Depth** and **Smoothing** |
| **Formula** | A calculation that changes the macro's value, from a preset or typed with **Write a formula...** |

To move a single parameter without mapping it first, choose **Move one parameter with the LFO** or **Move one parameter with a follower**. You can also move a control in a plugin's window, open the variations menu beside the macros and choose **Modulate**. Alien Studio attaches a free macro to that control.

A free-running LFO can run fast enough to change the tone of a sound. In the macro menu, open **LFO** and choose **Audio rate**. The **Rate** list then goes up to 1000 Hz. Each plugin decides how smoothly it takes such fast changes, and they use more processing power. **Audio rate** is not used while the LFO is **Synced to the tempo**.

An envelope follower turns the level of an audio signal into a modulation source. In the macro menu, open **Envelope follower** and choose the track with **Follow track**, or a return or the Master with **Follow return or master**. Then choose a **Response curve** (five shapes, from Square to Square root) and a **Threshold** (Off, 5%, 10%, 25% or 50%). Play an audio loop and listen to the modulation.

## Linked parameters

A track folder can link the parameters of its tracks. When you change a plugin parameter on one track in the folder, the same parameter changes on the matching plugin of every linked track. Automation, bypass, presets and controller mappings stay independent.

## Collapsed folders

When a track folder is collapsed in the Song view, the Mixer shows only the folder's first track and the other strips fold away. Those tracks keep playing. Expand the folder and the strips come back.

## CPU and latency readouts

When a track uses a plugin, its Mixer strip shows the track's share of the CPU load and the delay that its plugins add, in milliseconds. Click the readout to list the load of each plugin on the track, highest first. Use these readouts to find tracks to freeze (see Section 13.8).

## Mastering

Choose **More... › Plugins**, then set the destination to **Master FX**. The panel shows the tools for finishing a mix.

### Meters

- **Loudness** shows the Master output in LUFS: **M** (momentary), **S** (short-term) and **I** (integrated, since the last reset).
- **Stereo** shows correlation, width and balance. A correlation below zero means that parts of the mix cancel when played in mono.
- The spectrum shows the frequency balance of the Master output.

### The mastering assistant

1. Choose a target: a style with its loudness in LUFS, a custom loudness, or **Match the reference track**.
2. Choose a **Strength**. **Light** moves the EQ less and closes half of the loudness gap. **Strong** moves the EQ more.
3. Choose a **Compressor** character: **Gentle**, **Transparent** or **Punch**.
4. Click **Analyse and master**. Alien Studio renders the Song and adds a Mastering EQ, Mastering compressor and Mastering limiter to Master FX.

Running it again replaces those three effects instead of adding more. If you rename one, it stays. One undo step removes the change.

The targets are starting points. Listen, and adjust the effects by ear.

### Reference track

Click **Reference...** to load a finished song to compare with. **Hear reference** switches between it and your mix. Under **Reference level** you can match it to your mix's loudness, match it to the mastering target, or play it as it is. **Compare without FX** lets you hear your mix without Master FX at matched loudness.

The project saves the target, strength, compressor character, reference level and the reference file's location. It does not copy the reference file, and neither does **Save portable**.

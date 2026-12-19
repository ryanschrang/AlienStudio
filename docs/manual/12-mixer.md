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

> **Caution:** Always clear all solo and mute buttons and listen to the full mix before you export.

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
2. Click **+ FX** and choose a stock effect or a scanned VST3 effect.
3. Adjust the dry/wet **Mix** and the parameters shown on the card. Each stock effect card shows two automatable parameters with live values.
4. Click **On** to bypass the effect and compare the sound with and without it.
5. Click **Editor** to open all of the effect's controls.
6. Use the arrow buttons to move the effect earlier or later in the chain. Click **Remove** to delete it.

The order of effects changes the sound. For example, distortion before a reverb sounds different from distortion after it. The dock and the **Plugins** workspace edit the same effect chains.

## Stock effects

Alien Studio includes the following stock effects. Each effect has a full editor, and its main parameters can be automated.

| Category | Effects |
| --- | --- |
| Equalisation and filters | **Alien EQ** (four bands with shelves and bells), **Alien Filter** (low-pass, high-pass, band-pass and notch, 12 or 24 dB/oct), **Alien Auto Filter** (filter with an LFO) |
| Dynamics | **Alien Compressor**, **Alien Multiband Compressor** (three bands), **Alien Gate** (can be keyed from another track), **Alien Limiter** (look-ahead peak limiter), **Alien Transient Shaper**, **Alien De-Esser**, **Alien Soft Clipper** |
| Distortion and character | **Alien Saturator** (soft, warm or hard), **Alien Overdrive**, **Alien Cabinet/Amp**, **Alien Bit Crusher**, **Alien Vinyl** (wow, flutter and crackle) |
| Space and time | **Alien Reverb**, **Alien Convolution Reverb**, **Alien Delay** (tempo sync and ping-pong), **Alien Grain Delay**, **Alien Beat Repeat** |
| Modulation | **Alien Chorus**, **Alien Phaser**, **Alien Flanger**, **Alien Auto Pan**, **Alien Ring Modulator** |
| Pitch and stereo | **Alien Pitch Correct** (pulls a monophonic voice to a key and scale), **Alien Stereo Imager**, **Alien Utility** (gain, balance, width, mono and polarity) |
| Hardware | **External Audio Effect** (sends the chain to outboard gear and returns it with delay compensation), **External Instrument** (plays a hardware synth through MIDI and returns its audio) |

## Macros and modulation

Rack macros control several device parameters with one knob. Map the parameters to a macro, then turn the macro or automate it in the Song workspace.

An envelope follower turns the level of an audio signal into a modulation source. In the rack macro menu, choose a **Response curve** (five shapes, from Square to Square root) and a **Threshold** (Off, 5%, 10%, 25% or 50%). Play an audio loop and listen to the modulation.

## Linked parameters

A track folder can link the parameters of its tracks. When you change a plugin parameter on one track in the folder, the same parameter changes on the matching plugin of every linked track. Automation, bypass, presets and controller mappings stay independent.

## CPU and latency readouts

When a track uses a plugin, its Mixer strip shows the track's share of the CPU load and the delay that its plugins add, in milliseconds. Use these readouts to find tracks to freeze (see Section 13.6).

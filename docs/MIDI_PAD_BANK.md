# MIDI Pad Bank

Open **Devices > MIDI > Pad Bank**. Choose **Session clips**, **Drum samples**, or **Synth / instrument**, then click a pad to play it.

- **Session clips** uses consecutive slots on the selected track. Choose **Use selected clip** to put the selected slot on Pad 1, or choose a **Bank** to jump to a page of slots. Launching a populated slot switches the transport to Session playback.
- **Drum samples** plays the selected track's drum pads. Select a pad and use **Browse** to load a sample. In clip mode, **Browse** loads audio into an empty Session slot.
- **Synth / instrument** auditions the selected track's instrument with short notes starting at C4. Each pad is one semitone higher.
- **Pads per bank** offers 4, 8, 12, or 16 pads. The size, pad colours, and learned notes are kept locally.

## Akai MPK mini IV

1. Choose **Connect Mini IV** in the Pad Bank. It opens the performance MIDI port. On Windows this is usually named **MPK mini IV**. Akai lists the performance and DAW control ports separately. [Akai MPK mini IV port guide](https://support.akaipro.com/en/support/solutions/articles/69000872348-mpk-mini-iv-frequently-asked-questions)
2. Set the hardware pads to send **notes**. The automatic mapping recognizes channel 10, notes 36–51, on the MPK mini IV performance port. Choose **16 pads** to use both groups of eight.
3. If your hardware program sends different notes or uses another channel, click the desired on-screen pad, choose **MIDI Learn**, then tap the hardware pad. Learn takes priority over the automatic layout.

For clip launch, choose **Session clips**, select a populated slot in Session, and click **Use selected clip**. Tap the first mapped hardware pad. Use the on-screen pad to check the clip and track independently of the hardware mapping.
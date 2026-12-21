roadmap-id: T2-02
roadmap: T2-02 SF2 SoundFont preset choice (part 2b)

A channel playing an `.sf2` chooses its preset from the channel menu ("SoundFont preset", bank:program shown). New command
`SetRackChannelSoundFontPreset {channel, preset}` (Undo, Preview, script, describe), saved as `soundFontPreset` on the channel
in project format 135 (older builds refuse a 135 project; a channel on the first preset writes nothing). A preset the file lacks
is silent and the picker still lists the real ones. Windows listening check with a real SoundFont is yours.

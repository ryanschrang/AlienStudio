roadmap-id: T2-02
roadmap: T2-02 SF2 SoundFont plays on a Channel Rack channel (part 2a)

A channel can load a `.sf2` with the rack's sample chooser and play its first preset: `SoundFontImport.h` reads the file into a
clip that carries it (`SessionAudioClip::soundFont`), and `RackPlayer` plays it through an 8-zone `sf2::Note` per voice
(velocity picks zones, gate releases, the preset's own release frees the voice). No project format change; the sample path is
the file. Choosing another preset (format bump, command, picker) is part 2b. RackEngineTests and AudioClipImportTests cover it;
needs a Windows listening check with a real SoundFont.

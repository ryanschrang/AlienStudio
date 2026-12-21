roadmap-id: T2-02
roadmap: T2-02 SF2 SoundFont reader and polyphonic player (part 1)

Adds `src/Sf2.h`: an SF2 parser and a 64-voice player (looping, volume envelope, key and velocity zones, tuning, pan),
with `Sf2Tests` and `docs/SF2_DESIGN.md`. It is not wired to a track yet (part 2: a channel instrument, a project field and
a preset picker). Grain Delay and Beat Repeat are already implemented; SF2 is the last deferred T2-02 item.

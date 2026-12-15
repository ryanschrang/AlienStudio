# PARITY-25: a rack holds up to 32 FX instead of 8 (project format 103).
roadmap-id: T2-02
roadmap: every track, bus, return and master rack now takes up to 32 FX instead of 8 (PARITY-25; format 103: FX 9 to 32 are bound and reported as slots 23 to 46 after the layers' own FX, so the slot numbers older projects, automation lanes and macro targets use do not change; an older build refuses a project that has more than eight FX in a rack; the host Dry/Wet mix per slot was already saved with each effect (`hostWet`) and with rack presets; Windows listening and CPU checks with a long chain pending)

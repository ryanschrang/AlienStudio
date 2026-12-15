# Audio output fallback: when the default or saved output cannot be opened at startup, Alien Studio tries the other output devices instead of starting silent (no format change).
checklist-id: REC-02
checklist: Startup output fallback: if the default or saved audio output cannot be opened, the other output devices are tried (current driver first, then others) and the first that opens is used with a status-bar note; if none opens the existing error shows. Ordering and selection are tested (AudioOutputFallbackTests); opening real devices is not tested.

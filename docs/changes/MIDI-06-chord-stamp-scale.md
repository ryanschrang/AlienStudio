# MIDI-06: Chord Stamp follows the project scale

The Chord Stamp tool in the Piano Roll has a **Chord from scale** switch. With it on, the stamped chord's quality is the triad the project scale gives the Root note, stacking thirds inside the scale: in C major, C is major, D minor, E minor, F major, G major, A minor and B diminished; in A harmonic minor, C is augmented. The Root must be a note of the scale, or the stamp is refused with a message and no history. The switch is offered once a seven-note project scale is defined (major, natural, harmonic and melodic minor, dorian, mixolydian) and is off, and disabled, otherwise. It is off when Use Song chord is on (the Song chord wins). Preview follows it.

- `scaleChordType(scale, pitch)` in `src/PianoRollChordStamp.h` is the pure rule.
- The editor's `resolvedChordSettings()` applies it; the Chord type drop-down is disabled while the switch is on.
- Nothing is saved: the switch is a panel setting, like Use Song chord. No format change.

Generators still not using the project scale: Bass line (its notes come from the Song chord's root and fifth, which are chord tones by definition).

## Tests
`PianoRollChordStampTests` (the triads in C major, A natural and harmonic minor, D dorian; none outside the scale, with no scale, or for pentatonic, blues and chromatic scales; the octave does not matter; MIDI range) and `TypingPianoFocusTests` (offered but disabled with no project scale, enabled once one is set, D in C major stamps D F A, one Undo removes it, a root outside the scale is refused without history).

## Not verified
The panel was not looked at in the running app and not listened to.

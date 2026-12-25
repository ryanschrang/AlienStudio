# Chord assistant: the idea board (INTEL-01)

## Context

Alien Studio has two unconnected chord helpers: text suggestions in the chord strip's right-click menu
(`src/ChordSuggest.h`), and **Tools > Chord assistant**, which asks Claude or OpenAI for one progression
using your own paid key (`src/AssistantPanel.h`). You can't hear either before adding it, you can't keep
some chords and change others, the online one never sees your melody, and without a key the window does
nothing.

Goal: one window where you **hear it first, keep what you like, change the rest**, with or without a key.

Ideas borrowed from other products (the design and code here are original): Hookpad's safe-to-adventurous
grouping and "why this chord", Scaler's smooth voice movement, Cubase's click-to-hear, FL Studio's locks.

## What you will see

```
CHORD ASSISTANT            Key: A minor (read from your chords)
Part [Verse]  Mood [Dreamy]  Length [8 bars]   Start [bar 9]   Hear on [Track 2]

SAFE     > | Am  | F     | C   | G  |     [Add to song]
COLOUR   > | Am9 | Fmaj7 | Dm7 | E7 |     [Add to song]
BOLD     > | Am  | Bb    | F   | E7 |     [Add to song]
ONLINE     (only after you press Ask online AI)

Selected chord: F   [Lock] [Swap v]   "Holds two of your melody notes."
[More ideas]   [Ask online AI]   [Settings]
```

- The three rows appear at once, with no key and nothing sent anywhere. They come from built-in music
  rules, not from an AI model.
- Click a chord to hear it. **>** plays the row. Play buttons are off while the song is playing.
- **Lock** keeps a chord; **More ideas** rewrites the unlocked ones. **Swap** lists other chords for one slot.
- **Add to song** writes the row to the chord track from the start bar, replacing chords in the way, as one Undo.
- **Ask online AI** is the same optional service as today. Its answer becomes a fourth row you can hear,
  lock and add like the others.

## Goals, non-goals, anti-goals

- **Goals:** audition before adding; three contrasting ideas offline; melody-aware; lock and swap;
  plain-language reasons; smooth voicings.
- **Not in this version:** chat, slash chords or saved inversions (would change the project format),
  rhythm patterns, key changes, guitar shapes. The right-click suggestions stay as they are.
- **Would be a failure if:** it looks cluttered, sends anything without a button press, leaves a note
  hanging, or changes the song before Add to song.

## Approaches considered

1. **Idea board in the existing window** (picked): best for comparing whole progressions; separate from the timeline.
2. Ghost chords on the chord strip: faster while arranging, poor for comparing progressions.
3. Chat with the AI: most flexible, but needs a paid key, costs per message and does nothing offline.

## Design

**1. Idea engine** — new `src/ChordIdeas.h`, pure and deterministic.
- Input: key (`suggestKey`), earlier chords, melody pitch classes per bar, part, mood, length, take number, locked chords.
- Output: Safe, Colour and Bold rows of `{bar, bars, root, quality, reason}`, plus alternatives per slot.
- Safe = key triads; Colour = sevenths, suspensions, sixths; Bold = borrowed chords, secondary dominants, tritone substitutes.
- Melody fit weighs heaviest. Part shapes the ends (a chorus starts at home, a verse ends leading onward).
  Mood tilts the weights toward major or minor, never changes the key.
- Reuse `suggestNextChords` / `suggestReplacements` scoring in `src/ChordSuggest.h`.
- One chord per bar; at length 16 the rows wrap.

**2. Voicing and audition**
- Move `voicing()` from `src/SessionPlayer.h` to a shared header so the board and the keys Session Player
  move between chords the same way.
- Play through the chosen track's instrument using `engine.trackAuditions` / `ToneEngine::trackAuditionEvent`,
  releasing notes on stop, on a new click, on window close and on project change
  (same idea as `src/PianoRollAudition.h`).
- Note: **Create MIDI clip** on a chord still uses root position, so that clip can sound a little different
  from the preview.

**3. Window** — rebuild `src/AssistantPanel.h` around the rows; keep Settings, key storage, "What gets
shared", cancel and error messages as they are. Extend `Panel::Host` in `src/AssistantHost.h` with
`ideas`, `play`, `stopPlaying` and `tracks`. The window grows to about 760 x 620.

**4. Online request** — `summary()` in `src/Assistant.h` adds the melody's note names per bar for the chosen
range. This is new information leaving the computer, so it shows in "What gets shared" and the manual says so.
No audio, file names or track names, as before. The reply is checked and planned by the existing
`parseReply` / `planChords`.

**5. Docs** — `docs/manual/09-song.md`, `docs/changes/INTEL-01-chord-board.md`.

**Left to the builder:** score weights, exact spacing and button styling (using `StudioTheme.h` colours).

## Order of work

Load the `cross-agent-coordination` skill, check no open PR holds INTEL-01, branch from `main`. Then,
test first at each step:
1. Idea engine and `tests/ChordIdeasTests.cpp` (add the target in CMake).
2. Shared voicing (existing Session Player tests must pass unchanged) and audition.
3. Board window; update `tests/AssistantPanelTests.h`.
4. Melody in the online request; `tests/AssistantTests.cpp`.
5. Docs, then a PR titled with INTEL-01.

On approval, this text is also saved as `docs/superpowers/specs/2026-12-24-chord-idea-board-design.md`,
then turned into a step-by-step plan.

## Verification

- **Tests:** every row is the asked length with chords the app knows; locks survive More ideas; same input
  gives same output; a melody changes the ranking; empty song and no key still give three rows; every
  note-on gets a note-off; nothing changes before Add to song; one Undo removes it; nothing is sent until
  Ask online AI is pressed.
- **Build:** one target at a time, low load; then the Release exe to `build-test\current` (ask first if it
  holds another session's test build).
- **In the app:** with a key unset, open the window on a song with a melody, play rows, lock, swap, add, undo.
- **Yours to judge:** whether the ideas sound good. Tests cannot check that. A live online request also
  needs your key and is still unverified.

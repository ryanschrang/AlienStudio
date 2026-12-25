# Chord idea board: implementation plan

> For agentic workers: use superpowers:executing-plans to implement this task by task, test first.

**Goal:** the Chord assistant window offers three playable, editable progressions offline, with the online AI as an optional fourth row.

**Architecture:** a pure idea engine (`ChordIdeas.h`), a pure note player (`ChordAudition.h`) and a shared voicing
(`VoiceLeading.h`) under the JUCE window (`AssistantPanel.h`, rows in `ChordIdeaRow.h`). `AssistantHost.h` connects the project.

**Spec:** `docs/superpowers/specs/2026-12-24-chord-idea-board-design.md`

## Global constraints

- No project format change. No new edit path: chords go in through `planChords` and one `CommandEngine` batch.
- Nothing is sent before **Ask online AI**. Nothing changes the Song before **Add to song**.
- Every note-on gets a note-off. No audio-thread code changes.
- Colours come from `StudioTheme.h`. Wording is plain, with no theory jargon.

## Review focus

- Drum clips on the timeline: their pitches are not a melody and must be ignored.
- The Song starts playing, or the track list changes, during a preview: the preview stops and releases its notes.
- Another project is opened with the window open: locks and rows from the old one go.
- The Song is shorter than the asked length: ideas still show; Add says why it cannot place them.
- An online answer has gaps or chords longer than a bar: kept chords stay where they were.

## Tasks

1. **Idea engine.** `src/ChordIdeas.h`, `tests/ChordIdeasTests.cpp`, CMake target. `chordIdea(request, kind, keep)`,
   `ideaSwaps(request, row, index, limit)`, `ideaKey`, `ideaReason`, `chordSymbol`. The usual-move tables in
   `ChordSuggest.h` move to `detail` so both use them.
2. **Voicing and player.** `src/VoiceLeading.h` (`nearestVoicing`), used by `SessionPlayer.h`; `src/ChordAudition.h`.
   Tested in `ChordIdeasTests`; `SessionPlayerTests` stay unchanged.
3. **Window.** `src/ChordIdeaRow.h`, `src/AssistantPanel.h`, `src/AssistantHost.h`, `src/MainComponent.h`,
   `tests/AssistantPanelTests.h`.
4. **Online request.** Melody by bar in `summary()`, kept chords in `composeRequest()`; `tests/AssistantTests.cpp`.
5. **Docs.** `docs/manual/09-song.md`, `docs/manual/C-specifications.md`, change note, status note.
6. **Check.** Debug build of the touched test targets, all of them passing; Release app; try it in the app.

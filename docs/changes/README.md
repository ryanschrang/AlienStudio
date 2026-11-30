# Change notes

Feature pull requests do **not** edit `docs/ROADMAP.md` or `docs/FEATURE_CHECKLIST.md`.
Those files keep one long line per workstream, so two pull requests that both edit a
row (or rows next to each other) always conflict, even when their code does not.

Instead, each feature pull request adds **one new file** here. A new file never
conflicts. From time to time a single docs-only pull request folds every note into
the roadmap and checklist with `tools/fold_change_notes.py` and deletes the notes.

## File name

`<workstream>-<short-topic>.md`, for example `T2-03-reference-track.md`. Use a name no
other open pull request uses; including the branch topic is enough.

## Format

Plain `key: value` lines. Each value is one line of text. Blank lines and lines
starting with `#` are ignored.

```
roadmap-id: T2-03
roadmap: a reference track on Master FX, matched to the target loudness (no format change, Windows listening pending)
checklist-id: FINISH-02
checklist: Reference track (T2-03): Reference... loads a WAV or MP3 ... ToneEngineTests cover it; not listened to in the app.
```

| Key | Meaning |
| --- | --- |
| `roadmap-id` | The roadmap row to extend, by its first cell (`T1-05`, `T2-03`, ...). Optional. |
| `roadmap` | Text appended to that row's **Status today** cell, after `; `. Required with `roadmap-id`. |
| `checklist-id` | The checklist row to extend, by its first cell (`RACK-01`, `FINISH-02`, ...). Optional. |
| `checklist` | Text appended to that row's last cell, after a space. Required with `checklist-id`. |

A note may name a roadmap row, a checklist row or both. Several notes may name the
same row; they are appended in file-name order.

Say what was delivered and what is still unverified, in the same plain style as the
rows: no claims of runtime behaviour from compilation alone.

## Folding

```
python tools/fold_change_notes.py --check   # validate every note; changes nothing
python tools/fold_change_notes.py           # append every note to its rows, then delete the notes
```

Fold in its own docs-only pull request, opened from an up-to-date `main`, so nothing
else edits the two files at the same time.

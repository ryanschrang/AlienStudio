# Alien Studio coding agent instructions

Alien Studio is an original, free/open-source Windows 11 DAW written in C++20 with JUCE 9 and CMake.

## Multi-agent coordination
- Before starting a workstream, load `.agents/skills/cross-agent-coordination/SKILL.md` (also symlinked under `.claude/skills/` and `.opencode/skills/`).
- Hard claim: open a draft PR whose title starts with the workstream or parity ID (see `docs/ROADMAP.md`).
- Check open PRs/issues for that ID first; do not duplicate an active hard claim.
- Soft shared state lives under `.shared-context/` (progress, decisions, advisory locks). Soft only; stale locks expected; never overrides an open PR.
- No secrets in `.shared-context/`. Soft files do not authorize overriding another agent's open PR. Cloud-agent IDs in soft status are not ownership.
- Several sessions may write code at the same time, one worktree and one claimed ID each. Local builds and test runs on the shared PC never overlap: run them through `tools/agent_build.sh` (`setup`, `build`, `test`, `run --`, `status`), which queues them one target at a time. Do not call `cmake --build` directly or copy an older helper script.
- Product build/audio/command rules: follow this file and `.opencode/skills/alien-studio/SKILL.md`.

## Development rules
- Make incremental changes in feature branches and open pull requests; do not push directly to main.
- Preserve the existing CMake configuration. The 16-step sequencer may be improved or moved into the clip editor (REQ-38); projects that use it must still open and sound the same.
- Prioritize reliable, real-time-safe audio: no blocking I/O, heap allocation, locks, or logging in audio callbacks.
- Keep MIDI/audio processing separate from the GUI. Use deterministic scheduling and explicit note-off handling.
- Add focused tests for timing, MIDI parsing, voice allocation, and DSP as functionality grows.
- Do not claim runtime functionality solely from a passing compilation.
- Keep all branding, artwork, and code original; check JUCE and other dependency licenses before releases.
- Never commit credentials, tokens, or generated build artifacts.
- Do not edit `docs/ROADMAP.md` or `docs/FEATURE_CHECKLIST.md` in a feature pull request. Add one new note file in `docs/changes/` instead (format in `docs/changes/README.md`); a separate docs-only pull request folds the notes in with `tools/fold_change_notes.py`. This keeps parallel pull requests from conflicting over the same table rows.
- When a pull request finishes, advances or retracts an item shown on the status page (a `PARITY-nn` backlog item, a `T1-nn`/`T2-nn` workstream or a checklist ID), add or replace one file `docs/status-updates/<ID>.md` (format in `docs/status-updates/README.md`). Do not edit `docs/ROADMAP_STATUS.md`, `docs/roadmap-code-status.html` or `docs/roadmap_status_overrides.json` in a feature pull request; they are generated or shared. `done` means the code and its automated tests exist; a listening or hardware check still waiting on a person does not stop it. Validate with `python tools/roadmap_status.py --check`.

- `docs/REMAINING_WORK.md` is the one list of unfinished work. When a pull request finishes something on it, delete that line; when a gap is found, add one line. Plan documents are design records, so do not rely on their status lines.

## Implementation order
1. Polyphonic synth engine: oscillators, velocity, voice stealing, ADSR, filter, and preset scaffolding.
2. MIDI input: device selection, hot-plug handling, note-on/off, velocity, sustain, and safe audio-thread delivery.
3. Drum step sequencer: 16/32/64 steps, tempo-synced transport, kick/snare/hat voices.
4. Piano roll: note creation/move/resize/delete, quantization, velocity, synchronized playback.

## Acceptance criteria
- Windows x64 Debug and Release compile in GitHub Actions.
- New logic has meaningful tests where practical.
- MIDI notes stop correctly and no stuck notes remain after transport stop/device changes.
- Playback is tempo-accurate, with no avoidable real-time thread allocations or locks.
- Pull requests include test instructions and clearly distinguish verified behavior from untested assumptions.

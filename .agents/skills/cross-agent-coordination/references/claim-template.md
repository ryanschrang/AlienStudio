# Soft claim template

Copy into `.agents/claims/<id>-<agent>.md` only when soft claims are enabled.
Use lowercase id and agent tokens in the filename, for example
`parity-02-codex.md` or `t1-06-claude.md`.

```
id: PARITY-02
title: Auto-enable default stereo audio input
agent: codex
branch: codex/parity-02-audio-input-autoenable
status: claimed
claim: draft-pr
pr: 
files: src/MainComponent.h
format-bump: none
depends-on: none
blocked-by: none
next: open draft PR, then implement default device selection
updated: 2026-12-09T19:00:00-05:00
notes: 
```

Rules:

- `id` must match the draft PR title prefix.
- `agent` is one of: `grok-build`, `codex`, `claude`, `antigravity`, or a
  human handle.
- `status` must be a value from `status-schema.md`.
- `pr` may be empty until the draft PR URL exists; fill it immediately after.
- One active soft claim file per `id`. Replace or release before another agent
  takes the ID.

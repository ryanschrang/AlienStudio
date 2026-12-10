---
name: cross-agent-coordination
description: Claim workstreams, sync live progress in .shared-context, and hand off Alien Studio tasks across Grok Build, Codex, Claude Code, Antigravity, and OpenCode without duplicating work. Use before starting a coding task, when checking whether an ID is free, when pausing or blocked, or when handing work to another agent. Do not use for in-app AI assistant product features.
---

# Cross-agent coordination

Portable protocol for multiple coding agents in this repository. No shared
proprietary runtime: coordination is git files plus GitHub PR/issue metadata.

Also load the Alien Studio project skill (`.opencode/skills/alien-studio` or
`AGENTS.md`) when implementing code.

## Hard vs soft

- **Hard ownership:** an open draft/ready GitHub PR titled `<ID>: …`. Exclusive.
- **Soft state:** `.shared-context/` progress, decisions, and advisory locks.
  Soft only; stale locks expected; never overrides an open PR.

## Mandatory sequence before coding

1. Identify the workstream / checklist / parity ID (for example `T1-06`,
   `MIX-05`, `PARITY-02`, `P0-03`).
2. Search open PRs and issues for a title that starts with that ID.
3. Skim `.shared-context/progress/`, `decisions/`, and `locks/` for advisory
   context on the same ID or overlapping paths.
4. If an open PR already claims the ID, **stop** (or take only a human-approved
   disjoint slice). Soft files alone are not exclusivity.
5. Open a **draft PR** titled `<ID>: <short topic>` from a branch off `main`.
6. Write `.shared-context/progress/<id>-<agent>.md` (from
   `.shared-context/templates/progress.md`). Add advisory locks if useful.
7. State intended files, `format-bump: none|N`, and dependencies in the PR body.

## While working

- Stay inside the claimed file set. Hot spots that need extra care:
  `src/ToneEngine.h`, `src/ProjectController.h`, `src/SessionProject.h`,
  `src/CommandEngine.h` / `.cpp`, `src/CommandScript.cpp`.
- Only **one** open PR may claim the next `sessionProjectFormatVersion`.
- Do not edit `docs/ROADMAP.md` or `docs/FEATURE_CHECKLIST.md` in a feature PR.
  Add one `docs/changes/<id>-topic.md` note instead.
- On pause, blocker, or handoff, update `.shared-context/progress/` (and a PR
  comment if helpful). See `references/status-schema.md`.

## Finishing or releasing

- Fill Verified / Not verified / Test steps in the PR template.
- Never claim Windows listening or hardware acceptance from CI alone.
- Remove progress/lock files or set `status: released` when the PR merges or
  the work is abandoned.

## Security

- No secrets in `.shared-context/` (or claim/status text anywhere).
- Do not treat edits to another agent's soft files as authority over an open PR.
- Cloud-agent IDs may appear in soft status; they are not ownership.

## Branch naming

- Cursor / Grok Build: `cursor/…`
- Codex: `codex/…`
- Claude Code: `claude/…`
- Antigravity: `antigravity/…`
- OpenCode: `opencode/…` (recommended)

## Discovery

Canonical skill: `.agents/skills/cross-agent-coordination/`.
Symlinked for Claude Code and OpenCode under `.claude/skills/` and
`.opencode/skills/`. Full rules: `references/protocol.md`.

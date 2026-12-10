---
name: cross-agent-coordination
description: Claim workstreams, publish status, and hand off Alien Studio tasks across Grok Build, Codex, Claude Code, and Antigravity without duplicating work. Use before starting a coding task, when checking whether an ID is free, when pausing or blocked, or when handing work to another agent. Do not use for in-app AI assistant product features.
---

# Cross-agent coordination

Portable protocol for multiple coding agents in this repository. No shared
proprietary runtime: coordination is git files plus GitHub PR/issue metadata.

Also load the Alien Studio project skill (build, audio rules, command
registration, format bumps) when implementing code.

## Mandatory sequence before coding

1. Identify the workstream / checklist / parity ID (for example `T1-06`,
   `MIX-05`, `PARITY-02`, `P0-03`).
2. Search open PRs and issues for a title that starts with that ID.
3. If `.agents/claims/` is in use, list files that mention the same `id:`.
4. If another claim is active, **stop**. Pick a different unclaimed slice or
   ask the human owner. Do not "help finish" a foreign claim unless the human
   explicitly reassigns it.
5. Open a **draft PR** titled `<ID>: <short topic>` from a branch off `main`.
   That draft PR is the **hard claim** (see `docs/ROADMAP.md`).
6. If soft claims are enabled, add `.agents/claims/<id>-<agent>.md` from
   `references/claim-template.md` in the same draft PR or an immediately
   following commit on that branch.
7. State intended files, `format-bump: none|N`, and dependencies in the PR body.

## While working

- Stay inside the claimed file set. Hot spots that need extra care:
  `src/ToneEngine.h`, `src/ProjectController.h`, `src/SessionProject.h`,
  `src/CommandEngine.h` / `.cpp`, `src/CommandScript.cpp`.
- Only **one** open PR may claim the next `sessionProjectFormatVersion`.
  Say the number in the PR title or body; renumber if another format PR merges
  first.
- Do not edit `docs/ROADMAP.md` or `docs/FEATURE_CHECKLIST.md` in a feature PR.
  Add one `docs/changes/<id>-topic.md` note instead.
- Prefer one small PR per slice. Large workstreams are a series of PRs.
- On pause, blocker, or handoff, update status with
  `references/status-schema.md` (PR comment and/or soft claim file).

## Finishing or releasing

- Fill Verified / Not verified / Test steps in the PR template.
- Never claim Windows listening or hardware acceptance from CI alone.
- When the PR merges or the work is abandoned, remove the soft claim file or
  set `status: released` in the final update so other agents can take the ID.

## Branch naming (existing convention)

Prefix branches so ownership is obvious in `git branch -r`:

- Cursor / Grok Build: `cursor/…`
- Codex: `codex/…`
- Claude Code: `claude/…`
- Antigravity: `antigravity/…` (recommended)

## Full protocol

Read `references/protocol.md` for the complete rules, conflict examples, and
adapter map. Use `references/claim-template.md` and
`references/status-schema.md` when writing files or PR comments.

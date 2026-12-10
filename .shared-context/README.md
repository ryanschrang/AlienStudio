# Shared context (soft coordination)

Live progress, architectural decisions, and **advisory** file locks for coding
agents (Grok Build, Codex, Claude Code, Antigravity, OpenCode). Soft only.

## Hard vs soft

| Kind | Where | Meaning |
| --- | --- | --- |
| **Hard ownership** | Open GitHub draft/ready PR titled with the workstream ID | Exclusive claim (see `docs/ROADMAP.md`) |
| **Soft state** | This directory | Advisory progress, decisions, and file hints. Stale locks are expected. Never grants exclusivity. |

If anything here disagrees with an open PR title claim, **the open PR wins**.

## Layout

```
.shared-context/
  README.md                 # this file
  SCHEMA.md                 # field reference
  progress/                 # live workstream status
  decisions/                # short architectural notes other agents should see
  locks/                    # advisory file/path intents (not mutexes)
  templates/                # copy-from templates
```

## Rules

1. No secrets, tokens, API keys, credential paths, or private machine-local paths.
2. Cloud-agent IDs may appear in soft status when useful; they are **not** ownership.
3. Do not edit another agent's soft files as authority over an open PR. You may
   refresh your own progress/locks, note that a lock looks stale, or ask the
   human owner to reassign.
4. Prefer one progress file per workstream ID: `progress/<id>-<agent>.md`.
5. Clear or mark `status: released` / remove locks when the PR merges or the
   work is abandoned.
6. Keep entries short. Link the PR for detail.

## Before coding

1. Load `.agents/skills/cross-agent-coordination/SKILL.md`.
2. Check open PRs/issues for the workstream ID (hard claim).
3. Skim `.shared-context/progress/`, `decisions/`, and `locks/` for advisory context.
4. Open the draft PR, then write/update your progress (and optional locks).

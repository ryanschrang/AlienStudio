# Cross-agent coordination protocol

## Goals

- Fewer duplicate implementations of the same workstream ID.
- Fewer surprise conflicts on shared hot files and format versions.
- Clear handoffs between Grok Build, Codex, Claude Code, Antigravity, and OpenCode.
- Works from a clone alone; no agent-vendor lock-in.

## Sources of truth

| Concern | Source of truth |
| --- | --- |
| What to build next | `docs/ROADMAP.md` order + `docs/FEATURE_CHECKLIST.md` status |
| Hard ownership of an ID | Open GitHub PR (draft or ready) titled with that ID |
| Soft progress / decisions / advisory locks | `.shared-context/` |
| Process rules | Root `AGENTS.md` + this skill |
| Product AI assistant | `docs/AI_ASSISTANT_PLAN.md` (unrelated to this protocol) |

If soft files and an open PR disagree, **the open PR wins**. Soft locks are
advisory; stale locks are expected.

## Claim lifecycle

```
unclaimed -> claimed (draft PR) -> in-progress -> blocked? -> review -> done
                                 \-> handoff -> claimed by new agent
                                 \-> released (abandoned; ID free again)
```

1. **Claim early.** Draft PR before substantial coding.
2. **One hard claim per ID.** Soft progress may note adjacent slices only when
   the human partitions files explicitly.
3. **Release on abandon.** Close the PR and clear/release soft progress and locks.

## Parallelism rules (from ROADMAP, restated for agents)

- Rows without hard dependencies may run in parallel when file sets are mostly
  disjoint.
- The second workstream to touch a shared file must merge `main` and rerun
  tests before asking for review.
- Format bumps are globally exclusive among open PRs.
- Checklist/roadmap table rows are never edited in feature PRs; use
  `docs/changes/`.

## Soft shared state (`.shared-context/`)

| Subdir | Use |
| --- | --- |
| `progress/` | Live workstream status (`<id>-<agent>.md`) |
| `decisions/` | Short architectural notes other agents should see |
| `locks/` | Advisory path intents — not mutexes |
| `templates/` | Copy-from starters |
| `SCHEMA.md` | Field reference |

Prefer updating soft files when another agent may not see GitHub UI state yet.
Keep a short PR comment for human reviewers when blocked or handing off.

## Conflict examples

| Situation | Correct action |
| --- | --- |
| Open PR `PARITY-02: …` exists | Do not start another `PARITY-02` implementation |
| Soft progress says free, draft PR exists | Treat as claimed |
| Advisory lock exists, no open PR, lock is stale | Proceed after checking open PRs; replace/remove the stale lock |
| Two agents need `CommandEngine` appends | Sequence PRs; second rebases after the first merges |
| Soft file edited to contradict an open PR | Ignore; open PR remains ownership |

## Security

- Never write secrets, API keys, tokens, credential paths, or private
  machine-local paths into `.shared-context/` or PR bodies beyond what the
  project already publishes.
- Cloud-agent IDs may appear in soft status for debugging; they are not ownership.
- Do not edit another agent's soft files as authority over an open PR. Update
  your own progress/locks; ask the human to reassign hard claims.

## Adapter map

| Agent | Skill discovery | Root pointer |
| --- | --- | --- |
| Codex | `.agents/skills/cross-agent-coordination/` | `AGENTS.md` |
| Antigravity | `.agents/skills/…` | `AGENTS.md`, thin `GEMINI.md` |
| Claude Code | `.claude/skills/cross-agent-coordination` → canonical | thin `CLAUDE.md` |
| OpenCode | `.opencode/skills/cross-agent-coordination` → canonical; keep `alien-studio` in place | — |
| Grok Build / Cursor | load canonical skill via `AGENTS.md` | `AGENTS.md` |

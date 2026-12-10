# Cross-agent coordination protocol

## Goals

- Fewer duplicate implementations of the same workstream ID.
- Fewer surprise conflicts on shared hot files and format versions.
- Clear handoffs between Grok Build, Codex, Claude Code, and Antigravity.
- Works from a clone alone; no agent-vendor lock-in.

## Sources of truth

| Concern | Source of truth |
| --- | --- |
| What to build next | `docs/ROADMAP.md` order + `docs/FEATURE_CHECKLIST.md` status |
| Hard ownership of an ID | Open GitHub PR (draft or ready) titled with that ID |
| Soft status / mailbox | `.agents/claims/` (if enabled) and/or PR comments |
| Process rules | Root `AGENTS.md` + this skill |
| Product AI assistant | `docs/AI_ASSISTANT_PLAN.md` (unrelated to this protocol) |

If soft claim text and an open PR disagree, **the open PR wins**.

## Claim lifecycle

```
unclaimed -> claimed (draft PR) -> in-progress -> blocked? -> review -> done
                                 \-> handoff -> claimed by new agent
                                 \-> released (abandoned; ID free again)
```

1. **Claim early.** Draft PR before substantial coding.
2. **One active claim per ID.** Sub-slices of the same ID must be sequenced or
   explicitly partitioned in the PR description (disjoint files).
3. **Release on abandon.** Close the PR and clear/release the soft claim.

## Parallelism rules (from ROADMAP, restated for agents)

- Rows without hard dependencies may run in parallel when file sets are mostly
  disjoint.
- The second workstream to touch a shared file must merge `main` and rerun
  tests before asking for review.
- Format bumps are globally exclusive among open PRs.
- Checklist/roadmap table rows are never edited in feature PRs; use
  `docs/changes/`.

## Status updates

Use the field list in `status-schema.md`. Prefer:

- Short PR comment when the only readers are GitHub users.
- Soft claim file update when another agent may not see GitHub UI state yet
  (offline clone, different tool).

Keep updates factual: files touched, blockers, next step, format bump.

## Conflict examples

| Situation | Correct action |
| --- | --- |
| Open PR `PARITY-02: …` exists | Do not start another `PARITY-02` implementation |
| Two agents need `CommandEngine` appends | Sequence PRs; second rebases and appends after the first merges |
| Soft claim says free, draft PR exists | Treat as claimed |
| Draft PR closed without merge | ID is free after soft claim `released` / file removed |
| Listening check still pending | Do not open a second code PR for the same ID unless the human splits a new slice |

## Security

- Never write secrets, API keys, tokens, credential manager paths, or private
  machine-local paths into claims, status files, or PR bodies beyond what the
  project already publishes.
- Do not paste private cloud-agent transcripts or access tokens into the repo.
- Agents should only create or update **their own** soft claim files unless the
  human owner explicitly reassigns the claim.

## Adapter notes

- **Codex / Antigravity:** discover this skill under `.agents/skills/`.
- **Claude Code:** expect `.claude/skills/cross-agent-coordination` (symlink)
  once adapters are approved.
- **OpenCode:** keep using `.opencode/skills/alien-studio` for product rules;
  add a coordination symlink when approved.
- **Grok Build:** follow `AGENTS.md`; load this skill when starting or
  coordinating workstreams.

# Agent coordination for Alien Studio

This directory is the **canonical, git-native** home for coding-agent skills and
optional soft claims. Codex and Antigravity load `.agents/skills/` by default.
Other agents use thin adapters (see below) or follow `AGENTS.md`.

## Layout

```
.agents/
  README.md                          # this file
  claims/                            # optional soft claims (see claims/README.md)
  skills/
    cross-agent-coordination/        # claim / status / handoff protocol
      SKILL.md
      references/
```

Build, audio-thread, command-registration, and project-format rules live in
`AGENTS.md` and (today) `.opencode/skills/alien-studio/SKILL.md`. Coordination
does not replace those rules.

## Adapters

| Agent | Discovery |
| --- | --- |
| Codex | `.agents/skills/*/SKILL.md` + root `AGENTS.md` |
| Antigravity | `.agents/skills/*/SKILL.md` + root `AGENTS.md` (optional `GEMINI.md` later) |
| Claude Code | symlink or copy under `.claude/skills/` (pending) + optional `CLAUDE.md` |
| OpenCode | `.opencode/skills/` (existing `alien-studio`; coordination symlink pending) |
| Cursor / Grok Build | root `AGENTS.md`; load this skill before claiming a workstream |

## Non-goals

- No proprietary shared runtime, bot, or RPC between agents.
- No secrets, tokens, or private host paths in claim/status files.
- Engine audio mailboxes (`RetiringMailbox`, etc.) are unrelated.

## Hard vs soft ownership

- **Hard claim:** an open GitHub PR (usually draft) whose title starts with the
  workstream or parity ID (`T1-06:…`, `PARITY-02:…`). This matches
  `docs/ROADMAP.md`.
- **Soft claim / status:** optional files under `.agents/claims/` using the
  schema in the coordination skill. Soft files never override an open PR claim.

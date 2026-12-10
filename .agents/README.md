# Agent skills for Alien Studio

Canonical, git-native home for coding-agent skills. Codex and Antigravity load
`.agents/skills/` by default. Claude Code and OpenCode discover the same skill
via symlinks under `.claude/skills/` and `.opencode/skills/`.

## Layout

```
.agents/
  README.md
  skills/
    cross-agent-coordination/   # claim / shared-context / handoff protocol
      SKILL.md
      references/

.shared-context/                # soft progress, decisions, advisory locks
.claude/skills/cross-agent-coordination -> ../../.agents/skills/cross-agent-coordination
.opencode/skills/cross-agent-coordination -> ../../.agents/skills/cross-agent-coordination
.opencode/skills/alien-studio/  # product skill (stays here; not relocated)
```

## Adapters

| Agent | Discovery |
| --- | --- |
| Codex | `.agents/skills/*/SKILL.md` + root `AGENTS.md` |
| Antigravity | `.agents/skills/*/SKILL.md` + `AGENTS.md` / thin `GEMINI.md` |
| Claude Code | `.claude/skills/` symlink + thin `CLAUDE.md` |
| OpenCode | `.opencode/skills/` (`alien-studio` + coordination symlink) |
| Cursor / Grok Build | root `AGENTS.md`; load the coordination skill before claiming work |

## Hard vs soft

- **Hard claim:** open GitHub PR titled with the workstream ID (`docs/ROADMAP.md`).
- **Soft state:** `.shared-context/` — advisory only; never overrides an open PR.

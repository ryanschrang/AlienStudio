id: TOOLS
title: Build queue stops waiting for a leftover compiler and says which one
agent: claude
branch: claude/tools-queue-idle-compiler-782592
status: in-review
pr: https://github.com/ryanschrang/AlienStudio/pull/1135
cloud-agent:
files: tools/agent_build.sh, tests/test_agent_build_idle_compiler.sh, .agents/skills/cross-agent-coordination/SKILL.md
format-bump: none
depends-on: none
blocked-by: none
next: review; not to be merged by the session that wrote it
updated: 2026-12-26
notes: sessions on older branches keep the old script until they merge main; the old script still waits for any cl/link/MSBuild process without limit

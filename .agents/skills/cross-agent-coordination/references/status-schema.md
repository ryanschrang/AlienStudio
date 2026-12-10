# Status schema

Plain `key: value` lines. Blank lines and `#` comments are ignored. Values are
single-line text.

## Required keys

| Key | Meaning |
| --- | --- |
| `id` | Workstream / parity / checklist ID (`T1-06`, `PARITY-02`, …) |
| `title` | Short human topic |
| `agent` | `grok-build`, `codex`, `claude`, `antigravity`, or human handle |
| `status` | See allowed values below |
| `updated` | ISO-8601 timestamp with offset (prefer America/New_York for humans) |

## Optional keys

| Key | Meaning |
| --- | --- |
| `branch` | Feature branch name |
| `claim` | `draft-pr`, `issue`, `soft-file`, or `none` |
| `pr` | GitHub PR URL |
| `issue` | GitHub issue URL |
| `files` | Comma-separated intended or touched paths |
| `format-bump` | `none` or the claimed `sessionProjectFormatVersion` |
| `depends-on` | IDs that must be merged first, or `none` |
| `blocked-by` | Free-text blocker, or `none` |
| `next` | Single next action |
| `notes` | Extra one-line context |

## Allowed `status` values

| Value | Meaning |
| --- | --- |
| `claimed` | Ownership taken; coding not started or just starting |
| `in-progress` | Active implementation |
| `blocked` | Waiting on human, dependency, or external check |
| `handoff` | Ready for another agent/human to continue |
| `review` | PR ready for review / CI |
| `done` | Merged or accepted |
| `released` | Abandoned; ID is free |

## Example PR comment

```
id: PARITY-02
title: Auto-enable default stereo audio input
agent: claude
branch: claude/parity-02-audio-input
status: blocked
claim: draft-pr
pr: https://github.com/ryanschrang/AlienStudio/pull/123
files: src/MainComponent.h, tests/AudioSettingsTests.cpp
format-bump: none
depends-on: none
blocked-by: need owner decision on default device when only (0,2) exists
next: resume after decision; add refusal test
updated: 2026-12-09T19:30:00-05:00
```

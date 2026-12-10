# Status schema

Used in `.shared-context/progress/` files and optional PR comments. Plain
`key: value` lines. Full shared-context fields (including decisions and locks)
are documented in `.shared-context/SCHEMA.md`.

## Required keys (progress)

| Key | Meaning |
| --- | --- |
| `id` | Workstream / parity / checklist ID |
| `title` | Short human topic |
| `agent` | `grok-build`, `codex`, `claude`, `antigravity`, `opencode`, or human handle |
| `status` | See allowed values below |
| `updated` | ISO-8601 timestamp with offset (prefer America/New_York) |

## Optional keys

| Key | Meaning |
| --- | --- |
| `branch` | Feature branch name |
| `pr` | GitHub PR URL |
| `cloud-agent` | Cloud-agent ID for soft debugging only; not ownership |
| `files` | Comma-separated intended or touched paths |
| `format-bump` | `none` or the claimed `sessionProjectFormatVersion` |
| `depends-on` | IDs that must be merged first, or `none` |
| `blocked-by` | Free-text blocker, or `none` |
| `next` | Single next action |
| `notes` | Extra one-line context |

## Allowed `status` values

| Value | Meaning |
| --- | --- |
| `claimed` | Ownership taken via draft PR; coding not started or just starting |
| `in-progress` | Active implementation |
| `blocked` | Waiting on human, dependency, or external check |
| `handoff` | Ready for another agent/human to continue |
| `review` | PR ready for review / CI |
| `done` | Merged or accepted |
| `released` | Abandoned; ID is free once the hard PR claim is closed |

## Example

```
id: PARITY-02
title: Auto-enable default stereo audio input
agent: claude
branch: claude/parity-02-audio-input
status: blocked
pr: https://github.com/ryanschrang/AlienStudio/pull/123
cloud-agent: bc-example
files: src/MainComponent.h, tests/AudioSettingsTests.cpp
format-bump: none
depends-on: none
blocked-by: need owner decision on default device when only (0,2) exists
next: resume after decision; add refusal test
updated: 2026-12-09T20:00:00-05:00
```

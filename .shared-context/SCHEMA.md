# Shared-context schema

Plain `key: value` lines (same style as `docs/changes/`). Blank lines and `#`
comments are ignored. Values are single-line text.

## Common keys

| Key | Required | Meaning |
| --- | --- | --- |
| `id` | yes (progress/locks) | Workstream / parity / checklist ID |
| `title` | recommended | Short human topic |
| `agent` | yes | `grok-build`, `codex`, `claude`, `antigravity`, `opencode`, or human handle |
| `status` | yes (progress) | See progress statuses below |
| `updated` | yes | ISO-8601 with offset (prefer America/New_York for humans) |
| `branch` | optional | Feature branch |
| `pr` | optional | GitHub PR URL |
| `cloud-agent` | optional | Cloud-agent ID for soft debugging only; not ownership |
| `files` | optional | Comma-separated paths |
| `format-bump` | optional | `none` or claimed format version |
| `depends-on` | optional | IDs or `none` |
| `blocked-by` | optional | Free text or `none` |
| `next` | optional | Single next action |
| `notes` | optional | Extra one-line context |

## Progress statuses

`claimed`, `in-progress`, `blocked`, `handoff`, `review`, `done`, `released`

## Decision files (`decisions/`)

Name: `<topic-kebab>.md` or `<id>-<topic>.md`.

| Key | Meaning |
| --- | --- |
| `topic` | Short name |
| `id` | Related workstream ID if any |
| `decision` | One-line decision |
| `agent` | Who recorded it |
| `updated` | Timestamp |
| `supersedes` | Optional older decision file name |
| `notes` | Optional context / link |

## Lock files (`locks/`) — advisory only

Name: `<path-slug>-<agent>.md` or `<id>-files-<agent>.md`.

| Key | Meaning |
| --- | --- |
| `id` | Workstream ID |
| `agent` | Who holds the advisory lock |
| `paths` | Comma-separated paths or globs being touched |
| `intent` | One-line why |
| `expires` | Optional ISO-8601 hint; treat older locks as stale |
| `updated` | Timestamp |
| `pr` | Optional PR URL |

Locks are hints to reduce accidental overlap. They are **not** mutexes. Stale
locks are expected; check the open PR and `updated`/`expires` before trusting one.

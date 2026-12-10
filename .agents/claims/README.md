# Soft claims (optional)

Soft claim files are an **optional** mailbox so agents that do not share a
vendor runtime can still see intent in a clone. They are **not** the ownership
lock.

## Ownership lock

An open GitHub pull request whose title starts with the workstream ID is the
hard claim. That rule comes from `docs/ROADMAP.md` and remains in force even
if this directory is empty.

## When to use this directory

Use soft claims when Ryan enables git soft state (see the coordination plan).
Until then, prefer draft PR titles and PR comments using the status schema in
`../skills/cross-agent-coordination/references/status-schema.md`.

## File rules

- Name: `<id>-<agent>.md` in lowercase, for example `parity-02-codex.md`.
- Content: copy `TEMPLATE.md` or the skill's `claim-template.md`.
- One active file per `id`.
- No secrets, tokens, or private machine paths.
- Remove the file or set `status: released` when the work merges or is abandoned.
- Add soft claim files on the claiming feature branch; do not push claims for
  other agents' IDs to `main` without a human request.

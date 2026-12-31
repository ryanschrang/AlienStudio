# User manual source

Edition: December 2026, describing main commit d045401b (December 31, 2026).

- [User Manual PDF](../Alien_Studio_User_Manual.pdf)
- [What's New PDF](../Alien_Studio_README.pdf), with the full merged-change register as its appendix
- [Release highlights source](../RELEASE_HIGHLIGHTS.md)
- [Full merged change register](CHANGE_REGISTER.md)

## Structure

| File | Content |
| --- | --- |
| `01-welcome.md` – `04-interface.md` | Introduction, installation and setup, quick-start tutorial, interface overview |
| `05-channel-rack.md` – `15-dj.md` | Reference chapters, one per workspace or task |
| `A-shortcuts.md` – `D-glossary.md` | Appendices: keyboard shortcuts, troubleshooting, specifications and feature status, glossary |
| `screenshots/` | Workspace captures from a Windows Release build of December 23, 2026, plus current-source renders of the Pad Bank and FX dock. The chord, session player, step grid and DJ pictures were drawn from the source of December 31, 2026. `tests/ManualScreenshots.cpp` draws them; its first lines say how to run it. The on-screen keyboard is hidden except where a figure is about playing notes |

The manual is organised by function, like the reference manual of a commercial DAW. New features go into the chapter for the workspace they belong to, not into a "recent changes" chapter. Release-by-release changes belong in `docs/RELEASE_HIGHLIGHTS.md` and the change register.

## Style guide

- Write in the second person and the present tense. Use numbered steps for procedures and bullets for options.
- Bold the exact on-screen label of every control, menu or workspace: **Song mode**, **Audio settings**. Bold terms are added to the index automatically, so do not bold ordinary emphasis.
- Write menu paths as **File › Export song...**, keeping the ellipsis that the menu shows.
- Put keyboard shortcuts in backticks: `Ctrl+S`. The build draws them as key caps. File names and paths in backticks are set in monospace.
- Use `> **Tip:**`, `> **Note:**` and `> **Caution:**` callouts sparingly. Caution is for data loss, loud audio or equipment risk.
- Refer to other parts as "Section 5.2", "Chapter 9" or "Appendix B"; the build turns these into links. Check the numbers when you add or move a `##` section.
- Do not cite pull request numbers or verification status in the chapters. Appendix C ("Feature status in this edition") is the one place for hardware and listening limitations.
- Verify every label against the source (`src/`) before you document it.

## Regenerate

Install reportlab and Pillow, then run from the repository:

    python tools/build_user_docs.py

The script uses the bundled IBM Plex fonts in `tools/fonts` (SIL Open Font License), so the output is the same on Windows, macOS and Linux. Use `--refresh-register` to regenerate the change register from the two pinned Git revisions. Review the rendered pages after every regeneration, and update the edition date and commit in the script for a new edition.

# User manual source

Edition: December 18, 2026, main 5ffeb3fe. The previous feature-summary PDF entered the repository in 5ee033b2 (October 19, 2026).

- [User Manual PDF](../Alien_Studio_User_Manual.pdf)
- [PDF README](../Alien_Studio_README.pdf)
- [Release highlights source](../RELEASE_HIGHLIGHTS.md)
- [Full merged change register](CHANGE_REGISTER.md)

The numbered chapters are the maintained Markdown source. The screenshot set contains nine clean installed-build workspace captures and two current-source component snapshots (Pad Bank and FX dock). The installed application predates the latest controls; the relevant captions identify current component examples.

## Regenerate

Install reportlab and Pillow in a Python environment, then run from the repository:

    python tools/build_user_docs.py

Use --refresh-register to regenerate the full register from the two pinned Git revisions. The generator uses Segoe UI when available on Windows, with a fallback font. Review the PDF pages after regeneration; the release date/commit and sources should be updated together for a new edition.

Verification: both PDFs have selectable text, navigable PDF outlines and linked PR/source references. The complete physical hardware and beginner playback walkthrough remains pending.

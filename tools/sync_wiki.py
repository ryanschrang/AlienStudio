"""Run python tools/sync_wiki.py PATH_TO_WIKI_CLONE to update owned chapters."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASE = "https://github.com/ryanschrang/AlienStudio/wiki/"
RAW = "https://raw.githubusercontent.com/ryanschrang/AlienStudio/main/"
MARK = "<!-- Generated from docs/manual by tools/sync_wiki.py -->"
PAGES = """Welcome Installation First-Track Interface Channel-Rack Piano-Roll
Drum-Sampler Session Song Recording Controllers Mixer Instruments Projects
DJ-Mode Shortcuts Troubleshooting Specifications Glossary""".split()
ART = {"Installation": "beam", "Drum-Sampler": "alley", "DJ-Mode": "festival",
       "Instruments": "lab", "Recording": "vinyl", "Piano-Roll": "architect"}


def image(match):
    path = (ROOT / "docs/manual" / match[1]).resolve()
    if not path.is_file():
        raise ValueError(f"Missing image {path}")
    return "](" + RAW + path.relative_to(ROOT).as_posix() + ")"


def sync(dest):
    files = sorted((ROOT / "docs/manual").glob("*-*.md"))
    expected = [f"{i:02}" for i in range(1, 16)] + list("ABCD")
    if [p.stem.split("-")[0] for p in files] != expected:
        raise ValueError("Review chapter mapping before publishing")
    for i, (slug, source) in enumerate(zip(PAGES, files)):
        out = dest / (slug + ".md")
        if out.exists() and not out.read_text(encoding="utf8").startswith(MARK):
            raise ValueError(f"Refusing to replace handwritten page {slug}")
        title, body = source.read_text(encoding="utf8").split("\n", 1)
        body = re.sub(r"\]\(((?:screenshots/|\.\./)[^)]+\.png)\)", image, body)
        header = ""
        if slug in ART:
            header = f"![Alien Studio](https://raw.githubusercontent.com/wiki/ryanschrang/AlienStudio/art/{ART[slug]}.png)\n\n"
        nav = []
        for j in (i - 1, i + 1):
            if 0 <= j < len(PAGES):
                page = PAGES[j]
                label = ("← " if j < i else "Next · ") + page.replace("-", " ")
                nav.append(f"[{label}]({BASE}{page})")
        nav.insert(1 if i else 0, f"[Manual]({BASE}Manual)")
        text = f"{MARK}\n{header}## {expected[i]} · {title.lstrip('# ')}\n\n{body.strip()}\n\n---\n\n"
        out.write_text(text + " · ".join(nav) + "\n", encoding="utf8")


if __name__ == "__main__":
    sync(Path(sys.argv[1]))

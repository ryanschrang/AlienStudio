#!/usr/bin/env python3
"""Stops new hard-coded colours and font sizes from entering the UI code.

Colours belong in `alien::ui::colours` and text sizes in `alien::ui::type` (src/StudioTheme.h), so
every theme and UI scale reaches every view. Older code still holds literals; each file's count
on the day this check was added is its ceiling in tools/ui_literal_baseline.json. A file may
go down, never up, and a new file starts at zero.

  python tools/check_ui_literals.py            fail if any file is above its ceiling
  python tools/check_ui_literals.py --update   lower the ceilings to today's counts (never raises one)
  python tools/check_ui_literals.py --list F   print the literals found in src/F

Exit status is 1 when a file is above its ceiling.
"""
import argparse
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = ROOT / "src"
BASELINE = ROOT / "tools" / "ui_literal_baseline.json"

# Files whose job is to define colours: the theme itself, and artwork that is drawn in its own colours
# whatever the theme (the Field Station skins, the splash scene and the logo).
EXEMPT = re.compile(r"^(StudioTheme\.h|FieldStation.*\.h|.*Skin\.h|SplashScene\.h|Branding\.h)$")

COLOUR = re.compile(
    r"\bColour\s*\(\s*0x[0-9a-fA-F]+"                      # juce::Colour(0xff1d1f24)
    r"|\bColour::from(?:RGBA?|HSV|HSL|FloatRGBA)\s*\("      # Colour::fromRGB(...)
    r"|\bColours::(?!transparentBlack\b|transparentWhite\b)[a-z]\w*"   # juce::Colours::darkgrey
)
NUMBER = r"\d+(?:\.\d+)?f?\s*[,)]"
FONT = re.compile(
    r"\bFontOptions\s*\(\s*" + NUMBER                       # juce::FontOptions(13.0f, ...)
    + r"|\b(?:ui::)?(?:font|monoFont)\s*\(\s*" + NUMBER     # ui::font(11.0f, true)
)
LINE_COMMENT = re.compile(r"//.*")
BLOCK_COMMENT = re.compile(r"/\*.*?\*/", re.S)


def literals(path):
    """(line number, kind, text) for each literal in a source file, comments left out."""
    text = path.read_text(encoding="utf-8", errors="replace")
    text = BLOCK_COMMENT.sub(lambda m: "\n" * m.group(0).count("\n"), text)
    found = []
    for number, line in enumerate(text.splitlines(), 1):
        line = LINE_COMMENT.sub("", line)
        found += [(number, "colour", m.group(0)) for m in COLOUR.finditer(line)]
        found += [(number, "font", m.group(0)) for m in FONT.finditer(line)]
    return found


def count_all():
    counts = {}
    for path in sorted(SRC.rglob("*")):
        if path.suffix not in (".h", ".cpp") or EXEMPT.match(path.name):
            continue
        found = literals(path)
        colour = sum(1 for _, kind, _ in found if kind == "colour")
        font = len(found) - colour
        if colour or font:
            counts[path.relative_to(SRC).as_posix()] = {"colour": colour, "font": font}
    return counts


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--update", action="store_true", help="lower the ceilings to today's counts")
    parser.add_argument("--list", metavar="FILE", help="print the literals found in src/FILE")
    args = parser.parse_args()

    if args.list:
        for number, kind, text in literals(SRC / args.list):
            print(f"src/{args.list}:{number}: {kind}: {text}")
        return 0

    counts = count_all()
    baseline = json.loads(BASELINE.read_text(encoding="utf-8")) if BASELINE.exists() else None

    if args.update:
        if baseline is None:
            lowered = counts          # first run: today's counts are the ceilings
        else:
            lowered = {}
            for name, now in counts.items():
                old = baseline.get(name, {"colour": 0, "font": 0})
                entry = {kind: min(now[kind], old.get(kind, 0)) for kind in ("colour", "font")}
                if entry["colour"] or entry["font"]:
                    lowered[name] = entry
        BASELINE.write_text(json.dumps(lowered, indent=1, sort_keys=True) + "\n", encoding="utf-8", newline="\n")
        print(f"{BASELINE.relative_to(ROOT).as_posix()}: {len(lowered)} files, "
              f"{sum(e['colour'] for e in lowered.values())} colour and {sum(e['font'] for e in lowered.values())} font literals allowed")
        return 0

    if baseline is None:
        print(f"missing {BASELINE.relative_to(ROOT).as_posix()}; run with --update once", file=sys.stderr)
        return 1
    failures = []
    for name, now in counts.items():
        allowed = baseline.get(name, {})
        for kind, fix in (("colour", "alien::ui::colours"), ("font", "alien::ui::type")):
            if now[kind] > allowed.get(kind, 0):
                failures.append(f"src/{name}: {now[kind]} hard-coded {kind} literals, {allowed.get(kind, 0)} allowed. "
                                f"Use {fix} from StudioTheme.h; see: python tools/check_ui_literals.py --list {name}")
    for failure in failures:
        print(failure, file=sys.stderr)
    if not failures:
        print(f"UI literals: {len(counts)} files at or below their ceilings")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())

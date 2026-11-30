#!/usr/bin/env python3
"""Folds docs/changes/*.md notes into docs/ROADMAP.md and docs/FEATURE_CHECKLIST.md.

Feature pull requests add one note file each instead of editing those two files, so they
never conflict over the same table rows. See docs/changes/README.md for the format.

  python tools/fold_change_notes.py --check   validate the notes; change nothing
  python tools/fold_change_notes.py           append each note to its rows, then delete it

Exit status is 1 when a note is invalid or names a row that does not exist; nothing is
written in that case.
"""
import argparse
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
CHANGES = ROOT / "docs" / "changes"
ROADMAP = ROOT / "docs" / "ROADMAP.md"
CHECKLIST = ROOT / "docs" / "FEATURE_CHECKLIST.md"
KEYS = {"roadmap-id", "roadmap", "checklist-id", "checklist"}


def read_note(path):
    """The note's keys, or raises ValueError saying what is wrong."""
    values = {}
    for number, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        key, sep, value = line.partition(":")
        key, value = key.strip(), value.strip()
        if not sep or key not in KEYS:
            raise ValueError(f"{path.name}:{number}: expected one of {sorted(KEYS)} as 'key: value'")
        if key in values:
            raise ValueError(f"{path.name}:{number}: '{key}' appears twice")
        if not value:
            raise ValueError(f"{path.name}:{number}: '{key}' is empty")
        if "\n" in value or " | " in value:
            raise ValueError(f"{path.name}:{number}: '{key}' must be one line without ' | '")
        values[key] = value
    for row, text in (("roadmap-id", "roadmap"), ("checklist-id", "checklist")):
        if (row in values) != (text in values):
            raise ValueError(f"{path.name}: '{row}' and '{text}' go together")
    if "roadmap-id" not in values and "checklist-id" not in values:
        raise ValueError(f"{path.name}: names no roadmap or checklist row")
    return values


def read_lines(path):
    """The file's lines and its line ending, kept exactly as they are."""
    with open(path, encoding="utf-8", newline="") as f:
        text = f.read()
    ending = "\r\n" if "\r\n" in text else "\n"
    return text.split(ending), ending


def write_lines(path, lines, ending):
    with open(path, "w", encoding="utf-8", newline="") as f:
        f.write(ending.join(lines))


def find_row(lines, row_id):
    prefix = f"| {row_id} |"
    found = [i for i, line in enumerate(lines) if line.startswith(prefix)]
    return found[0] if len(found) == 1 else None


def append_to_cell(line, column, text, separator):
    """Appends text to a table row's cell (column counted from 0, after the leading '|')."""
    cells = line.rstrip().rstrip("|").rstrip().split(" | ")
    # cells[0] is "| ID"; the rest are the row's other cells.
    index = column if column >= 0 else len(cells) + column
    if index <= 0 or index >= len(cells):
        raise ValueError(f"row '{cells[0]}' has no cell {column}")
    current = cells[index].rstrip()
    cells[index] = (current + separator + text) if current else text
    return " | ".join(cells) + " |"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true", help="validate the notes without changing anything")
    args = parser.parse_args()

    notes = sorted(p for p in CHANGES.glob("*.md") if p.name.lower() != "readme.md")
    roadmap = ROADMAP.read_text(encoding="utf-8").split("\n")
    checklist = CHECKLIST.read_text(encoding="utf-8").split("\n")
    problems = []
    for path in notes:
        try:
            note = read_note(path)
            if "roadmap-id" in note:
                at = find_row(roadmap, note["roadmap-id"])
                if at is None:
                    raise ValueError(f"{path.name}: no single roadmap row '{note['roadmap-id']}'")
                roadmap[at] = append_to_cell(roadmap[at], 3, note["roadmap"], "; ")   # Status today
            if "checklist-id" in note:
                at = find_row(checklist, note["checklist-id"])
                if at is None:
                    raise ValueError(f"{path.name}: no single checklist row '{note['checklist-id']}'")
                checklist[at] = append_to_cell(checklist[at], -1, note["checklist"], " ")   # last cell
        except ValueError as error:
            problems.append(str(error))

    if problems:
        print("\n".join(problems), file=sys.stderr)
        return 1
    if args.check:
        print(f"{len(notes)} change note(s) valid")
        return 0
    if not notes:
        print("no change notes to fold")
        return 0
    ROADMAP.write_text("\n".join(roadmap), encoding="utf-8")
    CHECKLIST.write_text("\n".join(checklist), encoding="utf-8")
    for path in notes:
        path.unlink()
    print(f"folded {len(notes)} change note(s): " + ", ".join(p.name for p in notes))
    return 0


if __name__ == "__main__":
    sys.exit(main())

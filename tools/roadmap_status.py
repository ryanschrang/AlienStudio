#!/usr/bin/env python3
"""Builds docs/ROADMAP_STATUS.md and docs/roadmap-code-status.html from the roadmap docs.

    python tools/roadmap_status.py          # rewrite both files
    python tools/roadmap_status.py --check  # exit 1 when they are out of date

Reads (nothing is fetched; it works offline):
  docs/ROADMAP.md, docs/FEATURE_CHECKLIST.md, docs/WORKFLOW_PARITY_AUDIT.md,
  docs/COMPETITIVE_AUDIT.md, docs/P0_IMPLEMENTATION_SPEC.md, docs/changes/*.md,
  docs/roadmap_status_overrides.json (optional, decisions the docs cannot say).

Change notes that no one has folded into the roadmap yet are applied on top of the rows
they name, so work that is finished in a merged pull request shows up here before the
docs-only fold pull request lands.

The question this answers is "what is finished in code, and what is not". Waiting on a
listening, hardware or display check is NOT counted as unfinished code: those are listed
separately as "owner checks".
"""
import json
import re
import sys
from datetime import date
from html import escape
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"

OWNER = re.compile(r"listen|hardware|windows|physical|real[- ](?:plugin|device|controller|recording|loop)|"
                   r"multi-monitor|dpi|commercial|not (?:clicked|auditioned)|by ear|device qualification", re.I)
LEFT = re.compile(r"pending|not run|remain|still|needs? |not (?:yet|built|done|covered|implemented)|no [a-z ]+ yet|"
                  r"follow-up|next slice|later", re.I)


def read(name):
    return (DOCS / name).read_text(encoding="utf-8", errors="replace")


def tables(text):
    """Markdown tables as [{'header': [...], 'rows': [[...]]}]."""
    out, cur = [], None
    for raw in text.splitlines():
        line = raw.strip()
        if not line.startswith("|"):
            cur = None
            continue
        cells = [c.strip() for c in line.strip("|").split("|")]
        if cur is None:
            cur = {"header": cells, "rows": []}
            out.append(cur)
        elif all(re.fullmatch(r":?-{3,}:?", c) for c in cells):
            continue
        else:
            cur["rows"].append(cells)
    return out


def col(table, name):
    low = [h.lower() for h in table["header"]]
    return low.index(name.lower()) if name.lower() in low else -1


def state_of(status):
    s = status.strip().lower()
    if re.match(r"(planned|not started|open\b)", s):
        return "plan"
    if re.match(r"(partial|part \d|first slice|in progress|pr #\d+ open)", s):
        return "part"
    if re.match(r"(implemented|done|mostly done|user confirmed|merged|complete)", s):
        return "done"
    return "part"


def clauses(text):
    parts = re.split(r"(?<=[.;])\s+|;\s*", text)
    return [p.strip().rstrip(".;") for p in parts if p.strip()]


def brief(items, limit=170, keep=3):
    """Short clauses for a table cell: each cut at `limit` characters, at most `keep` of them."""
    cut = [(c if len(c) <= limit else c[:limit].rsplit(" ", 1)[0] + "...") for c in items[:keep]]
    if len(items) > keep:
        cut.append(f"+{len(items) - keep} more in the full status")
    return "; ".join(cut)


def left_text(r):
    if r["code_left"]:
        return brief(r["code_left"])
    if r["override"]:
        return "None (" + r["override"] + ")"
    return ("The row says Partial but names no specific code gap" if r["state"] == "part" else "None listed")


def split_left(status):
    """(code left, owner checks) clauses of a status."""
    code, owner = [], []
    for c in clauses(status):
        if not LEFT.search(c):
            continue
        (owner if OWNER.search(c) else code).append(c)
    return code, owner


def notes():
    """Change notes: [{'file', 'roadmap_id', 'roadmap', 'checklist_id', 'checklist'}]."""
    found = []
    for path in sorted((DOCS / "changes").glob("*.md")):
        if path.name.lower() == "readme.md":
            continue
        n = {"file": path.name}
        for raw in path.read_text(encoding="utf-8", errors="replace").splitlines():
            m = re.match(r"([a-z-]+):\s*(.*)", raw)
            if m and m.group(1) in ("roadmap-id", "roadmap", "checklist-id", "checklist"):
                n[m.group(1).replace("-", "_")] = m.group(2).strip()
        found.append(n)
    return found


WARNINGS = []


def overrides():
    """Manual decisions (the JSON file) plus one status-updates/<ID>.md file per item written by agents."""
    p = DOCS / "roadmap_status_overrides.json"
    over = json.loads(p.read_text(encoding="utf-8")) if p.exists() else {}
    for path in sorted((DOCS / "status-updates").glob("*.md")):
        if path.name.lower() == "readme.md":
            continue
        item = path.stem
        keys = {}
        for raw in path.read_text(encoding="utf-8", errors="replace").splitlines():
            m = re.match(r"(status-[a-z]+):\s*(.*)", raw)
            if m:
                keys[m.group(1)] = m.group(2).strip()
        state = keys.get("status-state", "")
        if state not in LABEL:
            WARNINGS.append(f"{path.name}: status-state must be done, part or plan (found '{state}')")
            continue
        entry = {"state": state, "evidence": keys.get("status-evidence", "")}
        if re.fullmatch(r"T[12]-\d+", item):
            entry = {"code": "complete" if state == "done" else "", "state": state, "note": entry["evidence"]}
        over[item] = entry
    return over


def workstreams(roadmap, note_list, over):
    out = {"T1": [], "T2": []}
    for t in tables(roadmap):
        o, w, s, ids, tst = (col(t, "Order"), col(t, "Workstream"), col(t, "Status today"),
                             col(t, "Checklist IDs"), col(t, "Testing"))
        if min(o, w, s) < 0:
            continue
        for r in t["rows"]:
            if not re.fullmatch(r"T[12]-\d+", r[o]):
                continue
            status = r[s]
            added = [n for n in note_list if n.get("roadmap_id") == r[o] and n.get("roadmap")]
            for n in added:
                status += "; " + n["roadmap"]
            st = state_of(r[s])
            code, owner = split_left(status)
            testing = r[tst] if tst >= 0 else ""
            ov = over.get(r[o], {})
            if ov.get("code") == "complete":
                code = []
                st = "done"
            elif ov.get("state") in ("part", "plan"):
                st = ov["state"]
            out[r[o][:2]].append({
                "id": r[o], "title": re.sub(r"\s*\(see below\)", "", r[w]), "ids": r[ids] if ids >= 0 else "",
                "state": st, "code_left": code, "owner_checks": owner, "testing": testing,
                "unfolded": len(added), "status": status, "override": ov.get("note", "")})
    for k in out:
        out[k].sort(key=lambda x: [int(p) for p in re.findall(r"\d+", x["id"])])
    return out


def checklist_items(checklist, note_list, over):
    items = {}
    for t in tables(checklist):
        i, s = col(t, "ID"), col(t, "Status")
        c = next((n for n, h in enumerate(t["header"]) if h.lower().startswith("capability")), -1)
        if i < 0 or s < 0:
            continue
        for r in t["rows"]:
            if len(r) > max(i, s) and re.fullmatch(r"[A-Z][A-Z0-9-]*-\d+", r[i]) and r[i] not in items:
                status = r[s]
                for n in note_list:
                    if n.get("checklist_id") == r[i] and n.get("checklist"):
                        status += " " + n["checklist"]
                st = state_of(r[s])
                if st == "plan" and len(status) > 120:   # "Planned" followed by delivered parts is partly done
                    st = "part"
                ov = over.get(r[i], {})
                if ov.get("state"):
                    st, status = ov["state"], ov.get("evidence", status)
                items[r[i]] = {"id": r[i], "cap": r[c] if c >= 0 else "", "status": status, "state": st,
                               "owner": bool(OWNER.search(status) and LEFT.search(status))}
    return items


def parity_rows(text, note_list, over):
    rows = []
    for t in tables(text):
        if t["header"][:1] != ["ID"] or len(t["header"]) < 8:
            continue
        for r in t["rows"]:
            m = re.match(r"`?(PARITY-\d+)`?", r[0])
            if not m or len(r) < 8:
                continue
            pid = m.group(1)
            mine = [n for n in note_list if pid in (n.get("roadmap_id", ""), n.get("checklist_id", ""))
                    or pid in n.get("file", "")]
            status = r[7]
            st = state_of(status)
            if re.search(r"pr #\d+ open", status, re.I):
                label = status
            elif st == "plan":
                label = "Not started"
            else:
                label = status
            ov = over.get(pid, {})
            state = ov.get("state") or ("part" if mine and st == "plan" else st)
            if ov.get("evidence"):
                label = ov["evidence"]
            rows.append({"id": pid, "tier": r[1], "feature": r[2].replace("`", ""), "area": r[3], "priority": r[4],
                         "effort": r[5], "state": state, "status": label, "notes": len(mine), "checked": bool(ov)})
    return rows


def p0_rows(spec, note_list):
    """One row per WS-n heading. The state comes from the spec's own status table
    (`| WS-n ... | Done | where it lives | tests |`), so editing the spec is what moves the page;
    a workstream missing from that table falls back to its change notes."""
    said = {}
    for m in re.finditer(r"^\|\s*WS-(\d+)\b[^|]*\|\s*([^|]+?)\s*\|\s*([^|]*?)\s*\|", spec, re.M):
        said[int(m.group(1))] = (m.group(2), m.group(3))
    rows = []
    for m in re.finditer(r"^## \d+\. (WS-(\d+): .+)$", spec, re.M):
        n = int(m.group(2))
        mine = [x for x in note_list if x.get("file", "").startswith(f"P0-0{n}-")]
        if n in said:
            state, where = state_of(said[n][0]), said[n][1].replace("`", "")
        else:
            state, where = ("part" if mine else "plan"), ""
        rows.append({"id": f"P0-0{n}", "title": m.group(1).strip(), "notes": len(mine), "state": state,
                     "where": where})
    return rows


def audit_gaps(text):
    gaps = []
    for t in tables(text):
        if t["header"][:2] != ["#", "Gap"]:
            continue
        status = col(t, "status")
        for r in t["rows"]:
            if re.fullmatch(r"[A-C]\d+", r[0]):
                gaps.append({"id": r[0], "gap": r[1].replace("`", ""),
                             "status": r[status].replace("`", "") if 0 <= status < len(r) else "no status recorded"})
    return gaps


AI_GROUPS = [
    ("Natural-language and voice commands",
     "Create tracks, rename or colour channels, mute and solo, set levels, move clips, add plug-ins or presets by typing or speaking.",
     "The Command Engine (one named, undoable command per operation) and the script console are the surface an assistant would drive."),
    ("Session awareness and questions",
     "Answer what is in the project (track count, tempo, key, active plug-ins) and give workflow advice in context.",
     "The project document, project key/scale and tempo map are queryable; nothing turns them into answers yet."),
    ("MIDI, loops and arrangement generation",
     "Chord progressions, basslines, drum patterns and multi-track starters from a prompt or from existing tracks.",
     "The chord assistant, and its More help window for a melody, a bass line and a song layout from a few words (offline rules); Session Players, drum and groove generators and Euclidean patterns. No multi-track starter from a free prompt."),
    ("Mixing, mastering and clean-up",
     "Starting EQ, compression and mastering moves, stem separation, vocal tuning, noise and artifact clean-up.",
     "The assistant changes or picks a built-in synth sound from words, and gives no mixing help. Mastering chain and reference track (T2-03), pitch correction, stem export and the mixer commands exist."),
]


def merged_prs(limit=40):
    """The most recently merged pull requests, from the GitHub CLI (empty when gh is missing or offline)."""
    import subprocess
    try:
        out = subprocess.run(["gh", "pr", "list", "--state", "merged", "--limit", str(limit), "--json",
                              "number,title,mergedAt"], capture_output=True, text=True, timeout=60, cwd=ROOT).stdout
        return [{"number": p["number"], "date": p["mergedAt"][:10], "title": p["title"]} for p in json.loads(out)]
    except Exception:
        return []


def open_prs():
    import subprocess
    try:
        out = subprocess.run(["gh", "pr", "list", "--state", "open", "--limit", "60", "--json", "number,title"],
                             capture_output=True, text=True, timeout=60, cwd=ROOT).stdout
        return [{"number": p["number"], "title": p["title"]} for p in json.loads(out)]
    except Exception:
        return []


def build():
    roadmap, checklist = read("ROADMAP.md"), read("FEATURE_CHECKLIST.md")
    note_list, over = notes(), overrides()
    ws = workstreams(roadmap, note_list, over)
    items = checklist_items(checklist, note_list, over)
    ai = items.get("AI-01", {"status": "Planned", "state": "plan"})
    data = {
        "generated": date.today().isoformat(),
        "tier1": ws["T1"], "tier2": ws["T2"],
        "checklist": list(items.values()),
        "parity": parity_rows(read("WORKFLOW_PARITY_AUDIT.md"), note_list, over),
        "p0": p0_rows(read("P0_IMPLEMENTATION_SPEC.md"), note_list),
        "gaps": audit_gaps(read("COMPETITIVE_AUDIT.md")),
        "ai": {"status": ai["status"], "state": ai["state"],
               "groups": [{"name": a, "want": b, "have": c} for a, b, c in AI_GROUPS]},
        "unfolded_notes": len(note_list),
        "merged": merged_prs(), "open": open_prs(),
    }
    known = ({r["id"] for r in ws["T1"] + ws["T2"]} | set(items) | {r["id"] for r in data["parity"]})
    for key in over:
        if not key.startswith("_") and key not in known:
            WARNINGS.append(f"status entry '{key}' matches no roadmap, checklist or parity id")
    return data


LABEL = {"done": "Finished in code", "part": "Partly done", "plan": "Not started"}


def counts(rows):
    return {k: sum(1 for r in rows if r["state"] == k) for k in LABEL}


def to_markdown(d):
    o = []
    add = o.append
    t1, t2, par = d["tier1"], d["tier2"], d["parity"]
    c1, c2, cp = counts(t1), counts(t2), counts(par)
    chk = counts(d["checklist"])
    add("# Alien Studio: what is finished in code")
    add("")
    add(f"*Generated {d['generated']} by `python tools/roadmap_status.py`. Do not edit by hand; edit the docs it reads, "
        "or `docs/roadmap_status_overrides.json`, and run the tool again.*")
    add("")
    add("**Finished in code** means the implementation and its automated tests exist. A listening, hardware or display "
        "check that is still waiting on you is shown as an *owner check*, never as unfinished code. "
        f"{d['unfolded_notes']} change notes that are not yet folded into ROADMAP.md are already counted here.")
    add("")
    add("## At a glance")
    add("")
    add("| Area | Finished in code | Partly done | Not started |")
    add("| --- | --- | --- | --- |")
    add(f"| Tier 1 workstreams ({len(t1)}) | {c1['done']} | {c1['part']} | {c1['plan']} |")
    add(f"| Tier 2 workstreams ({len(t2)}) | {c2['done']} | {c2['part']} | {c2['plan']} |")
    add(f"| Feature checklist ({len(d['checklist'])}) | {chk['done']} | {chk['part']} | {chk['plan']} |")
    add(f"| Workflow parity backlog ({len(par)}) | {cp['done']} | {cp['part']} | {cp['plan']} |")
    add("")
    for title, rows in (("Tier 1: DAW foundation", t1), ("Tier 2: what makes Alien Studio competitive", t2)):
        add(f"## {title}")
        add("")
        add("| Workstream | State | Code still to do | Owner checks waiting |")
        add("| --- | --- | --- | --- |")
        for r in rows:
            left = left_text(r)
            own = brief(r["owner_checks"]) or brief([r["testing"]]) or "None listed"
            add(f"| {r['id']} {r['title']} | {LABEL[r['state']]} | {md_cell(left)} | {md_cell(own)} |")
        add("")
    add("## Professional-adoption gaps (P0, from the competitive audit)")
    add("")
    add("| Workstream | State | Where it lives |")
    add("| --- | --- | --- |")
    for r in d["p0"]:
        add(f"| {r['title']} | {LABEL[r['state']]} | {md_cell(r['where']) if r['where'] else str(r['notes']) + ' change notes'} |")
    add("")
    add("## Workflow parity backlog")
    add("")
    add("| ID | Feature | Priority | Effort | State |")
    add("| --- | --- | --- | --- | --- |")
    for r in d["parity"]:
        add(f"| {r['id']} | {md_cell(r['feature'])} | {r['priority']} | {r['effort']} | {md_cell(r['status'])} |")
    add("")
    add("The parity table's own Status column is maintained by hand and can lag behind merged work; "
        "check the pull request list before trusting an *Open* row.")
    add("")
    add("## Recently merged")
    add("")
    add("The 40 most recent merged pull requests, so finished work is visible even when a doc row has not caught up.")
    add("")
    for p in d["merged"]:
        add(f"- #{p['number']} ({p['date']}) {md_cell(p['title'])}")
    add("")
    add("## Open pull requests")
    add("")
    for p in d["open"]:
        add(f"- #{p['number']} {md_cell(p['title'])}")
    add("")
    add("## AI assistant (AI-01)")
    add("")
    add(f"Status in the checklist: {md_cell(d['ai']['status'])}. Only parts of it are built; these are the four "
        "capability groups a DAW assistant is expected to cover, and what already exists underneath each.")
    add("")
    add("| Capability group | What it means | Already in code |")
    add("| --- | --- | --- |")
    for g in d["ai"]["groups"]:
        add(f"| {g['name']} | {g['want']} | {g['have']} |")
    add("")
    add("## Competitive audit gaps (2026-12-06)")
    add("")
    add("Gap ids from COMPETITIVE_AUDIT.md, listed so nothing in the audit is lost. Each shows the audit's Status column, "
        "then the gap as it was found on 2026-12-06.")
    add("")
    for g in d["gaps"]:
        add(f"- **{g['id']}** {md_cell(g['status'])}. Gap as found: {g['gap']}")
    add("")
    return "\n".join(o)


def md_cell(s):
    return s.replace("|", "\\|").replace("\n", " ")


STYLE = """
:root{color-scheme:light dark;--bg:light-dark(#fff,#0c1513);--ink:light-dark(#0f1f1b,#e4ece9);--soft:light-dark(#4b5d58,#9fb2ad);
--rule:light-dark(#d9e2df,#24332f);--band:#00463c;--lime:#e6f5c8;--done:light-dark(#00634f,#7fd6b4);--part:light-dark(#7fb8a6,#3f8f78);
--plan:light-dark(#e3ebe8,#22312d);--coral:#ff6f59}
*{box-sizing:border-box;min-width:0}body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.55 "Segoe UI",system-ui,sans-serif}
header{background:var(--band);color:#fff;padding:36px max(5vw,16px)}header h1{margin:0;font-size:clamp(28px,4vw,44px);line-height:1.1}
header p{margin:12px 0 0;max-width:70ch;color:var(--lime)}
.figs{display:flex;flex-wrap:wrap;gap:8px 36px;margin-top:22px}.figs b{display:block;font-size:34px;line-height:1;color:#fff}.figs span{font-size:14px;color:#cfe5dd}
nav{display:flex;gap:6px 18px;flex-wrap:wrap;padding:12px max(5vw,16px);border-bottom:1px solid var(--rule);position:sticky;top:0;background:var(--bg)}
nav a{color:var(--done);font-weight:600;text-decoration:none}
section{padding:28px max(5vw,16px) 8px;max-width:1300px;margin:0 auto}h2{margin:0 0 6px;font-size:26px}
.sub{color:var(--soft);margin:4px 0 16px;max-width:75ch}.scroll{overflow-x:auto}
table{border-collapse:collapse;width:100%;font-size:15px}th{text-align:left;color:var(--soft);font-size:14px;border-bottom:2px solid var(--ink);padding:8px 12px 8px 0}
td{border-bottom:1px solid var(--rule);padding:10px 12px 10px 0;vertical-align:top}td:first-child{font-weight:600}
.pill{display:inline-block;font-size:13px;font-weight:600;padding:2px 9px;border-radius:999px;white-space:nowrap}
.p-done{background:color-mix(in srgb,var(--done) 18%,transparent);color:var(--done)}.p-part{background:color-mix(in srgb,var(--part) 30%,transparent)}
.p-plan{background:var(--plan);color:var(--soft)}.own{color:var(--soft);font-size:14px}
input{font:inherit;padding:8px 12px;border:1px solid var(--rule);border-radius:8px;background:var(--bg);color:var(--ink);width:min(28em,100%);margin-bottom:12px}
details{font-size:14px;color:var(--soft)}summary{cursor:pointer;color:var(--done);font-weight:600}
footer{padding:24px max(5vw,16px);color:var(--soft);font-size:14px}
"""


def to_html(d):
    def pill(k):
        cls = {"done": "p-done", "part": "p-part", "plan": "p-plan"}[k]
        return f'<span class="pill {cls}">{LABEL[k]}</span>'

    def ws_rows(rows):
        out = []
        for r in rows:
            left = left_text(r)
            own = brief(r["owner_checks"]) or brief([r["testing"]]) or "None listed"
            out.append(f"<tr><td>{escape(r['id'])} {escape(r['title'])}<div class='own'>{escape(r['ids'])}</div></td>"
                       f"<td>{pill(r['state'])}</td><td>{escape(left)}"
                       f"<details><summary>Full status</summary>{escape(r['status'])}</details></td>"
                       f"<td class='own'>{escape(own)}</td></tr>")
        return "".join(out)

    c1, c2, cp, chk = counts(d["tier1"]), counts(d["tier2"]), counts(d["parity"]), counts(d["checklist"])
    figs = [(f"{c1['done']}/{len(d['tier1'])}", "Tier 1 finished in code"), (f"{c2['done']}/{len(d['tier2'])}", "Tier 2 finished in code"),
            (f"{chk['done']}/{len(d['checklist'])}", "checklist items implemented"), (f"{cp['done']}/{len(d['parity'])}", "parity items done"),
            (d["unfolded_notes"], "change notes not yet folded")]
    parity = "".join(f"<tr><td>{escape(r['id'])}</td><td>{escape(r['feature'])}</td><td>{escape(r['priority'])}</td>"
                     f"<td>{escape(r['effort'])}</td><td>{pill(r['state'])} <span class='own'>{escape(r['status'])}</span></td></tr>"
                     for r in d["parity"])
    p0 = "".join(f"<tr><td>{escape(r['title'])}</td><td>{pill(r['state'])}</td><td>{escape(r['where']) if r['where'] else str(r['notes']) + ' change notes'}</td></tr>" for r in d["p0"])
    ai = "".join(f"<tr><td>{escape(g['name'])}</td><td>{escape(g['want'])}</td><td>{escape(g['have'])}</td></tr>" for g in d["ai"]["groups"])
    merged = "".join(f"<li>#{p['number']} <span class='own'>{p['date']}</span> {escape(p['title'])}</li>" for p in d["merged"])
    opened = "".join(f"<li>#{p['number']} {escape(p['title'])}</li>" for p in d["open"])
    gaps = "".join(f"<li><b>{escape(g['id'])}</b> {escape(g['status'])}. Gap as found: {escape(g['gap'])}</li>" for g in d["gaps"])
    checklist = "".join(f"<tr data-t='{escape((r['id'] + ' ' + r['cap']).lower())}'><td>{escape(r['id'])}</td><td>{escape(r['cap'])}</td>"
                        f"<td>{pill(r['state'])}{' <span class=own>owner check waiting</span>' if r['owner'] else ''}</td></tr>"
                        for r in d["checklist"])
    return f"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Alien Studio: what is finished in code</title><style>{STYLE}</style></head><body>
<header><h1>Alien Studio: what is finished in code</h1>
<p>Generated {d['generated']} from the roadmap docs and the change notes. "Finished in code" means the implementation and its automated tests exist;
a listening or hardware check waiting on you is shown separately and never counted as unfinished code.</p>
<div class="figs">{''.join(f'<div><b>{a}</b><span>{b}</span></div>' for a, b in figs)}</div></header>
<nav><a href="#t1">Tier 1</a><a href="#t2">Tier 2</a><a href="#p0">P0 gaps</a><a href="#parity">Workflow parity</a><a href="#merged">Merged PRs</a><a href="#ai">AI assistant</a><a href="#gaps">Audit gaps</a><a href="#checklist">Checklist</a></nav>
<section id="t1"><h2>Tier 1: DAW foundation</h2><div class="scroll"><table><thead><tr><th>Workstream</th><th>State</th><th>Code still to do</th><th>Owner checks waiting</th></tr></thead><tbody>{ws_rows(d['tier1'])}</tbody></table></div></section>
<section id="t2"><h2>Tier 2: what makes Alien Studio competitive</h2><div class="scroll"><table><thead><tr><th>Workstream</th><th>State</th><th>Code still to do</th><th>Owner checks waiting</th></tr></thead><tbody>{ws_rows(d['tier2'])}</tbody></table></div></section>
<section id="p0"><h2>Professional-adoption gaps (P0)</h2><p class="sub">From P0_IMPLEMENTATION_SPEC.md; state is read from the status table at the top of that file.</p><div class="scroll"><table><thead><tr><th>Workstream</th><th>State</th><th>Where it lives</th></tr></thead><tbody>{p0}</tbody></table></div></section>
<section id="parity"><h2>Workflow parity backlog</h2><p class="sub">From WORKFLOW_PARITY_AUDIT.md. Its Status column is kept by hand and can lag behind merged work.</p><div class="scroll"><table><thead><tr><th>ID</th><th>Feature</th><th>Priority</th><th>Effort</th><th>State</th></tr></thead><tbody>{parity}</tbody></table></div></section>
<section id="merged"><h2>Recently merged</h2><p class="sub">The 40 most recent merged pull requests, so finished work shows even when a doc row has not caught up.</p><ul>{merged}</ul><h2>Open pull requests</h2><ul>{opened}</ul></section>
<section id="ai"><h2>AI assistant (AI-01)</h2><p class="sub">Checklist status: {escape(d['ai']['status'])}. Only parts of it are built. These are the four capability groups a DAW assistant is expected to cover, and what already exists under each.</p><div class="scroll"><table><thead><tr><th>Capability group</th><th>What it means</th><th>Already in code</th></tr></thead><tbody>{ai}</tbody></table></div></section>
<section id="gaps"><h2>Competitive audit gaps</h2><p class="sub">From COMPETITIVE_AUDIT.md (2026-12-06). Each shows the audit's Status column, then the gap as it was found on that date.</p><ul>{gaps}</ul></section>
<section id="checklist"><h2>Feature checklist</h2><input id="q" placeholder="Filter by ID or name" oninput="for(const r of document.querySelectorAll('#cl tr'))r.hidden=!r.dataset.t.includes(this.value.toLowerCase())"><div class="scroll"><table><thead><tr><th>ID</th><th>Capability</th><th>State</th></tr></thead><tbody id="cl">{checklist}</tbody></table></div></section>
<footer>Regenerate with <code>python tools/roadmap_status.py</code>. Reads ROADMAP.md, FEATURE_CHECKLIST.md, WORKFLOW_PARITY_AUDIT.md, COMPETITIVE_AUDIT.md, P0_IMPLEMENTATION_SPEC.md and docs/changes.</footer>
</body></html>
"""


def main():
    d = build()
    md, html = to_markdown(d), to_html(d)
    for w in WARNINGS:
        print("warning:", w, file=sys.stderr)
    targets = {DOCS / "ROADMAP_STATUS.md": md, DOCS / "roadmap-code-status.html": html}
    if "--check" in sys.argv:
        norm = lambda x: re.sub(r"\d{4}-\d{2}-\d{2}", "DATE", x)   # the generation date alone is not staleness
        stale = [p.name for p, text in targets.items() if not p.exists() or norm(p.read_text(encoding="utf-8")) != norm(text)]
        print("up to date" if not stale else "out of date: " + ", ".join(stale))
        sys.exit(1 if stale or WARNINGS else 0)
    for p, text in targets.items():
        p.write_text(text, encoding="utf-8", newline="\n")
        print("wrote", p.relative_to(ROOT))


if __name__ == "__main__":
    main()

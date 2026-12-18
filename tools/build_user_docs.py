
"""Build the two Alien Studio user PDFs from the checked-in Markdown sources.
Run from any directory: python tools/build_user_docs.py
Requires reportlab, pillow. Windows Segoe UI fonts are used when installed.
"""
from pathlib import Path
import argparse
import html
import re
import subprocess
from reportlab import rl_config
from reportlab.lib import colors
from reportlab.lib.enums import TA_LEFT, TA_CENTER
from reportlab.lib.pagesizes import letter
from reportlab.lib.styles import ParagraphStyle
from reportlab.lib.units import inch
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import (SimpleDocTemplate, Paragraph, Spacer, Image, Table,
    TableStyle, PageBreak, KeepTogether, Flowable)
from reportlab.platypus.tableofcontents import TableOfContents
from PIL import Image as PILImage

rl_config.useA85 = False  # Binary streams avoid oversized ASCII85 PDF blobs.
ROOT = Path(__file__).resolve().parents[1]
DOCS = ROOT / "docs"
MANUAL = DOCS / "manual"
BASE = "5ee033b2"
CURRENT = "5ffeb3fe"
DATE = "December 18, 2026"
REPO = "https://github.com/ryanschrang/AlienStudio"
MINT = colors.HexColor("#087E69")
INK = colors.HexColor("#152532")
MUTED = colors.HexColor("#526674")
PALE = colors.HexColor("#EAF5F1")
LINE = colors.HexColor("#CEDDDA")
DARK = colors.HexColor("#0D121A")
PAGE_W, PAGE_H = letter
MARGIN = 48
WIDTH = PAGE_W - 2 * MARGIN

font_dir = Path("C:/Windows/Fonts")
if (font_dir / "segoeui.ttf").exists():
    for name, file in [("AlienText", "segoeui.ttf"), ("AlienBold", "segoeuib.ttf"),
                       ("AlienItalic", "segoeuii.ttf")]:
        pdfmetrics.registerFont(TTFont(name, str(font_dir / file)))
    pdfmetrics.registerFontFamily("AlienText", normal="AlienText", bold="AlienBold", italic="AlienItalic", boldItalic="AlienBold")
    TEXT, BOLD, ITALIC = "AlienText", "AlienBold", "AlienItalic"
else:
    TEXT, BOLD, ITALIC = "Helvetica", "Helvetica-Bold", "Helvetica-Oblique"

def style(name, font=TEXT, size=11, leading=16, color=INK, **kwargs):
    return ParagraphStyle(name, fontName=font, fontSize=size, leading=leading,
                          textColor=color, **kwargs)

STYLES = {
    "body": style("Body", size=11.5, leading=16.5, spaceAfter=8),
    "bullet": style("Bullet", leftIndent=13, firstLineIndent=-11, spaceAfter=5),
    "chapter": style("Chapter", BOLD, 24, 29, MINT, spaceAfter=13, keepWithNext=True),
    "section": style("Section", BOLD, 20, 25, INK, spaceAfter=12, keepWithNext=True),
    "caption": style("Caption", size=9, leading=13, color=MUTED, spaceAfter=11),
    "table": style("TableCell", size=9.5, leading=13),
    "tablehead": style("TableHead", BOLD, 9.5, 13, colors.white),
    "register": style("Register", size=8.7, leading=11),
    "note": style("Note", BOLD, 10, 15, MINT, spaceAfter=8),
    "code": style("Code", "Courier", 8.2, 12, INK, leftIndent=8, spaceAfter=4),
    "cover": style("Cover", BOLD, 34, 41, INK, spaceAfter=16),
    "subtitle": style("Subtitle", size=16, leading=23, color=MUTED, spaceAfter=20),
    "small": style("Small", size=10, leading=15, color=MUTED, spaceAfter=7),
    "toc": style("Contents", BOLD, 24, 30, MINT, spaceAfter=15),
}

def inline(s):
    """Render the Markdown subset used in these documents, including links."""
    s = html.escape(s, quote=False)
    s = re.sub(r"\[([^\]]+)\]\((https?://[^)]+)\)",
               lambda m: '<link href="%s" color="#087E69"><u>%s</u></link>' %
               (html.escape(m[2], quote=True), m[1]), s)
    s = re.sub(r"\*\*(.+?)\*\*", r"<b>\1</b>", s)
    s = re.sub(r"\x60([^\x60]+)\x60", r'<font name="Courier">\1</font>', s)
    # Keep explicit PR identifiers clickable without altering links already rendered.
    chunks = re.split(r"(<link\b.*?</link>)", s)
    for i, chunk in enumerate(chunks):
        if not chunk.startswith("<link"):
            chunks[i] = re.sub(r"#(\d{2,4})\b", lambda m:
                f'<link href="{REPO}/pull/{m[1]}" color="#087E69"><u>#{m[1]}</u></link>', chunk)
    return "".join(chunks)

def para(s, kind="body"):
    return Paragraph(inline(s), STYLES[kind])

def make_table(rows, register=False):
    count = len(rows[0])
    widths = ([78, 72, WIDTH-150] if register else
              [WIDTH * (0.39 if count == 2 else 0.25),
               WIDTH * (0.61 if count == 2 else 0.49)] + ([WIDTH * .26] if count == 3 else []))
    if count not in (2, 3):
        widths = [WIDTH/count]*count
    cells = [[para(cell, "tablehead" if idx == 0 else "register" if register else "table")
              for cell in row] for idx, row in enumerate(rows)]
    table = Table(cells, colWidths=widths, repeatRows=1, hAlign="LEFT")
    table.setStyle(TableStyle([
        ("BACKGROUND", (0,0), (-1,0), MINT),
        ("ROWBACKGROUNDS", (0,1), (-1,-1), [colors.white, PALE]),
        ("VALIGN", (0,0), (-1,-1), "TOP"),
        ("TOPPADDING", (0,0), (-1,-1), 5 if register else 7),
        ("BOTTOMPADDING", (0,0), (-1,-1), 5 if register else 7),
        ("LEFTPADDING", (0,0), (-1,-1), 7),
        ("RIGHTPADDING", (0,0), (-1,-1), 7),
        ("LINEBELOW", (0,0), (-1,0), 0.7, MINT),
    ]))
    return table

def picture(path, caption, max_height=305):
    # Crop only the empty right area of the dock for readable device controls.
    path = Path(path)
    with PILImage.open(path) as source:
        if path.name == "current-fx-dock.png":
            import io
            image = source.crop((0, 0, min(source.width, 1080), source.height))
            stream = io.BytesIO()
            image.save(stream, format="PNG")
            stream.seek(0)
            sw, sh = image.size
            source_data = stream
        else:
            sw, sh = source.size
            source_data = str(path)
    scale = min(WIDTH/sw, max_height/sh)
    im = Image(source_data, width=sw*scale, height=sh*scale)
    im.hAlign = "CENTER"
    return KeepTogether([im, Spacer(1,5), para(caption, "caption")])

class ManualDoc(SimpleDocTemplate):
    def __init__(self, output, title, **kwargs):
        super().__init__(str(output), pagesize=letter, leftMargin=MARGIN, rightMargin=MARGIN,
                         topMargin=51, bottomMargin=45, title=title,
                         author="Alien Studio project", subject=f"Windows documentation — {CURRENT}", **kwargs)
        self.doc_title = title
    def afterFlowable(self, flowable):
        if isinstance(flowable, Paragraph) and flowable.style.name in ("Chapter", "Section"):
            label = flowable.getPlainText()
            key = getattr(flowable, "nav_key", None)
            if key:
                level = 0 if flowable.style.name == "Chapter" else 1
                self.canv.bookmarkPage(key)
                self.canv.addOutlineEntry(label, key, level=level, closed=False)
                if level == 0:
                    self.notify("TOCEntry", (0, label, self.page, key))

def decorate(canvas, doc):
    canvas.saveState()
    canvas.setFillColor(MINT)
    canvas.rect(MARGIN, PAGE_H-29, 32, 3, fill=1, stroke=0)
    canvas.setFont(BOLD, 8)
    canvas.setFillColor(MUTED)
    canvas.drawString(MARGIN+42, PAGE_H-31, "ALIEN STUDIO  /  " + doc.doc_title.upper())
    canvas.setStrokeColor(LINE)
    canvas.line(MARGIN, 34, PAGE_W-MARGIN, 34)
    canvas.setFont(TEXT, 8)
    canvas.drawString(MARGIN, 22, f"{CURRENT}   •   {DATE}")
    canvas.drawRightString(PAGE_W-MARGIN, 22, str(doc.page))
    canvas.restoreState()

def heading(text, kind, key):
    p = para(text, kind)
    p.nav_key = key
    return p

class SignalDiagram(Flowable):
    def __init__(self, labels):
        super().__init__()
        self.labels = labels
        self.width, self.height = WIDTH, 57
    def draw(self):
        c = self.canv
        gap = 18
        size = (WIDTH - gap * (len(self.labels)-1)) / len(self.labels)
        for i, label in enumerate(self.labels):
            x = i * (size+gap)
            c.setFillColor(PALE)
            c.setStrokeColor(LINE)
            c.roundRect(x, 7, size, 45, 5, fill=1, stroke=1)
            cell = Paragraph(html.escape(label), style("FlowLabel", BOLD, 9, 12, INK, alignment=TA_CENTER))
            _, height = cell.wrap(size-10, 35)
            cell.drawOn(c, x+5, 29-height/2)
            if i < len(self.labels)-1:
                c.setStrokeColor(MINT)
                c.setLineWidth(1.3)
                x1 = x+size+3
                x2 = x+size+gap-3
                c.line(x1, 29, x2, 29)
                c.line(x2-4, 33, x2, 29)
                c.line(x2-4, 25, x2, 29)

def read_markdown(path, prefix, split_sections=True, register=False):
    story = []
    seen_section = False
    lines = path.read_text(encoding="utf-8-sig").splitlines()
    i = 0
    serial = 0
    while i < len(lines):
        line = lines[i].rstrip()
        i += 1
        if not line:
            continue
        if line.startswith("# "):
            serial += 1
            story.append(heading(line[2:], "chapter", f"{prefix}-{serial}"))
        elif line.startswith("## "):
            section_breaks = {
                "Devices and detachable editors", "Gate, sample range and slice behavior",
                "Transform and express", "Follow, capture and record to Song",
                "Track recording and electronic drums", "Stock FX and macro processing",
                "MIDI and instrument editing", "Mixing and plugin management",
                "Interface preferences and current status",
            }
            if seen_section and (split_sections or line[3:] in section_breaks
                                 or (i < len(lines) and lines[i].startswith('!['))):
                story.append(PageBreak())
            seen_section = True
            serial += 1
            story.append(heading(line[3:], "section", f"{prefix}-{serial}"))
        elif line.startswith("FLOW: "):
            story.append(SignalDiagram([x.strip() for x in line[6:].split("|")]))
            story.append(Spacer(1, 4))
        elif line.startswith("!["):
            match = re.fullmatch(r"!\[([^\]]+)\]\(([^)]+)\)", line)
            if not match:
                raise ValueError(f"Bad image: {line}")
            story.append(picture(path.parent / match[2], match[1], 305 if split_sections else 260))
        elif line.startswith("|"):
            rows = [line.strip("|").split("|")]
            while i < len(lines) and lines[i].startswith("|"):
                rows.append(lines[i].strip("|").split("|"))
                i += 1
            rows = [[x.strip() for x in row] for row in rows if not all(re.fullmatch(r"[: -]+", x) for x in row)]
            story.append(make_table(rows, register))
            story.append(Spacer(1, 9))
        elif line.startswith("- ") or re.match(r"^\d+\.\s", line):
            story.append(para(("• " + line[2:]) if line.startswith("- ") else line, "bullet"))
        elif line.startswith("    "):
            story.append(para(line.strip(), "code"))
        elif line.startswith(("NOTE:", "CHECK:")):
            story.append(para(line, "note"))
        else:
            story.append(para(line))
    return story

def cover(title, subtitle, brief):
    logo = Image(str(ROOT / "assets" / "branding" / "AlienStudio_Icon_Corrected.png"), width=110, height=110)
    logo.hAlign = "LEFT"
    return [Spacer(1, 63), logo, Spacer(1, 22),
            para("ALIEN STUDIO", "chapter"), para(title, "cover"),
            para(subtitle, "subtitle"),
            para(brief, "body"), Spacer(1, 31),
            para(f"Windows 11  |  Main {CURRENT}  |  {DATE}", "small"),
            para(f"Project source: [{REPO}]({REPO})", "small"), PageBreak()]

def build(output, title, subtitle, brief, files, include_register=False, contents=True):
    doc = ManualDoc(output, title)
    story = cover(title, subtitle, brief)
    if not contents:
        entries = [line[3:] for line in files[0].read_text(encoding="utf-8-sig").splitlines()
                   if line.startswith("## ")]
        items = []
        for index, label in enumerate(entries):
            dest = f"chapter-0-{index+2}"
            items.append(Paragraph(f'<link href="#{dest}" color="#087E69"><u>{html.escape(label)}</u></link>',
                                   STYLES["table"]))
        groups = [items[i:i+3] for i in range(0, len(items), 3)]
        for group in groups:
            group.extend([""]*(3-len(group)))
        menu = Table(groups, colWidths=[WIDTH/3]*3)
        menu.setStyle(TableStyle([("VALIGN",(0,0),(-1,-1),"TOP"),
                                  ("BACKGROUND",(0,0),(-1,-1),PALE),
                                  ("TOPPADDING",(0,0),(-1,-1),8),
                                  ("BOTTOMPADDING",(0,0),(-1,-1),8)]))
        story.insert(-1, Spacer(1, 10))
        story.insert(-1, para("Explore this edition", "section"))
        story.insert(-1, menu)
    if contents:
        story.append(para("Contents", "toc"))
        toc = TableOfContents()
        toc.levelStyles = [style("TOCLevel", size=12, leading=19, color=INK, leftIndent=0)]
        story.extend([toc, PageBreak()])
    for j, path in enumerate(files):
        if j:
            story.append(PageBreak())
        story.extend(read_markdown(path, f"chapter-{j}", split_sections=not contents))
    if include_register:
        story.append(PageBreak())
        story.extend(read_markdown(MANUAL / "CHANGE_REGISTER.md", "register", False, True))
    doc.multiBuild(story, onFirstPage=decorate, onLaterPages=decorate)

def git(args):
    return subprocess.check_output(["git", *args], cwd=ROOT, encoding="utf-8", errors="replace")

def refresh_register():
    raw = git(["log", "--first-parent", "--merges", "--format=%h%x1f%as%x1f%s%x1f%P", f"{BASE}..{CURRENT}"])
    merges = [s.split("\x1f") for s in raw.splitlines() if s.strip()]
    parents = [r[3].split()[-1] for r in merges]
    subjects = {}
    for i in range(0, len(parents), 80):
        data = git(["show", "-s", "--format=%H%x1f%s", *parents[i:i+80]])
        for line in data.splitlines():
            if "\x1f" in line:
                key, subject = line.split("\x1f", 1)
                subjects[key] = subject
    rows = ["# Change register", "",
            f"Comparison from {BASE} (October 19, 2026, the feature-summary PDF introduction) to {CURRENT} (December 18, 2026).",
            f"All {len(merges)} first-parent merge records are listed, including documentation, CI, maintenance and feature work. Each PR number links to its review. Branch names and commit subjects serve as an audit trail; they do not individually establish hardware validation.",
            "", "| Date | PR / commit | Change (branch or merged tip) |", "| --- | --- | --- |"]
    for short, date, subject, parent_ids in merges:
        match = re.search(r"Merge pull request #(\d+) from [^/]+/(.+)", subject)
        ident = f"[#{match[1]}]({REPO}/pull/{match[1]})" if match else short
        branch = match[2] if match else subject
        tip = subjects.get(parent_ids.split()[-1], "")
        if re.search(r"soft.context|soft.claim|record PR|progress",tip,re.I) or not tip:
            summary = branch
        else:
            summary = f"{tip} • {branch}"
        summary = summary.replace("|", "/").replace("\n", " ")
        rows.append(f"| {date} | {ident} / {short} | {summary} |")
    (MANUAL / "CHANGE_REGISTER.md").write_text("\n".join(rows) + "\n", encoding="utf-8")
    print("Register entries:", len(merges))

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--refresh-register", action="store_true", help="regenerate from fixed Git revisions")
    args = parser.parse_args()
    if args.refresh_register or not (MANUAL / "CHANGE_REGISTER.md").exists():
        refresh_register()
    files = sorted(MANUAL.glob("[0-9][0-9]-*.md"))
    build(DOCS / "Alien_Studio_User_Manual.pdf", "User Manual",
          "Production • Performance • Recording • Mixing",
          "A practical guide to the Windows application, illustrated with real workspace captures and current-source device previews. Includes a complete merged-change register.", files, include_register=True)
    build(DOCS / "Alien_Studio_README.pdf", "What's New",
          "PDF README and release highlights",
          "A concise guide to new features, setup, hardware support and current limitations since the October feature summary.", [DOCS / "RELEASE_HIGHLIGHTS.md"], contents=False)
    print("PDFs generated.")

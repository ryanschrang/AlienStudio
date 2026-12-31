"""Build the Alien Studio User Manual and What's New PDFs from the checked-in Markdown sources.

Run from any directory:

    python tools/build_user_docs.py

Requires reportlab and Pillow. The bundled IBM Plex fonts in tools/fonts (SIL Open Font License)
make the output identical on every platform.

Markdown subset understood by this script (docs/manual/*.md):
  # Title                chapter title; following paragraphs form the chapter introduction
  ## Heading             numbered section (5.1, 5.2 ...), listed in the contents
  ### Heading            unnumbered subsection
  **Control**            a control or other on-screen element; also added to the index
  `Ctrl+S`               a keyboard shortcut (drawn as key caps) or a file name/path (monospace)
  > **Tip:** / **Note:** / **Caution:**   a callout box
  ![caption](file.png)   a numbered figure
  | a | b |              a table (first row is the header)
  FLOW: a | b | c        a signal-flow diagram
  4-space indented line  a command line
  Section 5.2, Chapter 5, Appendix B   become internal links
"""
from pathlib import Path
import argparse
import html
import io
import re
import subprocess

from PIL import Image as PILImage
from reportlab import rl_config
from reportlab.lib import colors
from reportlab.lib.enums import TA_CENTER, TA_LEFT
from reportlab.lib.pagesizes import letter
from reportlab.lib.styles import ParagraphStyle
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import (BaseDocTemplate, CondPageBreak, Flowable, Frame, Image, KeepTogether,
                                NextPageTemplate, PageBreak, PageTemplate, Paragraph, Spacer, Table,
                                TableStyle)
from reportlab.platypus.tableofcontents import SimpleIndex, TableOfContents

rl_config.useA85 = False  # Binary streams avoid oversized ASCII85 PDF blobs.
ROOT = Path(__file__).resolve().parents[1]
DOCS = ROOT / "docs"
MANUAL = DOCS / "manual"
FONTS = Path(__file__).resolve().parent / "fonts"
BASE = "5ee033b2"
CURRENT = "d045401b"
DATE = "December 31, 2026"
EDITION = "December 2026 edition"
REPO = "https://github.com/ryanschrang/AlienStudio"

# Palette: deep navy ink with the Alien Studio mint as the single accent colour.
MINT = colors.HexColor("#0A8F77")
MINT_DARK = colors.HexColor("#06705D")
INK = colors.HexColor("#17212B")
BODY = colors.HexColor("#25313C")
MUTED = colors.HexColor("#5B6B78")
RULE = colors.HexColor("#D5DEE3")
ZEBRA = colors.HexColor("#F4F7F8")
HEAD_BG = colors.HexColor("#1E2A35")
DARK = colors.HexColor("#0B1118")
KEY_BG = "#E9EEF1"
CALLOUTS = {
    "Tip": (colors.HexColor("#0A8F77"), colors.HexColor("#EAF6F2")),
    "Note": (colors.HexColor("#2F6FB3"), colors.HexColor("#EBF2FA")),
    "Caution": (colors.HexColor("#C2621A"), colors.HexColor("#FCF1E7")),
}

PAGE_W, PAGE_H = letter
MARGIN_X = 62
MARGIN_TOP = 70
MARGIN_BOTTOM = 62
WIDTH = PAGE_W - 2 * MARGIN_X


def register_fonts():
    files = {"Plex": "IBMPlexSans-Regular.ttf", "Plex-Bold": "IBMPlexSans-Bold.ttf",
             "Plex-Italic": "IBMPlexSans-Italic.ttf", "Plex-BoldItalic": "IBMPlexSans-BoldItalic.ttf",
             "Plex-SemiBold": "IBMPlexSans-SemiBold.ttf", "Plex-Medium": "IBMPlexSans-Medium.ttf",
             "PlexMono": "IBMPlexMono-Regular.ttf", "PlexMono-Medium": "IBMPlexMono-Medium.ttf"}
    if not all((FONTS / f).exists() for f in files.values()):
        return ("Helvetica", "Helvetica-Bold", "Helvetica-Bold", "Helvetica-Bold", "Courier", "Courier")
    for name, file in files.items():
        pdfmetrics.registerFont(TTFont(name, str(FONTS / file)))
    pdfmetrics.registerFontFamily("Plex", normal="Plex", bold="Plex-SemiBold", italic="Plex-Italic",
                                  boldItalic="Plex-BoldItalic")
    return ("Plex", "Plex-SemiBold", "Plex-Bold", "Plex-Medium", "PlexMono", "PlexMono-Medium")


TEXT, SEMI, BOLD, MEDIUM, MONO, MONO_MED = register_fonts()


def style(name, font=TEXT, size=10.2, leading=15, color=BODY, **kwargs):
    return ParagraphStyle(name, fontName=font, fontSize=size, leading=leading, textColor=color, **kwargs)


STYLES = {
    "body": style("Body", spaceAfter=7.5),
    "lead": style("Lead", size=12.2, leading=18.5, color=INK, spaceAfter=10),
    "bullet": style("Bullet", leftIndent=16, bulletIndent=3, spaceAfter=4, bulletFontName=TEXT,
                    bulletColor=MINT),
    "step": style("Step", leftIndent=20, bulletIndent=0, spaceAfter=5, bulletFontName=BOLD, bulletColor=MINT),
    "chapter_label": style("ChapterLabel", SEMI, 11, 14, MINT, spaceAfter=4),
    "chapter": style("Chapter", BOLD, 28, 34, INK, spaceAfter=14),
    "section": style("Section", BOLD, 15.5, 20, INK, spaceBefore=16, spaceAfter=8, keepWithNext=True),
    "subsection": style("Subsection", SEMI, 11.6, 15.5, INK, spaceBefore=9, spaceAfter=5, keepWithNext=True),
    "caption": style("Caption", size=8.6, leading=12, color=MUTED, spaceAfter=12),
    "table": style("TableCell", size=9.2, leading=12.8),
    "tablehead": style("TableHead", SEMI, 8.8, 12, colors.white),
    "register": style("Register", size=7.8, leading=10),
    "callout": style("Callout", size=9.6, leading=14),
    "code": style("Code", MONO, 8.6, 12, INK),
    "small": style("Small", size=8.4, leading=12.2, color=MUTED, spaceAfter=6),
    "toc_title": style("ContentsTitle", BOLD, 28, 34, INK, spaceAfter=22),
}

KEY_TOKEN = r"(?:Ctrl|Shift|Alt|Esc|Enter|Tab|Space|Delete|Backspace|Left|Right|Up|Down|F\d{1,2}|[A-Z0-9,+\-])"
KEY_RE = re.compile(rf"^{KEY_TOKEN}(?:\+{KEY_TOKEN})*$")
INDEX_SKIP = {"Bold text", "Tip:", "Note:", "Caution:", "Tip", "Note", "Caution"}


def keycap(text):
    parts = text.split("+") if text not in ("+", "-", ",") else [text]
    if text.endswith("+,"):
        parts = text[:-2].split("+") + [","]
    caps = [f'<font name="{MONO_MED}" size="8.3" color="#17212B" backColor="{KEY_BG}">\u2009{html.escape(p)}\u2009</font>'
            for p in parts]
    return "+".join(caps)


def index_tags(term):
    tags = []
    for piece in re.split(r"\s*›\s*", term):
        piece = piece.strip().rstrip(".:").strip()
        if len(piece) < 2 or piece in INDEX_SKIP or piece.startswith("Alien "):
            continue
        piece = piece.replace(",", "").lstrip("+ ")
        piece = piece[:1].upper() + piece[1:]
        tags.append(f'<index item="{html.escape(piece, quote=True)}"/>')
    return "".join(tags)


def inline(s, links=True, index=True):
    """Render the Markdown subset used in these documents."""
    s = html.escape(s, quote=False)
    code = []

    def stash(m):
        code.append(m[1])
        return f"\x00{len(code) - 1}\x00"

    s = re.sub(r"`([^`]+)`", stash, s)
    s = re.sub(r"\[([^\]]+)\]\((https?://[^)]+)\)",
               lambda m: '<link href="%s" color="#06705D"><u>%s</u></link>' % (html.escape(m[2], quote=True), m[1]), s)

    def bold(m):
        term = html.unescape(m[1])
        tag = index_tags(term) if index else ""
        return f"<b>{m[1]}</b>{tag}"

    s = re.sub(r"\*\*(.+?)\*\*", bold, s)
    s = re.sub(r"(?<![\w*])\*([^*\s][^*]*?)\*(?!\w)", r"<i>\1</i>", s)
    s = s.replace(" › ", "\u00a0› ")
    if links:
        s = re.sub(r"\b(Section|Chapter|Appendix) ((?:\d{1,2}|[A-D])(?:\.\d{1,2})?)\b",
                   lambda m: f'<link href="#{anchor(m[1], m[2])}" color="#06705D">{m[1]}\u00a0{m[2]}</link>', s)

    def unstash(m):
        raw = html.unescape(code[int(m[1])])
        if KEY_RE.match(raw):
            return keycap(raw)
        return f'<font name="{MONO}" size="8.8">{html.escape(raw)}</font>'

    return re.sub(r"\x00(\d+)\x00", unstash, s)


def anchor(kind, ref):
    if kind == "Section" or "." in ref:
        return "sec-" + ref.replace(".", "-")
    return "ch-" + ref


def para(s, kind="body", **kw):
    return Paragraph(inline(s, **kw), STYLES[kind])


def column_widths(rows, register=False):
    count = len(rows[0])
    if register:
        return [62, 92, WIDTH - 154]
    lengths = [max(len(re.sub(r"[*`\[\]]|\(https?://[^)]+\)", "", r[c])) for r in rows) for c in range(count)]
    weights = [min(max(n, 8), 70) for n in lengths]
    total = sum(weights)
    widths = [WIDTH * w / total for w in weights]
    minimum = 70
    for i, w in enumerate(widths):
        if w < minimum:
            widths[i] = minimum
    scale = WIDTH / sum(widths)
    return [w * scale for w in widths]


def make_table(rows, register=False):
    cells = [[para(cell, "tablehead" if r == 0 else "register" if register else "table", index=not register)
              for cell in row] for r, row in enumerate(rows)]
    table = Table(cells, colWidths=column_widths(rows, register), repeatRows=1, hAlign="LEFT")
    pad = 3.5 if register else 6
    table.setStyle(TableStyle([
        ("BACKGROUND", (0, 0), (-1, 0), HEAD_BG),
        ("ROWBACKGROUNDS", (0, 1), (-1, -1), [colors.white, ZEBRA]),
        ("VALIGN", (0, 0), (-1, -1), "TOP"),
        ("TOPPADDING", (0, 0), (-1, -1), pad),
        ("BOTTOMPADDING", (0, 0), (-1, -1), pad + 1),
        ("LEFTPADDING", (0, 0), (-1, -1), 8),
        ("RIGHTPADDING", (0, 0), (-1, -1), 8),
        ("LINEBELOW", (0, 1), (-1, -1), 0.4, RULE),
        ("LINEBELOW", (0, -1), (-1, -1), 0.8, HEAD_BG),
    ]))
    return table


def callout(kind, text):
    accent, background = CALLOUTS[kind]
    label = f'<font name="{BOLD}" color="{accent.hexval().replace("0x", "#")}">{kind.upper()}</font>'
    body = Paragraph(label + "\u2002" + inline(text), STYLES["callout"])
    box = Table([[body]], colWidths=[WIDTH], hAlign="LEFT")
    box.setStyle(TableStyle([
        ("BACKGROUND", (0, 0), (-1, -1), background),
        ("LINEBEFORE", (0, 0), (0, -1), 3, accent),
        ("LEFTPADDING", (0, 0), (-1, -1), 12),
        ("RIGHTPADDING", (0, 0), (-1, -1), 12),
        ("TOPPADDING", (0, 0), (-1, -1), 8),
        ("BOTTOMPADDING", (0, 0), (-1, -1), 9),
    ]))
    return KeepTogether([Spacer(1, 3), box, Spacer(1, 9)])


def code_block(lines):
    body = Paragraph("<br/>".join(html.escape(l) for l in lines), STYLES["code"])
    box = Table([[body]], colWidths=[WIDTH], hAlign="LEFT")
    box.setStyle(TableStyle([
        ("BACKGROUND", (0, 0), (-1, -1), colors.HexColor("#F1F4F6")),
        ("BOX", (0, 0), (-1, -1), 0.5, RULE),
        ("LEFTPADDING", (0, 0), (-1, -1), 11), ("RIGHTPADDING", (0, 0), (-1, -1), 11),
        ("TOPPADDING", (0, 0), (-1, -1), 8), ("BOTTOMPADDING", (0, 0), (-1, -1), 9),
    ]))
    return KeepTogether([box, Spacer(1, 9)])


class Figure(Flowable):
    """A screenshot with a thin frame, kept together with its numbered caption."""

    def __init__(self, path, max_height):
        super().__init__()
        path = Path(path)
        with PILImage.open(path) as source:
            image = source.convert("RGB")
            if path.name == "current-fx-dock.png":  # Crop the empty right side of the dock preview.
                image = image.crop((0, 0, min(image.width, 1080), image.height))
            stream = io.BytesIO()
            image.save(stream, format="PNG")
            stream.seek(0)
            sw, sh = image.size
        if path.name.startswith("ASIO-compatible"):  # A logo, not a screenshot.
            max_height = 110
        scale = min(WIDTH / sw, max_height / sh)
        self.img = Image(stream, width=sw * scale, height=sh * scale)
        self.width, self.height = WIDTH, sh * scale

    def wrap(self, *_):
        return self.width, self.height

    def draw(self):
        x = (self.width - self.img.drawWidth) / 2
        self.img.drawOn(self.canv, x, 0)
        self.canv.setStrokeColor(RULE)
        self.canv.setLineWidth(0.6)
        self.canv.rect(x, 0, self.img.drawWidth, self.img.drawHeight, stroke=1, fill=0)


class SignalDiagram(Flowable):
    def __init__(self, labels):
        super().__init__()
        self.labels = labels
        self.width, self.height = WIDTH, 50

    def draw(self):
        c = self.canv
        gap = 20
        size = (WIDTH - gap * (len(self.labels) - 1)) / len(self.labels)
        label_style = style("FlowLabel", MEDIUM, 8.4, 10.5, INK, alignment=TA_CENTER)
        for i, label in enumerate(self.labels):
            x = i * (size + gap)
            last = i == len(self.labels) - 1
            c.setFillColor(colors.HexColor("#E6F4F0") if last else ZEBRA)
            c.setStrokeColor(MINT if last else RULE)
            c.setLineWidth(0.8)
            c.roundRect(x, 6, size, 38, 4, fill=1, stroke=1)
            cell = Paragraph(html.escape(label), label_style)
            _, h = cell.wrap(size - 10, 34)
            cell.drawOn(c, x + 5, 25 - h / 2)
            if not last:
                c.setStrokeColor(MINT)
                c.setFillColor(MINT)
                c.setLineWidth(1.2)
                x1, x2 = x + size + 4, x + size + gap - 4
                c.line(x1, 25, x2 - 3, 25)
                p = c.beginPath()
                p.moveTo(x2, 25); p.lineTo(x2 - 5, 28.5); p.lineTo(x2 - 5, 21.5); p.close()
                c.drawPath(p, fill=1, stroke=0)


class Marker(Flowable):
    """Zero-size flowable that tells the page decorator which chapter is current."""

    def __init__(self, label, title, key):
        super().__init__()
        self.label, self.title, self.key = label, title, key

    def wrap(self, *_):
        return 0, 0

    def draw(self):
        doc = self.canv._doctemplate
        doc.current = (self.label, self.title)
        doc.opener_pages.add(self.canv.getPageNumber())
        self.canv.bookmarkPage(self.key)


class ManualDoc(BaseDocTemplate):
    def __init__(self, output, title, cover_lines):
        super().__init__(str(output), pagesize=letter, title=f"Alien Studio {title}",
                         author="Alien Studio project", subject=f"Alien Studio {title}, {EDITION}",
                         creator="tools/build_user_docs.py", leftMargin=MARGIN_X, rightMargin=MARGIN_X,
                         topMargin=MARGIN_TOP, bottomMargin=MARGIN_BOTTOM)
        self.doc_title = title
        self.cover_lines = cover_lines
        self.current = None
        self.opener_pages = set()
        body = Frame(MARGIN_X, MARGIN_BOTTOM, WIDTH, PAGE_H - MARGIN_TOP - MARGIN_BOTTOM, id="body",
                     leftPadding=0, rightPadding=0, topPadding=0, bottomPadding=0)
        col = (WIDTH - 24) / 2
        index_frames = [Frame(MARGIN_X + i * (col + 24), MARGIN_BOTTOM, col, PAGE_H - MARGIN_TOP - MARGIN_BOTTOM,
                              leftPadding=0, rightPadding=0, topPadding=0, bottomPadding=0) for i in range(2)]
        self.addPageTemplates([
            PageTemplate("cover", [body], onPage=self.draw_cover),
            PageTemplate("front", [body], onPageEnd=self.draw_folio),
            PageTemplate("normal", [body], onPageEnd=self.draw_page),
            PageTemplate("index", index_frames, onPageEnd=self.draw_page),
        ])

    def afterFlowable(self, flowable):
        key = getattr(flowable, "nav_key", None)
        if not key:
            return
        level, label = flowable.nav_level, flowable.nav_label
        self.canv.bookmarkPage(key)
        self.canv.addOutlineEntry(label, key, level=level, closed=level == 0)
        if level <= 1 and getattr(flowable, "in_toc", True):
            self.notify("TOCEntry", (level, label, self.page, key))

    def draw_cover(self, c, doc):
        c.saveState()
        c.setFillColor(DARK)
        c.rect(0, 0, PAGE_W, PAGE_H, fill=1, stroke=0)
        # Soft concentric glow behind the logo.
        for i, alpha in enumerate([0.05, 0.07, 0.09, 0.12]):
            c.setFillColor(colors.Color(0.04, 0.56, 0.47, alpha=alpha))
            r = 230 - i * 45
            c.circle(PAGE_W - 150, PAGE_H - 250, r, fill=1, stroke=0)
        c.setFillAlpha(1)
        c.drawImage(str(ROOT / "assets" / "branding" / "AlienStudio_Icon_Corrected.png"),
                    PAGE_W - 245, PAGE_H - 345, width=190, height=190, mask="auto")
        c.setFillColor(MINT)
        c.rect(MARGIN_X, PAGE_H - 420, 44, 4, fill=1, stroke=0)
        c.setFont(SEMI, 13)
        c.setFillColor(colors.HexColor("#7FD8C4"))
        c.drawString(MARGIN_X, PAGE_H - 446, "ALIEN STUDIO")
        c.setFont(BOLD, 50)
        c.setFillColor(colors.white)
        c.drawString(MARGIN_X, PAGE_H - 500, self.doc_title)
        c.setFont(TEXT, 15)
        c.setFillColor(colors.HexColor("#B8C6D0"))
        y = PAGE_H - 532
        for line in self.cover_lines:
            c.drawString(MARGIN_X, y, line)
            y -= 21
        c.setStrokeColor(colors.HexColor("#2A3743"))
        c.setLineWidth(0.6)
        c.line(MARGIN_X, 98, PAGE_W - MARGIN_X, 98)
        c.setFont(MEDIUM, 9.5)
        c.setFillColor(colors.HexColor("#B8C6D0"))
        c.drawString(MARGIN_X, 78, f"For Windows 11  ·  {EDITION}")
        c.setFont(TEXT, 9.5)
        c.setFillColor(colors.HexColor("#7B8B97"))
        c.drawRightString(PAGE_W - MARGIN_X, 78, "github.com/ryanschrang/AlienStudio")
        c.restoreState()

    def draw_folio(self, c, doc):
        c.saveState()
        c.setFont(TEXT, 8)
        c.setFillColor(MUTED)
        c.drawCentredString(PAGE_W / 2, 34, roman(doc.page - 1))
        c.restoreState()

    def draw_page(self, c, doc):
        c.saveState()
        page = doc.page
        if page not in self.opener_pages:
            c.setStrokeColor(RULE)
            c.setLineWidth(0.5)
            c.line(MARGIN_X, PAGE_H - 46, PAGE_W - MARGIN_X, PAGE_H - 46)
            c.setFont(SEMI, 7.6)
            c.setFillColor(MUTED)
            c.drawString(MARGIN_X, PAGE_H - 40, f"ALIEN STUDIO {self.doc_title.upper()}")
            if self.current:
                label, title = self.current
                c.setFont(TEXT, 7.6)
                c.drawRightString(PAGE_W - MARGIN_X, PAGE_H - 40, f"{label}  ·  {title}" if label else title)
        c.setFont(TEXT, 7.6)
        c.setFillColor(MUTED)
        c.drawString(MARGIN_X, 34, EDITION)
        c.setFont(SEMI, 8.6)
        c.setFillColor(INK)
        c.drawRightString(PAGE_W - MARGIN_X, 34, str(page))
        c.restoreState()


def roman(n):
    out = ""
    for value, numeral in [(10, "x"), (9, "ix"), (5, "v"), (4, "iv"), (1, "i")]:
        while n >= value:
            out += numeral
            n -= value
    return out


def nav(flowable, key, level, label, in_toc=True):
    flowable.nav_key, flowable.nav_level, flowable.nav_label, flowable.in_toc = key, level, label, in_toc
    return flowable


def chapter_ref(path, number):
    """Return (label, short id) for a chapter file: '5' for 05-*.md, 'B' for B-*.md."""
    stem = path.name.split("-", 1)[0]
    if stem.isalpha():
        return f"Appendix {stem}", stem
    return f"Chapter {number}", str(number)


def read_markdown(path, number, numbered=True, register=False):
    label, ref = chapter_ref(path, number) if numbered else ("", "")
    lines = path.read_text(encoding="utf-8-sig").splitlines()
    story, section, figure, intro, i = [], 0, 0, True, 0
    while i < len(lines):
        line = lines[i].rstrip()
        i += 1
        if not line:
            continue
        if line.startswith("# "):
            title = line[2:].strip()
            key = f"ch-{ref}" if numbered else f"ch-{path.stem}"
            story.append(Marker(label, title, key))
            if numbered:
                story.append(Spacer(1, 70))
                story.append(para(label.upper(), "chapter_label", links=False, index=False))
            heading = para(title, "chapter", links=False, index=False)
            toc_label = f"{ref}\u2003{title}" if numbered else title
            story.append(nav(heading, key + "-t", 0, toc_label))
            story.append(Rule())
        elif line.startswith("## "):
            intro = False
            section += 1
            title = line[3:].strip()
            number_text = f"{ref}.{section}" if numbered else ""
            key = f"sec-{ref}-{section}" if numbered else f"{path.stem}-{section}"
            text = (f'<font color="#0A8F77">{number_text}</font>\u2003' if numbered else "") + inline(title, False, False)
            upcoming = next((l for l in lines[i:] if l.strip()), "")
            story.append(CondPageBreak(400 if upcoming.startswith("![") else 130))
            story.append(nav(Paragraph(text, STYLES["section"]), key, 1,
                             f"{number_text}\u2003{title}" if numbered else title, in_toc=not register))
        elif line.startswith("### "):
            story.append(CondPageBreak(90))
            story.append(para(line[4:], "subsection", links=False))
        elif line.startswith("FLOW: "):
            story.append(SignalDiagram([x.strip() for x in line[6:].split("|")]))
            story.append(Spacer(1, 4))
        elif line.startswith("!["):
            match = re.fullmatch(r"!\[([^\]]+)\]\(([^)]+)\)", line)
            if not match:
                raise ValueError(f"Bad image: {line}")
            figure += 1
            caption = (f'<font name="{SEMI}" color="#17212B">Figure {ref}.{figure}</font>\u2002' if numbered else "") \
                + inline(match[1], index=False)
            story.append(KeepTogether([Spacer(1, 4), Figure(path.parent / match[2], 290),
                                       Spacer(1, 6), Paragraph(caption, STYLES["caption"])]))
        elif line.startswith("|"):
            rows = [line.strip("|").split("|")]
            while i < len(lines) and lines[i].startswith("|"):
                rows.append(lines[i].strip("|").split("|"))
                i += 1
            rows = [[x.strip() for x in row] for row in rows
                    if not all(re.fullmatch(r"[: -]+", x.strip()) for x in row)]
            story.append(make_table(rows, register))
            story.append(Spacer(1, 11))
        elif line.startswith("> "):
            match = re.match(r"> \*\*(Tip|Note|Caution):\*\*\s*(.*)", line)
            story.append(callout(match[1], match[2]) if match else para(line[2:]))
        elif line.startswith("- "):
            story.append(Paragraph(inline(line[2:]), STYLES["bullet"], bulletText="\u2022"))
        elif re.match(r"^\d+\.\s", line):
            n, text = line.split(".", 1)
            story.append(Paragraph(inline(text.strip()), STYLES["step"], bulletText=f"{n}."))
        elif line.startswith("    "):
            block = [line.strip()]
            while i < len(lines) and lines[i].startswith("    "):
                block.append(lines[i].strip())
                i += 1
            story.append(code_block(block))
        else:
            story.append(para(line, "lead" if intro and numbered else "body"))
    return story


class Rule(Flowable):
    def wrap(self, *_):
        return WIDTH, 26

    def draw(self):
        self.canv.setFillColor(MINT)
        self.canv.rect(0, 16, 52, 3.2, fill=1, stroke=0)


def front_matter(title):
    notice = [
        f"<b>Alien Studio {title}</b>",
        f"{EDITION}. This edition describes Alien Studio for Windows 11 as of {DATE} (main branch commit {CURRENT}).",
        "This version of Alien Studio is open-source software released under the GNU General Public License, version 3. The application "
        f"source code, this manual's Markdown source and the script that builds it are available at "
        f'<link href="{REPO}" color="#06705D"><u>{REPO.replace("https://", "")}</u></link>.',
        "The information in this manual is provided for guidance and can change as the software develops. "
        "Screenshots show the Windows application; some were taken from an earlier build and controls in your "
        "version can look slightly different.",
        "Windows is a trademark of Microsoft Corporation. VST is a trademark of Steinberg Media Technologies GmbH. "
        "Ableton and Ableton Link are trademarks of Ableton AG. Akai Professional, MPK and MPD are trademarks of "
        "inMusic Brands. Novation, Launchpad and FLkey are trademarks of Focusrite Audio Engineering. All other product "
        "names are trademarks of their respective owners. Alien Studio is not affiliated with or endorsed by these companies.",
        "This document is set in IBM Plex Sans and IBM Plex Mono, licensed under the SIL Open Font License.",
    ]
    return [NextPageTemplate("front"), PageBreak(), Spacer(1, PAGE_H - MARGIN_TOP - MARGIN_BOTTOM - 290)] + \
        [Paragraph(t, STYLES["small"]) for t in notice]


def contents():
    toc = TableOfContents(dotsMinLevel=0)
    toc.levelStyles = [
        style("TOC0", SEMI, 10.8, 15, INK, leftIndent=0, firstLineIndent=0, spaceBefore=9),
        style("TOC1", TEXT, 9.2, 13.2, BODY, leftIndent=26, firstLineIndent=0),
    ]
    return [PageBreak(), Paragraph("Contents", STYLES["toc_title"]), toc]


def build(output, title, cover_lines, files, numbered=True, index=True, appendix=None):
    doc = ManualDoc(output, title, cover_lines)
    story = [Spacer(1, 1)] + front_matter(title) + contents()
    story.append(NextPageTemplate("normal"))
    number = 0
    for path in files:
        story.append(PageBreak())
        if path.name[0].isdigit():
            number += 1
        story.extend(read_markdown(path, number, numbered))
    if appendix:
        story.append(PageBreak())
        story.extend(read_markdown(appendix, 0, numbered=False, register=True))
    kwargs = {}
    if index:
        idx = SimpleIndex(dot=None, headers=True, tableStyle=TableStyle([
            ("LEFTPADDING", (0, 0), (-1, -1), 0), ("RIGHTPADDING", (0, 0), (-1, -1), 0),
            ("TOPPADDING", (0, 0), (-1, -1), 0), ("BOTTOMPADDING", (0, 0), (-1, -1), 1.2)]), style=[
            style("IndexHeader", BOLD, 11.5, 15, MINT, spaceBefore=7, spaceAfter=2),
            style("Index1", TEXT, 8.6, 11.4, BODY, leftIndent=12, firstLineIndent=-12),
            style("Index2", TEXT, 8.4, 11.2, BODY, leftIndent=22, firstLineIndent=-12)])
        story.append(NextPageTemplate("index"))
        story.append(PageBreak())
        story.append(Marker("", "Index", "index"))
        heading = Paragraph("Index", STYLES["chapter"])
        story.append(nav(heading, "index-t", 0, "Index"))
        story.append(idx)
        kwargs["canvasmaker"] = idx.getCanvasMaker()
    doc.multiBuild(story, **kwargs)


def git(args):
    return subprocess.check_output(["git", *args], cwd=ROOT, encoding="utf-8", errors="replace")


# Early pull requests whose title or branch compares Alien Studio with another DAW. The documents name other
# music software only where Alien Studio works with it, so these are listed in our own words.
REGISTER_WORDING = {
    "709": "docs: Add prioritized workflow parity audit",
    "58": "Make Session track-menu regression independent of native popup timing",
    "57": "Channel Rack: new look",
}


def refresh_register():
    raw = git(["log", "--first-parent", "--format=%h%x1f%as%x1f%s%x1f%P", f"{BASE}..{CURRENT}"])
    # Merge commits, plus pull requests merged by squashing: one parent, and a subject ending in "(#1234)".
    merges = [r for r in (s.split("\x1f") for s in raw.splitlines() if s.strip())
              if " " in r[3] or re.search(r"\(#\d+\)$", r[2])]
    parents = [r[3].split()[-1] for r in merges]
    subjects = {}
    for i in range(0, len(parents), 80):
        data = git(["show", "-s", "--format=%H%x1f%s", *parents[i:i + 80]])
        for line in data.splitlines():
            if "\x1f" in line:
                key, subject = line.split("\x1f", 1)
                subjects[key] = subject
    rows = ["# Change register", "",
            f"Comparison from {BASE} (October 19, 2026, the feature-summary PDF introduction) to {CURRENT} ({DATE}).",
            f"All {len(merges)} first-parent merge records are listed, including documentation, CI, maintenance and feature work. Each PR number links to its review. Branch names and commit subjects serve as an audit trail; they do not individually establish hardware validation.",
            "", "| Date | PR / commit | Change (branch or merged tip) |", "| --- | --- | --- |"]
    for short, date, subject, parent_ids in merges:
        match = re.search(r"Merge pull request #(\d+) from [^/]+/(.+)", subject)
        squash = None if " " in parent_ids else re.fullmatch(r"(.+?) \(#(\d+)\)", subject)
        if squash:
            rows.append(f"| {date} | [#{squash[2]}]({REPO}/pull/{squash[2]}) / {short} | {squash[1].replace('|', '/')} |")
            continue
        ident = f"[#{match[1]}]({REPO}/pull/{match[1]})" if match else short
        branch = match[2] if match else subject
        tip = subjects.get(parent_ids.split()[-1], "")
        if re.search(r"soft.context|soft.claim|record PR|progress", tip, re.I) or not tip:
            summary = branch
        else:
            summary = f"{tip} • {branch}"
        summary = REGISTER_WORDING.get(match[1] if match else "", summary).replace("|", "/").replace("\n", " ")
        rows.append(f"| {date} | {ident} / {short} | {summary} |")
    (MANUAL / "CHANGE_REGISTER.md").write_text("\n".join(rows) + "\n", encoding="utf-8")
    print("Register entries:", len(merges))


def link_pull_requests(path):
    """Copy of a release-notes file with #123 references turned into PR links, for the What's New PDF."""
    text = path.read_text(encoding="utf-8-sig")
    text = re.sub(r"(?<![\[\w/])#(\d{3,4})\b", lambda m: f"[#{m[1]}]({REPO}/pull/{m[1]})", text)
    out = path.with_name(".whats-new.tmp.md")
    out.write_text(text, encoding="utf-8")
    return out


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--refresh-register", action="store_true", help="regenerate from fixed Git revisions")
    args = parser.parse_args()
    if args.refresh_register or not (MANUAL / "CHANGE_REGISTER.md").exists():
        refresh_register()
    chapters = sorted(MANUAL.glob("[0-9][0-9]-*.md")) + sorted(MANUAL.glob("[A-Z]-*.md"))
    build(DOCS / "Alien_Studio_User_Manual.pdf", "User Manual",
          ["Production, performance, recording and mixing", "for the Windows digital audio workstation"], chapters)
    notes = link_pull_requests(DOCS / "RELEASE_HIGHLIGHTS.md")
    try:
        build(DOCS / "Alien_Studio_README.pdf", "What's New",
              ["Release highlights since the October 2026 feature summary", "with the complete merged-change register"],
              [notes], numbered=False, index=False, appendix=MANUAL / "CHANGE_REGISTER.md")
    finally:
        notes.unlink(missing_ok=True)
    print("PDFs generated.")

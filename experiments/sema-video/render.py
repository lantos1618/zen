"""Render the Zen sema explainer.

    python render.py preview 12.5 40 ...   # PNG stills at those seconds
    python render.py video                 # full mp4 with narration
"""
import bisect
import json
import math
import subprocess
import sys
from functools import lru_cache
from multiprocessing import Pool
from pathlib import Path

import imageio_ffmpeg
from PIL import Image, ImageDraw, ImageFont

from script import BEATS

HERE = Path(__file__).parent
TIMING = json.loads((HERE / "timing.json").read_text())
SENTENCES = dict(BEATS)
S = 2
W, H = 1920, 1080
FPS = 30
PREVIEW_SUBCOMMAND = "preview"
SEGMENT_COUNT = 10
SEGMENT_CRF = 17
FFMPEG_BASE_OPTIONS = ("-y", "-loglevel", "error")
RAW_FRAME_PIXEL_FORMAT = "rgb24"
VIDEO_PIXEL_FORMAT = "yuv420p"
NARRATION_BITRATE = "192k"

# ---------------------------------------------------------------- palette
BG = (12, 16, 24)
PANEL = (20, 26, 37)
BORDER = (44, 52, 70)
TEXT = (232, 235, 241)
DIM = (120, 130, 150)
FAINT = (64, 72, 90)
CODE = (205, 212, 222)
PUNCT = (140, 150, 168)
NAME = (110, 184, 255)
TYPE = (242, 193, 78)
NUM = (255, 158, 120)
OK = (92, 210, 140)
ERR = (255, 106, 106)
META = (186, 148, 255)
TEAL = (64, 210, 194)


def clamp(x, a=0.0, b=1.0):
    return max(a, min(b, x))


def mix(a, b, t):
    t = clamp(t)
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


def ease(x):
    x = clamp(x)
    return x * x * (3 - 2 * x)


def lerp(a, b, t):
    return a + (b - a) * t


# ---------------------------------------------------------------- fonts
MONO = "/System/Library/Fonts/SFNSMono.ttf"
SANS = "/System/Library/Fonts/SFNS.ttf"


@lru_cache(None)
def font(kind, size, weight=400):
    px = max(4, int(round(size * S)))
    if kind == "mono":
        f = ImageFont.truetype(MONO, px)
        f.set_variation_by_axes([294, max(294, weight)])
    else:
        f = ImageFont.truetype(SANS, px)
        f.set_variation_by_axes([100, clamp(size, 17, 96), 400, weight])
    return f


class Canvas:
    def __init__(self):
        self.im = Image.new("RGB", (W * S, H * S), BG)
        self.d = ImageDraw.Draw(self.im)

    def text(self, x, y, s, size=24, color=TEXT, a=1.0, kind="sans", weight=400, anchor="ls", under=BG):
        if a <= 0.01 or not s:
            return
        self.d.text((x * S, y * S), s, font=font(kind, size, weight), fill=mix(under, color, a), anchor=anchor)

    def tw(self, s, size=24, kind="sans", weight=400):
        return font(kind, size, weight).getlength(s) / S

    def rect(self, x0, y0, x1, y1, fill=None, outline=None, r=10, w=1.5, a=1.0, under=BG):
        if a <= 0.01:
            return
        self.d.rounded_rectangle(
            [x0 * S, y0 * S, x1 * S, y1 * S], radius=r * S,
            fill=mix(under, fill, a) if fill else None,
            outline=mix(under, outline, a) if outline else None, width=max(1, int(w * S)))

    def line(self, pts, color, w=2.0, a=1.0, under=BG):
        if a <= 0.01 or len(pts) < 2:
            return
        self.d.line([(x * S, y * S) for x, y in pts], fill=mix(under, color, a), width=max(1, int(w * S)), joint="curve")

    def poly(self, pts, color, a=1.0, under=BG):
        self.d.polygon([(x * S, y * S) for x, y in pts], fill=mix(under, color, a))

    def check(self, x, y, color=OK, a=1.0, size=14, under=BG):
        self.line([(x, y), (x + size * 0.35, y + size * 0.35), (x + size, y - size * 0.45)], color, 3, a, under)

    def cross(self, x, y, color=ERR, a=1.0, size=12, under=BG):
        h = size / 2
        self.line([(x - h, y - h), (x + h, y + h)], color, 3, a, under)
        self.line([(x - h, y + h), (x + h, y - h)], color, 3, a, under)

    def arrow(self, p0, p1, color, prog=1.0, a=1.0, w=2.5, mode="h", dashed=False, head=True, under=BG):
        if prog <= 0.01 or a <= 0.01:
            return
        (x0, y0), (x1, y1) = p0, p1
        if mode == "h":
            mx = (x0 + x1) / 2
            c1, c2 = (mx, y0), (mx, y1)
        elif mode == "v":
            my = (y0 + y1) / 2
            c1, c2 = (x0, my), (x1, my)
        else:  # arc
            dx, dy = x1 - x0, y1 - y0
            c1 = (x0 + dx * 0.25 - dy * 0.3, y0 + dy * 0.25 + dx * 0.3)
            c2 = (x0 + dx * 0.75 - dy * 0.3, y0 + dy * 0.75 + dx * 0.3)
        n = 60
        pts = []
        for i in range(n + 1):
            t = i / n * prog
            u = 1 - t
            pts.append((u ** 3 * x0 + 3 * u * u * t * c1[0] + 3 * u * t * t * c2[0] + t ** 3 * x1,
                        u ** 3 * y0 + 3 * u * u * t * c1[1] + 3 * u * t * t * c2[1] + t ** 3 * y1))
        if dashed:
            for i in range(0, len(pts) - 1, 4):
                self.line(pts[i:i + 3], color, w, a, under)
        else:
            self.line(pts, color, w, a, under)
        if head and prog > 0.97:
            (ax, ay), (bx, by) = pts[-4], pts[-1]
            ang = math.atan2(by - ay, bx - ax)
            L = 11
            self.poly([(bx, by),
                       (bx - L * math.cos(ang - 0.45), by - L * math.sin(ang - 0.45)),
                       (bx - L * math.cos(ang + 0.45), by - L * math.sin(ang + 0.45))], color, a, under)

    def segs(self, x, y, parts, size=21, a=1.0, kind="mono", weight=420, under=BG):
        """Draw [(text, color), ...] left to right; returns end x."""
        for s, c in parts:
            self.text(x, y, s, size, c, a, kind, weight, under=under)
            x += self.tw(s, size, kind, weight)
        return x

    def frame(self):
        return self.im.reduce(S)


# ---------------------------------------------------------------- code view
TYPES = {"u8", "u16", "u32", "Header", "Slice"}


def tokens(line):
    out = []
    i = 0
    while i < len(line):
        ch = line[i]
        if line.startswith("@meta", i):
            out.append(("@meta", META)); i += 5; continue
        if ch.isalpha() or ch == "_":
            j = i
            while j < len(line) and (line[j].isalnum() or line[j] == "_"):
                j += 1
            word = line[i:j]
            nxt = line[j:j + 1]
            if word in TYPES:
                col = TYPE
            elif nxt == "(" or line[j:j + 3] in (" = ", "* =") or line[j:j + 2] == "*:":
                col = NAME
            else:
                col = CODE
            out.append((word, col)); i = j; continue
        if ch.isdigit():
            j = i
            while j < len(line) and line[j].isalnum():
                j += 1
            out.append((line[i:j], NUM)); i = j; continue
        out.append((ch, PUNCT if ch not in " " else CODE)); i += 1
    return out


class Code:
    def __init__(self, src, x, y, size=28, lh=44, plain=False):
        self.src, self.x, self.y, self.size, self.lh = src, x, y, size, lh
        self.lines = src.split("\n")
        self.starts = [0]
        for ln in self.lines[:-1]:
            self.starts.append(self.starts[-1] + len(ln) + 1)
        self.cw = font("mono", size).getlength("M") / S
        self.toks = [[(ln, CODE)] if plain else tokens(ln) for ln in self.lines]
        self.recolor()

    def recolor(self):
        self.charcol = []
        for toks in self.toks:
            cols = []
            for s, c in toks:
                cols += [c] * len(s)
            self.charcol.append(cols)

    def line_end(self, off):
        ln, _ = self.loc(off)
        x = self.x + len(self.lines[ln].rstrip()) * self.cw + 14
        return x, self.y + ln * self.lh - self.size * 0.32

    def find(self, needle, nth=0, after=0):
        at = after - 1
        for _ in range(nth + 1):
            at = self.src.index(needle, at + 1)
        return at, at + len(needle)

    def loc(self, off):
        ln = bisect.bisect_right(self.starts, off) - 1
        return ln, off - self.starts[ln]

    def pt(self, off):
        ln, col = self.loc(off)
        return self.x + col * self.cw, self.y + ln * self.lh

    def box(self, b, e, pad=4):
        x0, y = self.pt(b)
        x1 = x0 + (e - b) * self.cw
        return x0 - pad, y - self.size * 0.98, x1 + pad, y + self.size * 0.36

    def mid_right(self, b, e):
        x0, y0, x1, y1 = self.box(b, e)
        return x1, (y0 + y1) / 2

    def mid_left(self, b, e):
        x0, y0, x1, y1 = self.box(b, e)
        return x0, (y0 + y1) / 2

    def mid_bottom(self, b, e):
        x0, y0, x1, y1 = self.box(b, e)
        return (x0 + x1) / 2, y1

    def highlight(self, cv, b, e, color, a=1.0, style="fill"):
        if a <= 0.01:
            return
        x0, y0, x1, y1 = self.box(b, e)
        if style == "fill":
            fill = mix(BG, color, 0.2 * a)
            cv.rect(x0, y0, x1, y1, fill=mix(BG, color, 0.2), outline=color, r=6, w=1.5, a=a)
            for off in range(b, e):
                ln, col = self.loc(off)
                ch = self.lines[ln][col] if col < len(self.lines[ln]) else " "
                if ch.strip():
                    x, y = self.pt(off)
                    cv.text(x, y, ch, self.size, self.charcol[ln][col], 1, "mono", 430, under=fill)
        elif style == "under":
            cv.line([(x0 + 4, y1 + 2), (x1 - 4, y1 + 2)], color, 3, a)
        elif style == "wave":
            pts = []
            xx = x0 + 4
            k = 0
            while xx < x1 - 4:
                pts.append((xx, y1 + 2 + (3 if k % 2 else -1)))
                xx += 6; k += 1
            cv.line(pts, color, 2.5, a)

    def draw(self, cv, a=1.0, line_alpha=None, only=None, tint=None):
        line_alpha = line_alpha or {}
        for ln, toks in enumerate(self.toks):
            if only is not None and ln not in only:
                continue
            la = a * line_alpha.get(ln, 1.0)
            if la <= 0.01:
                continue
            x = self.x
            y = self.y + ln * self.lh
            for s, c in toks:
                if tint is not None:
                    c = mix(c, tint[0], tint[1])
                cv.text(x, y, s, self.size, c, la, "mono", 430)
                x += len(s) * self.cw


SRC_A = """Header = {
    kind: u8,
    length: u16,
}

decode_header* = (b0: u8, b1: u8, b2: u8) Header {
    length = join_be(b1, b2);
    Header(kind: b0, length: length)
}

join_be = (high: u8, low: u8) u16 {
    (high.as_u16() << 8) | low.as_u16()
}"""
SRC_BAD = SRC_A.replace("length: length)", "length: b1)")
SRC_B = """Header = {
    kind: u8,
    length: u16,
}

decode_header*: (b0: u8, b1: u8, b2: u8) Header
decode_header = @meta(Header).decoder(.BigEndian)

join_be = (high: u8, low: u8) u16 {
    (high.as_u16() << 8) | low.as_u16()
}"""
SRC_B32 = SRC_B.replace("length: u16", "length: u32")
GEN = """length = join_be(b1, b2);
Header(kind: b0, length: length)"""
IR_TEXT = """fn decode_header(r0: u8, r1: u8, r2: u8) -> Header, exported
  r3: u16 = call join_be(r1, r2)
  r4: Header = record(r0, r3)
  return r4

fn join_be(r0: u8, r1: u8) -> u16
  r2: u16 = zext r0
  r3: u16 = shl r2, 8
  r4: u16 = zext r1
  r5: u16 = or r3, r4
  return r5"""

CX, CY = 96, 236
A = Code(SRC_A, CX, CY)
BAD = Code(SRC_BAD, CX, CY)
B = Code(SRC_B, CX, CY)
B32 = Code(SRC_B32, CX, CY)
assert SRC_A.index("b1, b2") == 117 and SRC_A.index("Header(kind") == 130
assert len(SRC_A.encode()) == len(SRC_A)

# Expression spans exactly as read_ast reports them (verified with a dump harness).
EXPRS = [
    ("e0", "b1", (117, 119)),
    ("e1", "b2", (121, 123)),
    ("e2", "join_be(b1, b2)", (109, 124)),
    ("e3", "b0", (143, 145)),
    ("e4", "length", (155, 161)),
    ("e5", "Header(…)", (130, 162)),
]
RESOLVED = [
    ("ParameterRef{1}", "u8"), ("ParameterRef{2}", "u8"), ("CheckedCall fn 1", "u16"),
    ("ParameterRef{0}", "u8"), ("LocalRef{e2}", "u16"), ("MakeRecord", "Header"),
]

# ---------------------------------------------------------------- timing helpers
class Clock:
    """Times inside one beat, anchored to sentences and words of the narration."""

    def __init__(self, beat, t, sentences, frame=0):
        self.b = beat
        self.name = beat["beat"]
        self.t = t
        self.sent = sentences[self.name]
        self.frame = frame

    @property
    def dur(self):
        return self.b["dur"]

    def at(self, i, word=None, nth=0):
        cue = self.b["cues"][i]
        if word is None:
            return cue["t"]
        text = self.sent[i]
        pos = -1
        for _ in range(nth + 1):
            pos = text.index(word, pos + 1)
        return cue["t"] + cue["dur"] * pos / max(1, len(text))

    def r(self, start, d=0.6):
        return ease((self.t - start) / d)

    def ri(self, i, word=None, off=0.0, d=0.6, nth=0):
        return self.r(self.at(i, word, nth) + off, d)


# ---------------------------------------------------------------- chrome
META_INFO = {
    "intro": ("01 · THE EXAMPLE", "One function, start to finish", "hdr.z, compiled by the bootstrap in src/bootstrap"),
    "parse": ("02 · PARSE", "Text becomes a list of expressions", "ast.cpp  append(): each subtree is stored in post-order"),
    "parse_knows": ("02 · PARSE", "A span is all the AST knows", "ast.hpp  struct Expr { Span span; … node; }"),
    "records": ("03 · SEMA · RECORDS", "Records are checked first", "sema.cpp:508  check_records(ast, module, visible_records, …)"),
    "signatures": ("04 · SEMA · SIGNATURES", "Every signature before any body", "sema.cpp:543  // Collect every signature before checking bodies so forward calls can resolve."),
    "bind": ("05 · SEMA · BODIES", "Open a scope, bind the parameters", "sema.cpp:640  BodyChecker body(…); body.check(…)  →  sema_body.cpp  bind_parameters"),
    "walk": ("05 · SEMA · BODIES", "Resolve each expression in id order", "sema_expr.cpp  check_through → check_name · check_call → check_function_call"),
    "let": ("05 · SEMA · BODIES", "Bind the local", "sema_body.cpp  check_let: Binding{LocalRef{local.value}, inferred}"),
    "tail": ("05 · SEMA · BODIES", "Check the tail against the result", "sema_expr.cpp  check_record → constrain(argument, field type)  ·  check_return"),
    "freeze": ("05 · SEMA · BODIES", "Freeze, then check ownership", "sema_body.cpp  checked.expressions.push_back({span, type, node})  ·  sema.cpp:642  check_ownership"),
    "ir": ("06 · LOWER", "Typed IR: names become registers", "driver.cpp  IrModule::lower(*checked)   (real output of zen --emit=ir hdr.z)"),
    "error": ("07 · DIAGNOSTICS", "Break it on purpose", "sema_expr.cpp  constrain(): throw Diagnostic{DiagnosticCode::OperandTypeMismatch, span}"),
    "report": ("07 · DIAGNOSTICS", "The span decides where the error points", "sema.cpp:645  catch → driver.cpp  files.report → diagnostic.cpp  write_diagnostic"),
    "recap": ("08 · RECAP", "What each pass knows", ""),
    "proposal": ("09 · @meta", "The proposal", "grammar.js  meta_expression  ·  ast.cpp rejects it outside the bootstrap subset"),
    "meta_source": ("09 · @meta", "Same example, generated body", "proposed syntax, following the @meta design"),
    "meta_slot": ("10 · @meta · WHEN", "Where the generator runs", "proposed: a new step in check(), after natives, before the body loop"),
    "meta_reads": ("11 · @meta · INPUT", "What the generator can read", "proposed contract: read-only view of checked declarations"),
    "meta_writes": ("12 · @meta · OUTPUT", "What the generator writes", "proposed: each generated Expr carries an origin span"),
    "meta_check": ("13 · @meta · SEMA", "Sema checks it like any body", "unchanged code path: BodyChecker · constrain · check_ownership · IrModule::lower"),
    "meta_error": ("14 · @meta · ERRORS", "Errors point back to the field", "proposed: Diagnostic gains a related location"),
    "meta_recap": ("15 · RECAP", "One step, one field", ""),
}


def chrome(cv, clock, global_t):
    crumb, title, ref = META_INFO[clock.name]
    proposal = clock.name.startswith("meta") or clock.name == "proposal"
    fade_in = clock.r(0, 0.5)
    cv.text(64, 58, "ZEN · SEMANTIC ANALYSIS", 16, DIM, 1, "sans", 600)
    cv.text(64 + cv.tw("ZEN · SEMANTIC ANALYSIS   ", 16, "sans", 600), 58, crumb, 16,
            META if proposal else TEAL, 1, "sans", 600)
    label = "PROPOSAL · NOT IN THE COMPILER" if proposal else "CURRENT COMPILER · src/bootstrap"
    col = META if proposal else TEAL
    wlab = cv.tw(label, 16, "sans", 650)
    cv.rect(W - 64 - wlab - 36, 32, W - 64, 68, fill=mix(BG, col, 0.16), outline=col, r=18, w=1.5)
    cv.d.ellipse([(W - 64 - wlab - 22) * S, 46 * S, (W - 64 - wlab - 12) * S, 56 * S], fill=col)
    cv.text(W - 64 - 14, 56, label, 16, col, 1, "sans", 650, anchor="rs")
    cv.text(64, 132, title, 44, TEXT, fade_in, "sans", 700)
    cv.line([(64, 160), (W - 64, 160)], BORDER, 1)
    if ref:
        cv.text(64, H - 34, ref, 17, DIM, fade_in, "mono", 400)
    total = TIMING["total"]
    cv.line([(0, H - 3), (W * global_t / total, H - 3)], META if proposal else TEAL, 3, 0.8)
    if proposal:
        cv.rect(8, 8, W - 8, H - 8, outline=META, r=18, w=2, a=0.55)


def card(cv, x0, y0, x1, y1, title=None, color=BORDER, a=1.0, title_color=DIM, fill=PANEL):
    cv.rect(x0, y0, x1, y1, fill=fill, outline=color, r=12, w=1.5, a=a)
    if title:
        cv.text(x0 + 18, y0 + 28, title, 15, title_color, a, "sans", 650, under=fill)


# ---------------------------------------------------------------- knows / needs box
KNOWS = {
    "parse": ("Parse → AST", "the shape of each function, and byte spans", "what any name means; any types"),
    "records": ("check_records", "Header's fields: kind is u8, length is u16", "functions; bodies"),
    "signatures": ("signature pass", "every function's parameters and result", "whether any body is valid"),
    "body": ("BodyChecker", "what each name refers to; each expression's type", "ownership; lowering"),
    "freeze": ("check_ownership", "the checked body: span, type, resolution", "lowering to IR"),
    "ir": ("IrModule::lower", "registers and typed operations", "nothing from names: they're gone"),
    "error": ("Diagnostic", "an error code and one span", "nothing else, to point at the source"),
}
KNOWS_FOR = {"parse": "parse", "parse_knows": "parse", "records": "records", "signatures": "signatures",
             "bind": "body", "walk": "body", "let": "body", "tail": "body", "freeze": "freeze",
             "ir": "ir", "error": "error", "report": "error"}


def knows_box(cv, clock):
    key = KNOWS_FOR.get(clock.name)
    if not key:
        return
    a = clock.r(0.2, 0.6) if clock.name not in ("parse_knows", "walk", "let", "tail", "report") else 1.0
    if clock.name == "parse":
        a = clock.ri(1, "flattens", d=0.8)
    who, knows, needs = KNOWS[key]
    x0, y0, x1, y1 = 64, 838, 930, 1000
    card(cv, x0, y0, x1, y1, None, a=a)
    cv.text(x0 + 20, y0 + 32, who, 19, TEXT, a, "mono", 520, under=PANEL)
    cv.text(x0 + 20, y0 + 72, "KNOWS", 14, OK, a, "sans", 700, under=PANEL)
    cv.text(x0 + 150, y0 + 72, knows, 20, TEXT, a, "sans", 450, under=PANEL)
    cv.text(x0 + 20, y0 + 110, "STILL NEEDS", 14, TYPE, a, "sans", 700, under=PANEL)
    cv.text(x0 + 150, y0 + 110, needs, 20, DIM, a, "sans", 450, under=PANEL)


# ---------------------------------------------------------------- check() order strip
STAGES = ["imports", "records", "variants", "signatures", "traits", "impls", "natives", "bodies"]


def order_strip(cv, x, y, w, active=None, a=1.0, meta_p=0.0, done=(), size=16, h=40):
    names = STAGES[:7] + (["@meta"] if meta_p > 0 else []) + STAGES[7:]
    gap = 8
    weights = [1.0] * len(names)
    if meta_p > 0:
        weights[7] = meta_p
    unit = (w - gap * (len(names) - 1)) / sum(weights)
    while size > 11 and cv.tw("signatures", size, "mono") > unit - 10:
        size -= 1
    xx = x
    centers = {}
    for n, wt in zip(names, weights):
        ww = unit * wt
        if ww < 4:
            xx += ww + gap
            continue
        is_meta = n == "@meta"
        on = n == active or (is_meta and meta_p > 0)
        col = META if is_meta else (TEAL if n == active else (OK if n in done else BORDER))
        fill = mix(BG, col, 0.22 if on else 0.06)
        aa = a * (meta_p if is_meta else 1)
        cv.rect(xx, y, xx + ww, y + h, fill=fill, outline=col, r=8, w=1.5, a=aa)
        tc = TEXT if on else (OK if n in done else DIM)
        if cv.tw(n, size, "mono") < ww - 6:
            cv.text(xx + ww / 2, y + h / 2 + size * 0.36, n, size, META if is_meta else tc, aa, "mono", 480,
                    anchor="ms", under=fill)
        centers[n] = (xx + ww / 2, y + h)
        xx += ww + gap
    return centers


# ---------------------------------------------------------------- expression table
TX, TY = 1010, 238
ROW_H = 46
COLS = {"id": 18, "src": 70, "span": 300, "res": 432, "type": 668}


def row_y(i):
    return TY + 70 + i * ROW_H


def expr_table(cv, rows, title="Function.expressions  ·  post-order", a=1.0, cursor=None,
               cols=("id", "src", "span", "res", "type"), title_color=DIM, headers=None, colpos=None):
    if a <= 0.01:
        return
    cp = dict(COLS)
    if colpos:
        cp.update(colpos)
    x0, y0, x1 = TX, TY, 1856
    y1 = row_y(len(rows) - 1) + 22
    card(cv, x0, y0, x1, y1, title, a=a, title_color=title_color)
    heads = headers or {"id": "id", "src": "source", "span": "span", "res": "resolves to", "type": "type"}
    for c in cols:
        cv.text(x0 + cp[c], y0 + 54, heads[c], 13, FAINT, a, "sans", 650, under=PANEL)
    for i, row in enumerate(rows):
        ra = a * row.get("a", 1)
        if ra <= 0.01:
            continue
        y = row_y(i) + 8
        if row.get("hl", 0) > 0.01:
            hc = row.get("hl_color", NAME)
            cv.rect(x0 + 8, y - 28, x1 - 8, y + 12, fill=mix(PANEL, hc, 0.13), r=7, a=row["hl"] * ra, under=PANEL)
        cv.text(x0 + cp["id"], y, row["id"], 21, DIM, ra, "mono", 430, under=PANEL)
        if "src" in cols:
            cv.text(x0 + cp["src"], y, row["src"], 21, row.get("src_color", CODE), ra, "mono", 430, under=PANEL)
        if "span" in cols and row.get("span"):
            cv.text(x0 + cp["span"], y, row["span"], 21, row.get("span_color", DIM), ra * row.get("span_a", 1), "mono", 430, under=PANEL)
        if "res" in cols and row.get("res"):
            cv.text(x0 + cp["res"], y, row["res"], 21, row.get("res_color", NAME), ra * row.get("res_a", 1), "mono", 430, under=PANEL)
        if "type" in cols and row.get("type"):
            cv.text(x0 + cp["type"], y, row["type"], 21, row.get("type_color", TYPE), ra * row.get("type_a", 1), "mono", 500, under=PANEL)
        if row.get("mark"):
            kind, ma = row["mark"]
            if kind == "ok":
                cv.check(x1 - 44, y - 8, OK, ra * ma, under=PANEL)
            else:
                cv.cross(x1 - 36, y - 8, ERR, ra * ma, under=PANEL)
    if cursor is not None and cursor >= 0:
        cy = TY + 70 + cursor * ROW_H
        cv.poly([(x0 - 22, cy - 8), (x0 - 8, cy), (x0 - 22, cy + 8)], TEAL, a)


def cell(col, i, right=False, colpos=None):
    cp = dict(COLS)
    if colpos:
        cp.update(colpos)
    return TX + cp[col] - (10 if not right else -10), row_y(i)


# ---------------------------------------------------------------- record / function / scope cards
def rec_layout(p):
    big = (1010, 268, 1856, 448, 26)
    small = (1560, 800, 1856, 1000, 20)
    return tuple(lerp(b, s, p) for b, s in zip(big, small))


def fn_layout(p):
    big = (1010, 478, 1856, 658, 26)
    small = (1010, 800, 1540, 1000, 20)
    return tuple(lerp(b, s, p) for b, s in zip(big, small))


def rec_card(cv, p, a=1.0, title_a=1.0, rows_a=(1, 1), types_a=(1, 1), marks=None, length_type="u16",
             length_color=TYPE, hl=None, title="module.records[0]"):
    x0, y0, x1, y1, sz = rec_layout(p)
    card(cv, x0, y0, x1, y1, title, a=a)
    rows = {}
    cv.text(x0 + 18, y0 + 28 + sz * 1.6, "Header", sz, TYPE, a * title_a, "mono", 520, under=PANEL)
    for i, (n, t) in enumerate([("kind", "u8"), ("length", length_type)]):
        y = y0 + 28 + sz * 1.6 * (i + 2)
        ra = a * rows_a[i]
        if hl and hl.get(n, 0) > 0.01:
            cv.rect(x0 + 8, y - sz, x1 - 8, y + sz * 0.4, fill=mix(PANEL, NAME, 0.14), r=6, a=hl[n] * a, under=PANEL)
        cv.text(x0 + 36, y, n, sz, CODE, ra, "mono", 430, under=PANEL)
        tx = x0 + 36 + cv.tw("length  ", sz, "mono")
        cv.text(tx, y, t, sz, length_color if n == "length" else TYPE, ra * types_a[i], "mono", 500, under=PANEL)
        rows[n] = (x0 + 26, y - sz * 0.35, tx + cv.tw(t, sz, "mono") + 10)
        if marks and n in marks:
            kind, ma, note = marks[n]
            mx = tx + cv.tw("u16 ", sz, "mono") + 6
            if kind == "ok":
                cv.check(mx, y - sz * 0.35, OK, ma * a, size=sz * 0.6, under=PANEL)
            else:
                cv.cross(mx + 6, y - sz * 0.35, ERR, ma * a, size=sz * 0.5, under=PANEL)
            cv.text(mx + sz * 1.1, y, note, sz * 0.85, OK if kind == "ok" else ERR, ma * a, "mono", 430, under=PANEL)
    return rows


FN_ROWS = [("0", "decode_header", "(u8, u8, u8)", "Header"), ("1", "join_be", "(u8, u8)", "u16")]


def fn_card(cv, p, a=1.0, rows_a=(1, 1), hl=None, title="module.functions"):
    x0, y0, x1, y1, sz = fn_layout(p)
    card(cv, x0, y0, x1, y1, title, a=a)
    anchors = {}
    for i, (idx, name, params, res) in enumerate(FN_ROWS):
        y = y0 + 28 + sz * 1.7 * (i + 1.4)
        ra = a * rows_a[i]
        if hl and hl.get(i, 0) > 0.01:
            cv.rect(x0 + 8, y - sz, x1 - 8, y + sz * 0.42, fill=mix(PANEL, NAME, 0.16), r=6, a=hl[i] * a, under=PANEL)
        x = cv.segs(x0 + 18, y, [(idx + "  ", DIM), (name, NAME), (" ", CODE)], sz, ra, under=PANEL)
        x = max(x, x0 + 18 + cv.tw("0  decode_header ", sz, "mono"))
        cv.segs(x, y, [(params, TYPE), (" → ", PUNCT), (res, TYPE)], sz, ra, under=PANEL)
        anchors[i] = (x0 + 10, y - sz * 0.35)
    return anchors


SCOPE_ROWS = [("b0", "ParameterRef{0}", "u8"), ("b1", "ParameterRef{1}", "u8"),
              ("b2", "ParameterRef{2}", "u8"), ("length", "LocalRef{e2}", "u16")]
SX0, SY0, SX1, SY1 = 1010, 584, 1856, 780


def scope_card(cv, rows_a, a=1.0, hl=None, title="scopes_[0]  ·  name → binding"):
    card(cv, SX0, SY0, SX1, SY1, title, a=a)
    anchors = {}
    for i, (n, ref, t) in enumerate(SCOPE_ROWS):
        col, rr = (0, i) if i < 2 else (1, i - 2)
        x = SX0 + 22 + col * 420
        y = SY0 + 78 + rr * 52
        ra = a * rows_a[i]
        if hl and hl.get(i, 0) > 0.01:
            cv.rect(x - 10, y - 28, x + 400, y + 14, fill=mix(PANEL, NAME, 0.16), r=6, a=hl[i] * a, under=PANEL)
        cv.segs(x, y, [(n.ljust(7), CODE), ("→ ", PUNCT), (ref, NAME), (" : ", PUNCT), (t, TYPE)], 20, ra, under=PANEL)
        anchors[i] = (x - 12, y - 7)
    return anchors


# ---------------------------------------------------------------- beats
def flying_chip(cv, text, src_box, dst_xy, p, color=NAME, size_from=28, size_to=21):
    if p <= 0.01:
        return
    x0, y0, x1, y1 = src_box
    sx, sy = x0 + 4, y1 - 10
    dx, dy = dst_xy
    x = lerp(sx, dx, p)
    y = lerp(sy, dy, p) - math.sin(p * math.pi) * 40
    sz = lerp(size_from, size_to, p)
    w = cv.tw(text, sz, "mono")
    cv.rect(x - 6, y - sz * 0.95, x + w + 6, y + sz * 0.35, fill=mix(BG, color, 0.25), outline=color, r=6, a=1 - ease((p - 0.85) / 0.15))
    cv.text(x, y, text, sz, TEXT, 1, "mono", 450)


def beat_intro(cv, c):
    n = len(A.lines)
    la = {i: c.r(0.1 + i * 0.12, 0.5) for i in range(n)}
    focus = c.ri(1, "a function")
    rest = c.ri(1, "and a helper")
    for i in range(5, 9):
        pass
    A.draw(cv, line_alpha={i: la[i] * (1 - 0.55 * focus * (1 - (5 <= i <= 8)) + 0.55 * focus * rest * (i >= 10))
                           for i in range(n)})
    # bars marking the pieces
    bar = [(0, 3, TYPE, c.ri(1, "A record")), (5, 8, NAME, focus), (10, 12, DIM, rest)]
    for l0, l1, col, a in bar:
        cv.line([(CX - 26, CY + l0 * A.lh - 30), (CX - 26, CY + l1 * A.lh + 8)], col, 4, a)
    # pipeline
    stages = [("source", "hdr.z", CODE), ("AST", "read_ast", DIM), ("sema", "check", TEAL), ("typed IR", "IrModule::lower", OK)]
    p = c.ri(2, "parse")
    for k, (name, sub, col) in enumerate(stages):
        x = 1060 + k * 200
        a = c.ri(2, ["Let's", "parse", "sema", "typed"][k], d=0.5)
        cv.rect(x, 430, x + 160, 520, fill=mix(BG, col, 0.1), outline=col, r=12, a=a)
        cv.text(x + 80, 470, name, 24, TEXT, a, "sans", 650, anchor="ms")
        cv.text(x + 80, 500, sub, 15, DIM, a, "mono", 400, anchor="ms")
        if k:
            cv.arrow((x - 38, 475), (x - 4, 475), DIM, a, a, 2)
    cv.text(1060, 400, "the order in compile(), driver.cpp", 16, DIM, p, "sans", 500)


def beat_parse(cv, c):
    A.draw(cv)
    table_a = c.ri(1, "flattens", d=0.8)
    when = [c.at(2, "b1", 0) + 0.2, c.at(2, "b2") + 0.2, c.at(3, "join_be"), c.at(4, "b0"), c.at(4, "length"), c.at(4, "Header")]
    rows = []
    for i, (eid, src, (b, e)) in enumerate(EXPRS):
        p = c.r(when[i], 0.9)
        rows.append({"id": eid, "src": src, "span": f"[{b},{e})", "a": ease((p - 0.8) / 0.2), "src_color": NAME})
    expr_table(cv, rows, a=table_a, cols=("id", "src", "span"),
               headers={"id": "id", "src": "source", "span": "byte span"}, colpos={"span": 330})
    for i, (eid, src, (b, e)) in enumerate(EXPRS):
        p = c.r(when[i], 0.9)
        live = 1 - c.r(when[i] + 1.6, 0.6)
        A.highlight(cv, b, e, NAME, ease(p * 3) * max(live, 0.0))
        if p < 1:
            flying_chip(cv, A.src[b:e] if i != 5 else "Header(…)", A.box(b, e), cell("src", i, colpos={})[0:1] + (row_y(i) + 8,), p)
    # post-order note
    na = c.ri(1, "post-order")
    cv.text(1010, 640 + 40, "children before parents:", 20, DIM, na, "sans", 500)
    cv.segs(1010, 640 + 76, [("b1", NAME), (", ", PUNCT), ("b2", NAME), ("  then  ", DIM), ("join_be(b1, b2)", NAME)], 22, na)
    knows_box(cv, c)


def beat_parse_knows(cv, c):
    A.draw(cv)
    rows = [{"id": eid, "src": src, "span": f"[{b},{e})", "src_color": NAME,
             "hl": c.ri(2, "b1") if i == 0 else 0, "span_color": TEXT if i == 0 else DIM}
            for i, (eid, src, (b, e)) in enumerate(EXPRS)]
    spans = c.ri(0, "span")
    for r in rows:
        r["span_color"] = mix(DIM, TYPE, spans)
    expr_table(cv, rows, cols=("id", "src", "span", "res", "type"),
               headers={"id": "id", "src": "source", "span": "byte span", "res": "means", "type": "type"},
               colpos={"span": 330, "res": 500, "type": 700})
    q = c.ri(1, "all")
    for i in range(6):
        y = row_y(i) + 8
        cv.text(TX + 500, y, "?", 22, ERR, q * 0.9, "mono", 600, under=PANEL)
        cv.text(TX + 700, y, "?", 22, ERR, q * 0.9, "mono", 600, under=PANEL)
    p = c.ri(2, "b1")
    A.highlight(cv, 117, 119, TYPE, p)
    cv.arrow(A.line_end(117), (TX + 320, row_y(0)), TYPE, c.ri(2, "bytes", d=0.8), 1, 2, "h")
    # byte ruler under the code line
    ra = c.ri(2, "117")
    x0, y0, x1, y1 = A.box(117, 119, 0)
    for k, off in enumerate((117, 119)):
        xx = x0 if k == 0 else x1
        cv.line([(xx, y1 + 6), (xx, y1 + 22)], TYPE, 2, ra)
        cv.text(xx + (-4 if k == 0 else 4), y1 + 44, str(off), 18, TYPE, ra, "mono", 500, anchor="rs" if k == 0 else "ls")
    knows_box(cv, c)


def beat_records(cv, c):
    lines_dim = {i: 1 - 0.6 * c.ri(1, "records") * (i > 4) for i in range(len(A.lines))}
    A.draw(cv, line_alpha=lines_dim)
    order_strip(cv, 1010, 186, 846, active=("records" if c.t > c.at(1, "records") else None), a=c.r(0.3))
    hb, he = A.find("Header")
    t_name = c.at(2, "Header")
    t_kind = c.at(3, "u8")
    t_len = c.at(3, "u16")
    rec_card(cv, 0, a=c.ri(2, "registers", d=0.5), title_a=c.r(t_name + 0.6, 0.3),
             rows_a=(c.r(t_kind - 0.4, 0.4), c.r(t_len - 0.4, 0.4)),
             types_a=(c.r(t_kind + 0.6, 0.3), c.r(t_len + 0.6, 0.3)))
    A.highlight(cv, hb, he, TYPE, c.r(t_name - 0.3, 0.4))
    kb, ke = A.find("u8")
    lb, le = A.find("u16")
    A.highlight(cv, kb, ke, TYPE, c.r(t_kind - 0.3, 0.4))
    A.highlight(cv, lb, le, TYPE, c.r(t_len - 0.3, 0.4))
    x0, y0, x1, y1, sz = rec_layout(0)
    for (b, e, t, row) in ((hb, he, t_name, 0), (kb, ke, t_kind, 1), (lb, le, t_len, 2)):
        p = c.r(t, 0.7)
        if 0 < p < 1:
            dst_x = x0 + 18 if row == 0 else x0 + 36 + cv.tw("length  ", sz, "mono")
            flying_chip(cv, A.src[b:e], A.box(b, e), (dst_x, y0 + 28 + sz * 1.6 * (row + 1)), p, TYPE, 28, sz)
    sa = c.ri(4, "checked")
    cv.text(1010, 500, "Stored as checked data. Every later pass reads it from here.", 21, OK, sa, "sans", 500)
    knows_box(cv, c)


def sig_span(code, name):
    b = code.src.index(name)
    line_end = code.src.index("\n", b)
    return b, line_end


def beat_signatures(cv, c):
    dim = c.ri(0, "before")
    la = {i: 1 - 0.65 * dim * (i in (6, 7, 11)) - 0.6 * (i <= 4) * 0 for i in range(len(A.lines))}
    A.draw(cv, line_alpha=la)
    order_strip(cv, 1010, 186, 846, active="signatures", done=("imports", "records", "variants"))
    rec_card(cv, 0, a=0.6)
    t0 = c.at(2, "decode_header")
    t1 = c.at(3, "join_be")
    fn_card(cv, 0, a=c.r(t0 - 0.6, 0.5), rows_a=(c.r(t0, 0.5), c.r(t1, 0.5)),
            hl={0: c.r(t0, 0.4) * (1 - c.r(t1, 0.4)), 1: c.r(t1, 0.4)})
    s1 = A.find("decode_header* = (b0: u8, b1: u8, b2: u8) Header")
    s2 = A.find("join_be = (high: u8, low: u8) u16")
    A.highlight(cv, *s1, NAME, c.r(t0 - 0.2, 0.4) * (1 - c.r(t1, 0.4) * 0.6))
    A.highlight(cv, *s2, NAME, c.r(t1 - 0.2, 0.4))
    x0, y0, x1, y1, sz = fn_layout(0)
    cv.arrow(A.mid_right(*s1), (x0 - 4, y0 + 28 + sz * 1.7 * 1.4 - 8), NAME, c.r(t0, 0.8), 1, 2)
    cv.arrow(A.mid_right(*s2), (x0 - 4, y0 + 28 + sz * 1.7 * 2.4 - 8), NAME, c.r(t1, 0.8), 1, 2)
    # bodies unread
    ba = c.ri(4, "body")
    for ln in (6, 7, 11):
        y = CY + ln * A.lh
        cv.text(CX + 720, y - 2, "unread", 16, FAINT, ba * (1 if ln != 7 else 0), "sans", 600)
    # forward call note
    fa = c.ri(1, "forward")
    jb = A.find("join_be(b1, b2)")
    A.highlight(cv, *jb, TYPE, fa * (1 - c.r(t0 - 0.5, 0.5)), "under")
    cv.arrow(A.mid_bottom(*jb), (CX + 40, CY + 10 * A.lh - 28), TYPE, fa * (1 - c.r(t0 - 0.5, 0.5)), 1, 2, "arc", dashed=True)
    cv.text(1010, 720, "A call can name a function that is defined later,", 21, DIM, fa, "sans", 500)
    cv.text(1010, 750, "because its signature is already in this table.", 21, DIM, fa, "sans", 500)
    knows_box(cv, c)


# ---- the body walk shares one scene; each beat supplies a progress state
def body_scene(cv, c, st):
    code = st.get("code", A)
    code.draw(cv, line_alpha=st.get("line_alpha", {}))
    order_strip(cv, 1010, 186, 846, active="bodies",
                done=("imports", "records", "variants", "signatures", "traits", "impls", "natives"),
                a=1 - st.get("strip_out", 0))
    cp = st.get("compact", 1)
    fn_anchor = fn_card(cv, cp, hl=st.get("fn_hl"))
    rec_card(cv, cp, marks=st.get("rec_marks"), hl=st.get("rec_hl"), length_type="u16")
    scope_anchor = scope_card(cv, st.get("scope_a", (1, 1, 1, 0)), a=st.get("scope_card_a", 1), hl=st.get("scope_hl"))
    expr_table(cv, st["rows"], title=st.get("title", "pending_  ·  checked in id order"), a=st.get("table_a", 1),
               cursor=st.get("cursor"), title_color=st.get("title_color", DIM))
    for (frm, to, col, p, mode) in st.get("arrows", []):
        cv.arrow(frm, to, col, p, 1, 2.2, mode)
    for (b, e, col, a, style) in st.get("hl", []):
        code.highlight(cv, b, e, col, a, style)
    return fn_anchor, scope_anchor


def walk_rows(done_through=-1, partial=None):
    rows = []
    for i, (eid, src, (b, e)) in enumerate(EXPRS):
        res, typ = RESOLVED[i]
        r = {"id": eid, "src": src, "span": f"[{b},{e})", "src_color": CODE, "res": res, "type": typ,
             "res_a": 1 if i <= done_through else 0, "type_a": 1 if i <= done_through else 0}
        if partial and i in partial:
            r.update(partial[i])
        rows.append(r)
    return rows


def beat_bind(cv, c):
    compact = c.ri(0, "body loop", d=1.0)
    scope_a = c.ri(1, "opens", d=0.5)
    t = [c.at(2, "b0"), c.at(2, "b1"), c.at(2, "b2")]
    srows = (c.r(t[0], 0.4), c.r(t[1], 0.4), c.r(t[2], 0.4), 0)
    pa = c.ri(2, "b0")
    sig = A.find("b0: u8, b1: u8, b2: u8")
    st = {"compact": compact, "rows": walk_rows(), "table_a": c.ri(1, "BodyChecker"),
          "scope_card_a": scope_a, "scope_a": srows,
          "line_alpha": {i: 0.35 if i >= 10 or i <= 3 else 1 for i in range(13)},
          "hl": [(*sig, NAME, pa * (1 - c.ri(2, "straight", d=1.5)), "fill")],
          "arrows": [], "fn_hl": {0: c.ri(2, "signature")}}
    fa, sa = body_scene(cv, c, st)
    for k in range(3):
        b, e = A.find(f"b{k}: u8")
        st_a = c.r(t[k], 0.7)
        cv.arrow(A.mid_bottom(b, e), (sa[k][0], sa[k][1]), NAME, st_a * (1 - c.ri(2, "straight", off=1.2, d=0.8)), 1, 2, "v")
    knows_box(cv, c)


def beat_walk(cv, c):
    t_e0 = c.at(1, "e0")
    t_e1 = c.at(2, "e1")
    t_e2 = c.at(3, "e2")
    t_fn = c.at(3, "function table")
    t_sig = c.at(4, "Two")
    t_ty = c.at(5, "u16")
    cursor = -1
    if c.t > t_e0 - 0.3:
        cursor = 0
    if c.t > t_e1 - 0.2:
        cursor = 1
    if c.t > t_e2 - 0.2:
        cursor = 2
    partial = {
        0: {"res_a": c.r(c.at(1, "parameter 1"), 0.4), "type_a": c.r(c.at(1, "a u8"), 0.4)},
        1: {"res_a": c.r(c.at(2, "parameter"), 0.4), "type_a": c.r(c.at(2, "parameter") + 0.4, 0.4)},
        2: {"res_a": c.r(t_fn + 0.3, 0.4), "type_a": c.r(t_ty, 0.4)},
    }
    rows = walk_rows(-1, partial)
    for i in range(3):
        rows[i]["hl"] = 1 if cursor == i else 0
    e0, e1, e2 = EXPRS[0][2], EXPRS[1][2], EXPRS[2][2]
    hl = [(*e0, NAME, c.r(t_e0, 0.3) * (1 - c.r(t_e1, 0.3)), "fill"),
          (*e1, NAME, c.r(t_e1, 0.3) * (1 - c.r(t_e2, 0.3)), "fill"),
          (*e2, NAME, c.r(t_e2, 0.3), "fill")]
    jb = A.find("join_be = (high: u8, low: u8) u16")
    sig_p = c.r(t_sig, 0.4)
    hl.append((*jb, TYPE, sig_p, "fill"))
    st = {"rows": rows, "cursor": cursor, "hl": hl,
          "line_alpha": {i: 0.35 if i <= 3 else (0.35 if i == 12 else 1) for i in range(13)},
          "scope_hl": {1: c.r(c.at(1, "searches"), 0.3) * (1 - c.r(t_e1, 0.3)),
                       2: c.r(t_e1 + 0.3, 0.3) * (1 - c.r(t_e2, 0.3))},
          "fn_hl": {1: c.r(t_fn, 0.4)}}
    fa, sa = body_scene(cv, c, st)
    # lookups: row → scope entry / function row
    cv.arrow(cell("res", 0), (sa[1][0] + 20, sa[1][1] - 14), NAME,
             c.r(c.at(1, "searches"), 0.7) * (1 - c.r(t_e1, 0.4)), 1, 2.2, "v")
    cv.arrow(cell("res", 1), (sa[2][0] + 20, sa[2][1] - 14), NAME,
             c.r(t_e1 + 0.2, 0.7) * (1 - c.r(t_e2, 0.4)), 1, 2.2, "v")
    # e2: not local, not record, function table
    if c.t < t_fn + 0.3:
        miss = None
        if c.t > c.at(3, "isn't a record"):
            miss = "not a record"
        elif c.t > c.at(3, "isn't a local"):
            miss = "not a local"
        if miss:
            cv.text(TX + COLS["res"], row_y(2) + 8, miss, 21, ERR, 0.9, "mono", 430, under=mix(PANEL, NAME, 0.13))
    cv.arrow(cell("res", 2), (fa[1][0] + 30, fa[1][1] - 14), NAME, c.r(t_fn, 0.8), 1, 2.2, "v")
    # argument check: count and types
    fx0, fy0, fx1, fy1, fsz = fn_layout(1)
    checks = [("2 args", c.at(4, "two given")), ("b1:u8", c.at(4, "both u8")), ("b2:u8", c.at(4, "both u8") + 0.5)]
    for k, (lab, tt) in enumerate(checks):
        a = c.r(tt, 0.4)
        yy = fy0 + 28 + fsz * 1.7 * 3.6
        xx = fx0 + 20 + k * 165
        cv.text(xx, yy, lab, 18, OK, a, "mono", 480, under=PANEL)
        cv.check(xx + cv.tw(lab, 18, "mono") + 8, yy - 6, OK, a, size=12, under=PANEL)
    # type flies from signature result to row
    p = c.r(t_ty - 0.6, 0.8)
    if 0 < p < 1:
        rb, re_ = A.find("u16 {")
        flying_chip(cv, "u16", A.box(rb, rb + 3), cell("type", 2, True)[0:1] + (row_y(2) + 8,), p, TYPE, 28, 21)
    knows_box(cv, c)


def beat_let(cv, c):
    rows = walk_rows(2)
    lb, le = A.find("length =")
    t = c.at(0, "binds")
    st = {"rows": rows, "cursor": 2,
          "scope_a": (1, 1, 1, c.r(t, 0.5)),
          "scope_hl": {3: c.r(t, 0.4)},
          "line_alpha": {i: 0.35 if i <= 3 or i >= 10 else 1 for i in range(13)},
          "hl": [(lb, lb + 6, NAME, c.r(t - 0.3, 0.4), "fill"), (*EXPRS[2][2], NAME, c.ri(1, "e2"), "under")]}
    st["rows"][2]["hl"] = c.ri(1, "e2")
    fa, sa = body_scene(cv, c, st)
    cv.arrow(A.line_end(lb), (sa[3][0], sa[3][1]), NAME, c.r(t, 0.8), 1, 2, "h")
    cv.arrow((sa[3][0] + 240, sa[3][1] - 14), (cell("res", 2, True)[0] + 140, row_y(2) + 14), NAME,
             c.ri(1, "reference", d=0.8), 1, 2, "v")
    cv.text(SX0 + 470, SY0 + 178, "no copy: a reference to e2", 17, DIM, c.ri(1, "copy"), "sans", 500, under=PANEL)
    knows_box(cv, c)


def beat_tail(cv, c):
    t3 = c.at(1, "e3")
    t4 = c.at(1, "e4")
    t5 = c.at(2, "e5")
    t_rec = c.at(2, "record")
    t_kind = c.at(4, "kind")
    t_len = c.at(4, "length")
    t_ret = c.at(5, "Header")
    cursor = 2
    if c.t > t3 - 0.2:
        cursor = 3
    if c.t > t4 - 0.2:
        cursor = 4
    if c.t > t5 - 0.2:
        cursor = 5
    partial = {
        3: {"res_a": c.r(t3 + 0.5, 0.4), "type_a": c.r(t3 + 0.9, 0.4)},
        4: {"res_a": c.r(t4 + 0.6, 0.4), "type_a": c.r(t4 + 1.0, 0.4)},
        5: {"res_a": c.r(t_rec, 0.4), "type_a": c.r(t_ret, 0.4),
            "mark": ("ok", c.ri(5, "passes"))},
    }
    rows = walk_rows(2, partial)
    for i in range(3, 6):
        rows[i]["hl"] = 1 if cursor == i else 0
    hl = [(*EXPRS[3][2], NAME, c.r(t3, 0.3) * (1 - c.r(t4, 0.3)), "fill"),
          (*EXPRS[4][2], NAME, c.r(t4, 0.3) * (1 - c.r(t5, 0.3)), "fill"),
          (*EXPRS[5][2], NAME, c.r(t5, 0.3) * (1 - c.r(t_kind - 0.5, 0.3)), "under")]
    ka = c.r(t_kind, 0.3) * (1 - c.r(t_len, 0.3))
    la = c.r(t_len, 0.3) * (1 - c.r(t_ret, 0.3))
    hl += [(*EXPRS[3][2], OK, ka, "fill"), (*EXPRS[4][2], OK, la, "fill")]
    ret = A.find("Header {")
    hl.append((ret[0], ret[0] + 6, TYPE, c.r(t_ret, 0.4), "fill"))
    marks = {"kind": ("ok", c.r(t_kind + 0.6, 0.4), "e3: u8"), "length": ("ok", c.r(t_len + 0.8, 0.4), "e4: u16")}
    st = {"rows": rows, "cursor": cursor, "hl": hl, "rec_marks": marks, "scope_a": (1, 1, 1, 1),
          "rec_hl": {"kind": ka, "length": la},
          "scope_hl": {0: c.r(t3 + 0.2, 0.3) * (1 - c.r(t4, 0.3)), 3: c.r(t4 + 0.2, 0.3) * (1 - c.r(t5, 0.3))},
          "line_alpha": {i: 0.35 if i <= 3 or i >= 10 else 1 for i in range(13)}}
    fa, sa = body_scene(cv, c, st)
    cv.arrow(cell("res", 3), (sa[0][0] + 20, sa[0][1] - 14), NAME, c.r(t3 + 0.2, 0.6) * (1 - c.r(t4, 0.3)), 1, 2.2, "v")
    cv.arrow(cell("res", 4), (sa[3][0] + 20, sa[3][1] - 14), NAME, c.r(t4 + 0.2, 0.6) * (1 - c.r(t5, 0.3)), 1, 2.2, "v")
    x0, y0, x1, y1, sz = rec_layout(1)
    cv.arrow((TX + COLS["res"] + 140, row_y(5) + 16), (x0 + 60, y0 + 4), TYPE, c.r(t_rec, 0.8), 1, 2.2, "v")
    # return check
    ra = c.ri(5, "matches")
    cv.text(SX0 + 22, SY1 - 18, "check_return:", 19, DIM, ra, "mono", 450, under=PANEL)
    cv.segs(SX0 + 190, SY1 - 18, [("Header", TYPE), (" == ", PUNCT), ("Header", TYPE), ("  (declared result)", DIM)], 19, ra, under=PANEL)
    knows_box(cv, c)


def beat_freeze(cv, c):
    fr = c.ri(0, "frozen", d=0.8)
    rows = walk_rows(5)
    rows[5]["mark"] = ("ok", 1)
    for r in rows:
        r["res_color"] = mix(NAME, OK, fr * 0.3)
    title = "CheckedFunction.expressions  ·  {span, type, node}" if fr > 0.5 else "pending_  ·  checked in id order"
    own = c.ri(1, "check_ownership")
    nxt = c.ri(1, "join_be")
    la = {i: (0.35 if i <= 3 else 1) for i in range(13)}
    for i in (10, 11, 12):
        la[i] = 0.35 + 0.65 * nxt
    for i in (5, 6, 7, 8):
        la[i] = 1 - 0.5 * nxt
    st = {"rows": rows, "title": title, "scope_a": (1, 1, 1, 1), "scope_card_a": 1 - 0.75 * own, "title_color": OK if fr > 0.5 else DIM, "line_alpha": la,
          "table_a": 1}
    body_scene(cv, c, st)
    cv.line([(CX - 26, CY + 5 * A.lh - 30), (CX - 26, CY + 8 * A.lh + 8)], OK, 4, fr)
    cv.rect(SX0 + 240, SY0 + 70, SX0 + 600, SY0 + 126, fill=mix(BG, OK, 0.12), outline=OK, r=10, a=own)
    cv.text(SX0 + 262, SY0 + 106, "check_ownership", 22, OK, own, "mono", 500)
    cv.check(SX0 + 560, SY0 + 97, OK, own)
    cv.line([(CX - 26, CY + 10 * A.lh - 30), (CX - 26, CY + 12 * A.lh + 8)], TEAL, 4, nxt)
    cv.text(CX + 640, CY + 10 * A.lh, "next", 18, TEAL, nxt, "sans", 600)
    knows_box(cv, c)


IR = Code(IR_TEXT, 1030, 300, 21, 38, plain=True)


def ir_colored(cv, a=1.0, la=None):
    la = la or {}
    for ln, text in enumerate(IR.lines):
        y = IR.y + ln * IR.lh
        x = IR.x
        aa = a * la.get(ln, 1)
        for tok in tokenize_ir(text):
            s, col = tok
            cv.text(x, y, s, IR.size, col, aa, "mono", 430, under=PANEL)
            x += len(s) * IR.cw


def tokenize_ir(text):
    out = []
    import re
    for m in re.finditer(r"r\d+|u8|u16|Header|fn|call|record|return|zext|shl|or|exported|->|[A-Za-z_]+|\d+|\s+|.", text):
        s = m.group(0)
        if re.fullmatch(r"r\d+", s):
            col = OK
        elif s in ("u8", "u16", "Header"):
            col = TYPE
        elif s in ("fn", "call", "record", "return", "zext", "shl", "or"):
            col = META if False else TEAL
        elif s.isdigit():
            col = NUM
        elif s.strip() == "" or not s.isalnum():
            col = PUNCT
        else:
            col = CODE
        out.append((s, col))
    return out


IR.toks = [tokenize_ir(ln) for ln in IR.lines]
IR.recolor()


def beat_ir(cv, c):
    la = {i: 0.35 if i <= 3 else 1 for i in range(13)}
    for i in (10, 11, 12):
        la[i] = 0.5
    A.draw(cv, line_alpha=la)
    card(cv, 1010, 238, 1856, 720, "zen --emit=ir hdr.z", a=c.r(0, 0.6))
    reveal = [c.at(0, "lower"), c.at(1, "registers"), c.at(2, "r3"), c.at(4, "record"), c.at(4, "returned")]
    lmap = {0: reveal[1] - 0.6, 1: reveal[2] - 0.3, 2: reveal[3] - 0.3, 3: reveal[4] - 0.3}
    ia = {ln: c.r(lmap.get(ln, reveal[4] + 0.6), 0.5) * (1 if ln <= 3 else 0.45) for ln in range(len(IR.lines))}
    IR.draw(cv, line_alpha=ia)
    # parameters → registers
    tp = c.at(1, "r0")
    for k in range(3):
        b, e = A.find(f"b{k}: u8")
        rb, re_ = IR.find(f"r{k}: u8")
        p = c.r(tp + k * 0.45, 0.8)
        A.highlight(cv, b, b + 2, NAME, p)
        IR.highlight(cv, rb, rb + 2, OK, p)
        cv.arrow(A.mid_right(b, b + 2), IR.mid_left(rb, rb + 2), OK, p * (1 - c.r(c.at(2, "call"), 0.5)), 0.8, 1.8, "h")
    # call → r3
    t3 = c.at(2, "r3")
    cb, ce = EXPRS[2][2]
    r3 = IR.find("r3: u16")
    p = c.r(t3 - 0.4, 0.8)
    A.highlight(cv, cb, ce, NAME, p * (1 - c.r(c.at(3, "length"), 0.4)))
    IR.highlight(cv, r3[0], r3[0] + 2, OK, p)
    cv.arrow(A.mid_right(cb, ce), IR.mid_left(r3[0], r3[0] + 2), OK, p * (1 - c.r(c.at(3, "length"), 0.4)), 1, 2, "h")
    # length → r3 (no register)
    tl = c.at(3, "length")
    lb, le = EXPRS[4][2]
    rr = IR.find("r3)")
    p = c.r(tl, 0.8)
    A.highlight(cv, lb, le, TYPE, p * (1 - c.r(c.at(4, "record"), 0.4)))
    IR.highlight(cv, rr[0], rr[0] + 2, TYPE, c.ri(3, "lowers", d=0.4))
    cv.arrow(A.mid_bottom(lb, le), IR.mid_bottom(rr[0], rr[0] + 2), TYPE, c.ri(3, "reference", d=0.9) * (1 - c.r(c.at(4, "record") + 0.8, 0.4)), 1, 2.2, "arc")
    na = c.ri(3, "no register")
    cv.text(1010, 780, "length has no register of its own:", 22, TYPE, na, "sans", 500)
    cv.segs(1010, 816, [("LocalRef{e2}", NAME), ("  →  ", PUNCT), ("value of e2", DIM), ("  =  ", PUNCT), ("r3", OK)], 22, na)
    eb = EXPRS[5][2]
    A.highlight(cv, *eb, OK, c.ri(4, "record") * (1 - c.ri(4, "returned", off=1.0)), "under")
    cv.text(1010, 890, "No names, no scopes. Every value is a typed register.", 22, DIM, c.ri(1, "gone"), "sans", 500)
    knows_box(cv, c)


def beat_error(cv, c):
    edit = c.ri(0, "Pass", d=0.6)
    la = {i: 0.35 if i <= 3 or i >= 10 else 1 for i in range(13)}
    la_old = dict(la)
    la_old[7] = 1 - edit
    la_new = {i: 0 for i in range(13)}
    la_new[7] = edit
    t_re = c.at(1, "replays")
    t_e4 = c.at(2, "e4")
    t_c = c.at(3, "constrain")
    t_throw = c.at(3, "throws")
    t_span = c.at(3, "Bytes")
    replay = clamp((c.t - t_re) / 1.6)
    done = int(replay * 4) - 1 if c.t > t_re else -1
    rows = walk_rows(min(done, 3))
    rows[4].update({"src": "b1", "span": "[155,157)", "res": "ParameterRef{1}" if c.t > t_e4 else "",
                    "type": "u8", "type_a": c.r(t_e4 + 0.5, 0.4), "res_a": c.r(t_e4, 0.4),
                    "type_color": ERR, "hl": c.r(t_e4, 0.3), "hl_color": ERR,
                    "mark": ("err", c.r(t_throw, 0.4))})
    rows[5].update({"res_a": 0, "type_a": 0, "a": 1 - 0.5 * c.r(t_throw, 0.4)})
    for i in range(4):
        rows[i]["mark"] = ("ok", c.r(t_re + i * 0.4, 0.3))
    cursor = None if c.t < t_re else min(4, max(0, done + 1))
    rec_marks = {"kind": ("ok", c.r(t_c - 0.3, 0.4), "e3: u8"),
                 "length": ("err", c.r(t_c + 0.4, 0.4), "e4: u8")}
    st = {"rows": rows, "cursor": cursor, "rec_marks": rec_marks, "line_alpha": la_old, "scope_a": (1, 1, 1, 1),
          "rec_hl": {"length": c.r(t_c, 0.3)}, "scope_card_a": 1 - c.r(t_throw - 0.3, 0.4),
          "hl": []}
    body_scene(cv, c, st)
    BAD.draw(cv, line_alpha=la_new)
    bb = (155, 157)
    BAD.highlight(cv, *bb, ERR, edit * (1 - c.r(t_re, 0.3)) + c.r(t_span, 0.4), "fill")
    # constrain call
    ca = c.r(t_c, 0.5)
    cv.text(TX + COLS["type"] + 36, row_y(4) + 8, "≠ u16", 21, ERR, ca, "mono", 500, under=mix(PANEL, ERR, 0.13))
    # diagnostic card replaces scope card
    da = c.r(t_throw, 0.5)
    card(cv, SX0, SY0, SX1, SY1, "throw", color=ERR, a=da, title_color=ERR)
    cv.segs(SX0 + 22, SY0 + 80, [("Diagnostic", TEXT), ("{ ", PUNCT)], 22, da, under=PANEL)
    cv.segs(SX0 + 52, SY0 + 118, [("code: ", DIM), ("OperandTypeMismatch", ERR), (",", PUNCT)], 22, da, under=PANEL)
    cv.segs(SX0 + 52, SY0 + 156, [("span: ", DIM), ("[155,157)", TYPE)], 22, c.r(t_span - 0.4, 0.4), under=PANEL)
    cv.segs(SX0 + 22, SY0 + 186, [("}", PUNCT)], 22, da, under=PANEL)
    knows_box(cv, c)


def beat_report(cv, c):
    la = {i: 0.35 if i <= 3 else 1 for i in range(13)}
    la[7] = 0
    never = c.ri(0, "never")
    for i in (10, 11, 12):
        la[i] = 0.35 * (1 - 0.6 * never)
    A.draw(cv, line_alpha=la)
    BAD.draw(cv, only={7})
    cv.text(CX + 600, CY + 11 * A.lh, "never checked", 18, ERR, never, "sans", 600)
    cv.line([(CX - 6, CY + 11 * A.lh - 10), (CX + 560, CY + 11 * A.lh - 10)], ERR, 2, never * 0.6)
    # the diagnostic card stays, terminal appears
    card(cv, SX0, 238, SX1, 434, "returned from check()", color=ERR, title_color=ERR)
    cv.segs(SX0 + 22, 238 + 80, [("Diagnostic", TEXT), ("{ ", PUNCT), ("OperandTypeMismatch", ERR), (", ", PUNCT)], 22, 1, under=PANEL)
    sp = c.ri(1, "offsets")
    cv.segs(SX0 + 52, 238 + 118, [("span: ", DIM), ("[155,157)", mix(TYPE, TEXT, sp))], 22, 1, under=PANEL)
    cv.segs(SX0 + 22, 238 + 156, [("}", PUNCT)], 22, 1, under=PANEL)
    ta = c.ri(1, "driver")
    card(cv, SX0, 470, SX1, 610, "terminal", a=ta, fill=(8, 10, 15))
    cv.text(SX0 + 22, 470 + 64, "$ zen --emit=ir hdr_bad.z", 20, DIM, ta, "mono", 430, under=(8, 10, 15))
    parts = [("hdr_bad.z", TEXT, c.ri(1, "file name")), (":", PUNCT, c.ri(1, "file name")),
             ("155-157", TYPE, c.ri(1, "offsets")), (": operands must have the same type", ERR, c.ri(1, "message")),
             (": b1", NAME, c.ri(1, "source text"))]
    x = SX0 + 22
    for s, col, a in parts:
        cv.text(x, 470 + 104, s, 20, col, a, "mono", 480, under=(8, 10, 15))
        x += cv.tw(s, 20, "mono", 480)
    BAD.highlight(cv, 155, 157, ERR, 1, "wave")
    BAD.highlight(cv, 155, 157, NAME, c.ri(1, "source text"), "fill")
    p = c.ri(2, "attached", d=1.0)
    cv.arrow((SX0 + 52, 238 + 112), BAD.mid_right(155, 157), TYPE, p, 1, 2.4, "h")
    pa = c.ri(2, "failing")
    cv.text(1010, 690, "The span was set by read_ast.", 22, TEXT, pa, "sans", 500)
    cv.text(1010, 724, "Sema never computes a location; it hands back", 22, DIM, pa, "sans", 450)
    cv.text(1010, 758, "the span of the expression that failed.", 22, DIM, pa, "sans", 450)
    knows_box(cv, c)


RECAP = [
    ("Parse → AST", "the shape of each function; byte spans", "what names mean; any type", 1),
    ("check_records", "Header: kind u8, length u16", "functions", 2),
    ("signature pass", "every function's parameters and result", "whether any body is valid", 3),
    ("BodyChecker", "what each name means; each expression's type", "ownership; lowering", 4),
    ("check_ownership", "moves and borrows in the checked body", "lowering", 5),
    ("IrModule::lower", "registers and typed operations", "nothing: names are gone", 5),
]


def recap_table(cv, c, rows, extra=None):
    x_pass, x_know, x_need = 96, 520, 1260
    y0 = 236
    cv.text(x_know, y0, "KNOWS", 15, OK, 1, "sans", 700)
    cv.text(x_need, y0, "STILL NEEDS", 15, TYPE, 1, "sans", 700)
    y = y0 + 52
    for k, row in enumerate(rows):
        name, knows, needs, a, col = row
        h = 96
        if a > 0.01:
            cv.rect(x_pass - 24, y - 10, W - 72, y + h - 18, fill=mix(BG, col, 0.07), outline=mix(BG, col, 0.5), r=10, a=a)
            cv.text(x_pass, y + 46, name, 24, col, a, "mono", 520)
            cv.text(x_know, y + 46, knows, 23, TEXT, a, "sans", 450)
            cv.text(x_need, y + 46, needs, 23, DIM, a, "sans", 450)
        y += h


def beat_recap(cv, c):
    rows = []
    for k, (n, kn, ne, s) in enumerate(RECAP):
        off = 1.8 if k == 5 else 0
        rows.append((n, kn, ne, c.r(c.at(s) + off, 0.5), TEAL))
    recap_table(cv, c, rows)


# ---------------------------------------------------------------- proposal
def beat_proposal(cv, c):
    a1 = c.ri(1, "Today", d=0.5)
    A.draw(cv, a=0.4)
    cv.text(1010, 250, "TODAY  ·  current compiler behavior", 16, TEAL, a1, "sans", 700)
    rows = [("grammar.js", "meta_expression:  '@meta' '(' argument ')'", "parses", OK, c.ri(1, "parser accepts")),
            ("read_ast", "expression is outside the bootstrap subset", "rejects", ERR, c.ri(1, "rejects"))]
    for k, (who, what, verdict, col, a) in enumerate(rows):
        y = 300 + k * 110
        card(cv, 1010, y, 1856, y + 90, None, color=col, a=a)
        cv.text(1032, y + 38, who, 20, col, a, "mono", 520, under=PANEL)
        cv.text(1032, y + 70, what, 19, TEXT, a, "mono", 430, under=PANEL)
        cv.text(1830, y + 38, verdict, 17, col, a, "sans", 700, anchor="rs", under=PANEL)
    ta = c.ri(1, "expression is outside")
    card(cv, 1010, 540, 1856, 660, "terminal", a=ta, fill=(8, 10, 15))
    cv.text(1032, 600, "$ zen --emit=ir m.z", 19, DIM, ta, "mono", 430, under=(8, 10, 15))
    cv.text(1032, 636, "m.z:21-29: expression is outside the bootstrap subset: @meta(n)", 17, ERR, ta, "mono", 430, under=(8, 10, 15))
    pa = c.ri(0, "design", d=0.6)
    cv.text(1010, 760, "Everything after this is a proposal.", 26, META, pa, "sans", 650)
    cv.text(1010, 796, "Violet means: not in src/bootstrap.", 20, DIM, pa, "sans", 450)


def morph_code(cv, p, a=1.0, la_b=None):
    """Cross-fade the hand-written body into the @meta version (lines 5+)."""
    la_a = {i: (1 if i <= 4 else 1 - p) for i in range(len(A.lines))}
    A.draw(cv, a=a, line_alpha=la_a)
    lb = {i: (0 if i <= 4 else p) for i in range(len(B.lines))}
    if la_b:
        for k, v in la_b.items():
            lb[k] = lb.get(k, 1) * v
    B.draw(cv, a=a, line_alpha=lb)


def beat_meta_source(cv, c):
    p = c.ri(1, "drop", d=1.2)
    morph_code(cv, p)
    sig = B.find("decode_header*: (b0: u8, b1: u8, b2: u8) Header")
    meta = B.find("@meta(Header).decoder(.BigEndian)")
    sa = c.ri(1, "Keep", d=0.5) * p
    ma = c.ri(2, "@meta", d=0.5)
    B.highlight(cv, *sig, NAME, sa * (1 - 0.5 * ma), "under")
    B.highlight(cv, *meta, META, ma, "fill")
    card(cv, 1010, 300, 1856, 420, None, color=NAME, a=sa)
    cv.text(1032, 345, "declared signature", 20, NAME, sa, "sans", 650, under=PANEL)
    cv.text(1032, 385, "registered by the signature pass, exactly as before", 19, DIM, sa, "sans", 450, under=PANEL)
    card(cv, 1010, 450, 1856, 590, None, color=META, a=ma)
    cv.text(1032, 495, "body supplied by a generator", 20, META, ma, "sans", 650, under=PANEL)
    cv.segs(1032, 535, [("@meta(Header)", META), (" reads the checked record", DIM)], 19, ma, under=PANEL)
    cv.segs(1032, 568, [(".decoder(.BigEndian)", META), (" picks the generator and its option", DIM)], 19, ma, under=PANEL)
    cv.arrow(B.mid_right(*sig), (1004, 360), NAME, sa, 1, 2, "h")
    cv.arrow(B.mid_bottom(*meta), (1004, 520), META, c.ri(2, "generator", d=0.8), 1, 2, "h")
    cv.text(1010, 660, "proposed syntax, following the @meta design video", 17, FAINT, ma, "sans", 500)


def beat_meta_slot(cv, c):
    ins = c.ri(2, "slot", d=1.2)
    y = 420
    done_a = c.ri(1, "signatures")
    centers = order_strip(cv, 96, y, 1728, active="bodies" if c.t > c.at(1, "no body") else None,
                          done=("imports", "records", "variants", "signatures", "traits", "impls", "natives") if done_a > 0.5 else (),
                          meta_p=ins, size=19, h=56)
    # brackets
    xs = [centers[n][0] for n in ("imports", "natives")]
    ba = c.ri(1, "everything", d=0.6)
    x0 = 96
    x1 = centers["natives"][0] + 60 if "natives" in centers else 1200
    cv.line([(x0, y + 80), (x0, y + 92), (x1, y + 92), (x1, y + 80)], OK, 2, ba)
    cv.text((x0 + x1) / 2, y + 130, "checked: records, signatures, traits, impls, natives", 22, OK, ba, "sans", 500, anchor="ms")
    na = c.ri(1, "no body")
    bx = centers["bodies"][0]
    cv.line([(bx - 90, y + 80), (bx - 90, y + 92), (bx + 90, y + 92), (bx + 90, y + 80)], TYPE, 2, na)
    cv.text(bx, y + 130, "no body checked yet", 22, TYPE, na, "sans", 500, anchor="ms")
    if "@meta" in centers:
        mx, my = centers["@meta"]
        cv.arrow((mx, y - 70), (mx, y - 6), META, ins, 1, 2.5, "v")
        cv.text(mx, y - 84, "expand @meta here", 22, META, ins, "sans", 650, anchor="ms")
    cv.text(96, 680, "check()  in sema.cpp, in the order it runs today, plus one proposed step", 18, DIM, c.ri(0, "order"), "mono", 430)


def beat_meta_reads(cv, c):
    B.draw(cv)
    items = [
        (1, "module.records · Header", [("kind", CODE), (" u8", TYPE), ("   then   ", DIM), ("length", CODE), (" u16", TYPE)], "Header", 0),
        (2, "the signature to satisfy", [("(b0: u8, b1: u8, b2: u8)", TYPE), (" → ", PUNCT), ("Header", TYPE)], "decode_header*:", 0),
        (3, "visible function signatures", [("join_be", NAME), (" (u8, u8) → u16", TYPE)], "join_be = (high: u8, low: u8) u16", 0),
    ]
    card(cv, 1010, 238, 1856, 640, "generator input  ·  read-only", color=META, title_color=META, a=c.ri(0, "read-only", d=0.5))
    for k, (s, title, segs, needle, _) in enumerate(items):
        a = c.ri(s, None, d=0.5)
        y = 300 + k * 110
        cv.text(1034, y + 6, title, 16, DIM, a, "sans", 650, under=PANEL)
        cv.segs(1034, y + 46, segs, 22, a, under=PANEL)
        if k == 0:
            b, e = B.find("Header = {")[0], B.find("}")[1]
            box = (B.box(b, b + 6)[0], B.box(b, b + 6)[1], B.box(e - 1, e)[2], B.box(e - 1, e)[3])
            cv.rect(*box[:2], CX + 330, box[3], outline=META, r=8, w=1.5, a=a * (1 - c.ri(s + 1, None, d=0.4) * 0.6))
            frm = (CX + 330, (box[1] + box[3]) / 2)
        else:
            b, e = B.find(needle)
            if k == 1:
                e = B.find("Header", after=b + 10)[1]
            B.highlight(cv, b, e, META, a * (1 - c.ri(s + 1, None, d=0.4) * 0.6), "fill")
            frm = B.mid_right(b, e)
        cv.arrow(frm, (1004, y + 26), META, a, 1, 2, "h")
    na = c.ri(4, "can't see", d=0.5)
    card(cv, 1010, 670, 1856, 800, "not visible", color=FAINT, a=na)
    for k, s in enumerate(["checked bodies (none exist yet)", "ownership results", "IR"]):
        x = 1034 + [0, 400, 640][k]
        cv.text(x, 750, s, 20, DIM, c.ri(4, ["body", "ownership", "IR"][k], d=0.4), "sans", 450, under=PANEL)
        w = cv.tw(s, 20)
        cv.line([(x, 743), (x + w, 743)], ERR, 2, c.ri(4, ["body", "ownership", "IR"][k], off=0.3, d=0.4) * 0.7)


GX, GY = 1034, 330
GENC = Code(GEN, GX, GY, 24, 40)
# generated expression ids and the declaration each came from (the origin)
GEN_EXPRS = [("e0", "b1", "length: u16"), ("e1", "b2", "length: u16"), ("e2", "join_be(b1, b2)", "length: u16"),
             ("e3", "b0", "kind: u8"), ("e4", "length", "length: u16"), ("e5", "Header(…)", "@meta call")]


def gen_card(cv, a=1.0, la=None, title="generated body  ·  ordinary syntax"):
    card(cv, 1010, 238, 1856, 400, title, color=META, title_color=META, a=a)
    GENC.draw(cv, a=a, line_alpha=la)


def beat_meta_writes(cv, c):
    B.draw(cv)
    l0 = c.ri(1, "kind", d=0.5)
    l1 = c.ri(2, "length", d=0.5)
    gen_card(cv, a=c.ri(0, "writes", d=0.5), la={0: l1, 1: l0})
    kb = B.find("kind: u8")
    lb = B.find("length: u16")
    B.highlight(cv, *kb, TYPE, l0 * (1 - c.ri(2, "length", d=0.4) * 0.7))
    B.highlight(cv, *lb, TYPE, l1 * (1 - c.ri(3, "same", d=0.4) * 0.7))
    gb0 = GENC.find("b0")
    gj = GENC.find("join_be(b1, b2)")
    GENC.highlight(cv, *gb0, TYPE, c.ri(1, "b0", d=0.4) * (1 - c.ri(2, "length", d=0.4)))
    GENC.highlight(cv, *gj, TYPE, c.ri(2, "join_be", d=0.4) * (1 - c.ri(3, "same", d=0.4)))
    cv.arrow(B.mid_right(*kb), GENC.mid_left(*gb0), TYPE, c.ri(1, "b0", d=0.8) * (1 - c.ri(2, "length", d=0.4)), 1, 2, "h")
    cv.arrow(B.mid_right(*lb), GENC.mid_left(*gj), TYPE, c.ri(2, "join_be", d=0.8) * (1 - c.ri(3, "same", d=0.4)), 1, 2, "h")
    # expression table with origins
    ta = c.ri(3, "same", d=0.6)
    oa = c.ri(4, "spans", d=0.6)
    rows = []
    for i, (eid, src, origin) in enumerate(GEN_EXPRS):
        rows.append({"id": eid, "src": src, "span": origin, "span_color": META, "span_a": c.ri(4, "field it came from", off=i * 0.25, d=0.4),
                     "a": c.ri(3, "six", off=i * 0.12, d=0.3)})
    global TY
    old = TY
    TY = 430
    expr_table(cv, rows, title="the same six expressions", a=ta, cols=("id", "src", "span"),
               headers={"id": "id", "src": "source", "span": "origin span"}, colpos={"span": 330})
    ra = c.ri(4, "related", d=0.5)
    cv.segs(1030, row_y(5) + 62, [("related location: ", DIM), ("@meta(Header).decoder(.BigEndian)", META)], 19, ra)
    TY = old
    meta = B.find("@meta(Header).decoder(.BigEndian)")
    B.highlight(cv, *meta, META, ra, "fill")
    cv.text(96, 830, "Generated nodes have no bytes in hdr.z.", 22, TEXT, oa, "sans", 500)
    cv.text(96, 864, "So each one borrows the span of the declaration it came from.", 22, DIM, oa, "sans", 450)


def beat_meta_check(cv, c):
    B.draw(cv)
    gen_card(cv)
    t_walk = c.at(1, "walks")
    replay = clamp((c.t - t_walk) / 3.0)
    rows = []
    for i, (eid, src, origin) in enumerate(GEN_EXPRS):
        res, typ = RESOLVED[i]
        on = replay * 6 > i
        rows.append({"id": eid, "src": src, "span": origin, "span_color": META, "res": res, "type": typ,
                     "res_a": 1 if on else 0, "type_a": 1 if on else 0, "mark": ("ok", 1 if on else 0)})
    global TY
    old = TY
    TY = 430
    expr_table(cv, rows, title="BodyChecker  ·  same code path", cursor=min(5, int(replay * 6)) if 0 < replay < 1 else None,
               headers={"id": "id", "src": "source", "span": "origin", "res": "resolves to", "type": "type"},
               colpos={"span": 300, "res": 470, "type": 690})
    TY = old
    pa = c.ri(1, "binds", d=0.5)
    cv.text(96, 830, "scopes:  b0 b1 b2 → ParameterRef · length → LocalRef{e2}", 19, NAME, pa, "mono", 430)
    cv.text(96, 864, "join_be → module.functions[1] · Header → module.records[0]", 19, NAME, c.ri(1, "join_be", d=0.5), "mono", 430)
    ia = c.ri(2, "lowering", d=0.6)
    card(cv, 96, 890, 930, 1010, None, color=OK, a=ia)
    cv.text(116, 930, "r3: u16 = call join_be(r1, r2)", 19, CODE, ia, "mono", 430, under=PANEL)
    cv.text(116, 964, "r4: Header = record(r0, r3)", 19, CODE, ia, "mono", 430, under=PANEL)
    cv.text(910, 930, "same IR", 18, OK, ia, "sans", 700, anchor="rs", under=PANEL)
    cv.text(910, 964, "as hand-written", 16, DIM, ia, "sans", 500, anchor="rs", under=PANEL)
    ga = c.ri(2, "trusted", d=0.5)
    cv.text(1010, 790, "Nothing the generator returns skips a check.", 22, TEXT, ga, "sans", 600)


def beat_meta_error(cv, c):
    edit = c.ri(0, "widens", d=0.6)
    la_b = {i: 1 for i in range(len(B.lines))}
    la_b[2] = 1 - edit
    B.draw(cv, line_alpha=la_b)
    B32.draw(cv, only={2}, line_alpha={2: edit})
    gen_card(cv, title="generated body  ·  unchanged two-byte read")
    t_c = c.at(1, "constrain")
    t_throw = c.at(1, "Same throw")
    t_pt = c.at(2, "points")
    t_rel = c.at(2, "related")
    rows = []
    for i, (eid, src, origin) in enumerate(GEN_EXPRS):
        res, typ = RESOLVED[i]
        r = {"id": eid, "src": src, "span": origin.replace("u16", "u32") if "length" in origin else origin,
             "span_color": META, "res": res, "type": typ}
        if i == 4:
            r.update({"type_color": ERR, "hl": c.r(t_c, 0.3), "hl_color": ERR,
                      "type": "u16 ≠ u32" if c.t > t_c + 0.8 else "u16"})
        if i == 5:
            r.update({"a": 0.5, "res_a": 0, "type_a": 0})
        rows.append(r)
    global TY
    old = TY
    TY = 430
    expr_table(cv, rows, title="BodyChecker", headers={"id": "id", "src": "source", "span": "origin", "res": "resolves to", "type": "type"},
               colpos={"span": 300, "res": 470, "type": 690})
    span_cell = (TX + 290, row_y(4))
    TY = old
    lb = B32.find("length: u32")
    B32.highlight(cv, *lb, ERR, c.r(t_pt, 0.4), "fill")
    meta = B.find("@meta(Header).decoder(.BigEndian)")
    B.highlight(cv, *meta, META, c.r(t_rel, 0.4), "under")
    cv.arrow((TX + 290, row_y(4) + 4), B32.mid_right(*lb), ERR, c.r(t_pt, 0.9), 1, 2.4, "h")
    # proposed diagnostic output
    da = c.r(t_pt + 0.4, 0.5)
    card(cv, 96, 800, 1856, 950, "terminal  ·  proposed output", color=META, title_color=META, a=da, fill=(8, 10, 15))
    fb, fe = lb
    mb, me = meta
    x = cv.segs(118, 868, [("hdr.z:", TEXT), (f"{fb}-{fe}", TYPE), (": operands must have the same type", ERR), (": length: u32", NAME)], 20, da, under=(8, 10, 15))
    cv.segs(150, 906, [("related: ", DIM), (f"hdr.z:{mb}-{me}", TYPE), (": generated by ", DIM), ("@meta(Header).decoder(.BigEndian)", META)], 20, c.r(t_rel, 0.5), under=(8, 10, 15))
    na = c.ri(3, "one span", d=0.5)
    cv.segs(118, 1000, [("struct Diagnostic { code; span; expected_scalar; ", CODE), ("related;", META), (" }", CODE),
                        ("   ← today it holds one span", DIM)], 19, na)


def beat_meta_recap(cv, c):
    a0 = c.ri(1, "step", d=0.6)
    a1 = c.ri(2, "origin", d=0.6)
    order_strip(cv, 96, 250, 1728, active=None, meta_p=1, size=19, h=56, a=a0,
                done=("imports", "records", "variants", "signatures", "traits", "impls", "natives", "bodies"))
    cv.text(96, 380, "one step", 30, META, a0, "sans", 700)
    cv.text(96, 420, "after natives, before bodies: read checked declarations, return body syntax", 23, TEXT, a0, "sans", 450)
    cv.text(96, 530, "one field", 30, META, a1, "sans", 700)
    cv.segs(96, 576, [("Expr { span, ", CODE), ("origin", META), (", node }", CODE), ("     Diagnostic { code, span, ", CODE), ("related", META), (" }", CODE)], 23, a1)
    cv.text(96, 616, "so generated nodes point at real source", 23, TEXT, a1, "sans", 450)
    ua = c.ri(2, "already", d=0.6)
    cv.text(96, 740, "unchanged", 30, TEAL, ua, "sans", 700)
    cv.text(96, 784, "read_ast spans · check_records · signature pass · BodyChecker · constrain · check_ownership · IrModule::lower", 21, DIM, ua, "mono", 430)


BEAT_FN = {
    "intro": beat_intro, "parse": beat_parse, "parse_knows": beat_parse_knows, "records": beat_records,
    "signatures": beat_signatures, "bind": beat_bind, "walk": beat_walk, "let": beat_let, "tail": beat_tail,
    "freeze": beat_freeze, "ir": beat_ir, "error": beat_error, "report": beat_report, "recap": beat_recap,
    "proposal": beat_proposal, "meta_source": beat_meta_source, "meta_slot": beat_meta_slot,
    "meta_reads": beat_meta_reads, "meta_writes": beat_meta_writes, "meta_check": beat_meta_check,
    "meta_error": beat_meta_error, "meta_recap": beat_meta_recap,
}
STARTS = [b["start"] for b in TIMING["beats"]]


def render(gt):
    k = max(0, bisect.bisect_right(STARTS, gt) - 1)
    b = TIMING["beats"][k]
    local = gt - b["start"]
    cv = Canvas()
    clock = Clock(b, local, SENTENCES)
    BEAT_FN[b["beat"]](cv, clock)
    chrome(cv, clock, gt)
    im = cv.frame()
    # short cross-fade from the previous beat's last frame
    if k > 0 and local < 0.35:
        prev = TIMING["beats"][k - 1]
        pc = Canvas()
        pclock = Clock(prev, prev["dur"] - 0.01, SENTENCES)
        BEAT_FN[prev["beat"]](pc, pclock)
        chrome(pc, pclock, gt)
        im = Image.blend(pc.frame(), im, ease(local / 0.35))
    return im


def encode_segment(render_frame, first, last, path, *, fps, crf):
    ff = imageio_ffmpeg.get_ffmpeg_exe()
    command = [ff, *FFMPEG_BASE_OPTIONS, "-f", "rawvideo", "-pix_fmt", RAW_FRAME_PIXEL_FORMAT, "-s", f"{W}x{H}",
               "-r", str(fps), "-i", "-", "-c:v", "libx264", "-preset", "medium", "-crf", str(crf),
               "-pix_fmt", VIDEO_PIXEL_FORMAT, path]
    with subprocess.Popen(command, stdin=subprocess.PIPE) as process:
        try:
            with process.stdin as stream:
                for frame in range(first, last):
                    stream.write(render_frame(frame).tobytes())
        except BrokenPipeError:
            if process.wait() == 0:
                raise
    if process.returncode:
        raise subprocess.CalledProcessError(process.returncode, command)
    return path


def render_segment(args):
    first, last, path = args
    return encode_segment(lambda frame: render(frame / FPS), first, last, path, fps=FPS, crf=SEGMENT_CRF)


def join_segments(paths, segment_dir, narration, output, *, audio_rate=None):
    playlist = segment_dir / "list.txt"
    playlist.write_text("".join(f"file '{path}'\n" for path in paths))
    ff = imageio_ffmpeg.get_ffmpeg_exe()
    rate_options = [] if audio_rate is None else ["-ar", str(audio_rate)]
    subprocess.run([ff, *FFMPEG_BASE_OPTIONS, "-f", "concat", "-safe", "0", "-i", str(playlist), "-i", str(narration),
                    "-c:v", "copy", "-c:a", "aac", "-b:a", NARRATION_BITRATE, *rate_options,
                    "-shortest", "-movflags", "+faststart", str(output)], check=True)


def main():
    if sys.argv[1] == PREVIEW_SUBCOMMAND:
        out = HERE / "preview"
        out.mkdir(exist_ok=True)
        for s in sys.argv[2:]:
            t = float(s)
            render(t).save(out / f"t{t:07.2f}.png")
        return
    total = TIMING["total"]
    nframes = int(total * FPS)
    seg_dir = HERE / "segments"
    seg_dir.mkdir(exist_ok=True)
    per = math.ceil(nframes / SEGMENT_COUNT)
    jobs = [(i * per, min(nframes, (i + 1) * per), str(seg_dir / f"seg{i:02d}.mp4")) for i in range(SEGMENT_COUNT)]
    with Pool(SEGMENT_COUNT) as pool:
        paths = pool.map(render_segment, jobs)
    out = HERE / "zen-sema-and-meta.mp4"
    join_segments(paths, seg_dir, HERE / "narration.wav", out)
    print(out)


if __name__ == "__main__":
    main()

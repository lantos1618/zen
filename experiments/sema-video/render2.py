"""Zen sema + @meta, v2: code at the center, a tree that grows out of it.

    python render2.py preview 12.5 40 ...
    python render2.py video
"""
import bisect
import json
import math
import random
import subprocess
import sys
from functools import lru_cache
from multiprocessing import Pool
from pathlib import Path

import imageio_ffmpeg
from PIL import Image, ImageChops, ImageDraw, ImageFilter

from render import (BG, BORDER, CODE, DIM, ERR, FAINT, META, NAME, NUM, OK, PANEL, PUNCT, S, TEAL, TEXT, TYPE,
                    Canvas, Clock, Code, H, IR_TEXT, SRC_A, SRC_B, SRC_B32, SRC_BAD, W, clamp, ease, font, lerp, mix,
                    tokenize_ir)
from script2 import BEATS

HERE = Path(__file__).parent
TIMING = json.loads((HERE / "timing2.json").read_text())
SENT = dict(BEATS)
FPS = 30
GLYPHS = "+*/=2e.:-<>"
WHITE = (245, 246, 248)
APRICOT = (255, 150, 90)

CX, CY = 128, 300
A = Code(SRC_A, CX, CY, 28, 46)
BAD = Code(SRC_BAD, CX, CY, 28, 46)
B = Code(SRC_B, CX, CY, 28, 46)
B32 = Code(SRC_B32, CX, CY, 28, 46)
IR4 = Code("\n".join(IR_TEXT.split("\n")[:4]), 1040, 790, 20, 34, plain=True)
IR4.toks = [tokenize_ir(ln) for ln in IR4.lines]
IR4.recolor()


# ---------------------------------------------------------------- effects
def scramble(text, p, seed=0, frame=0):
    """Letters settle left to right out of glyph noise."""
    if p >= 1:
        return text
    n = len(text)
    settled = int(n * p)
    rnd = random.Random(seed * 7919 + frame // 2)
    out = []
    for i, ch in enumerate(text):
        if i < settled or ch == " ":
            out.append(ch)
        elif i < settled + 6:
            out.append(rnd.choice(GLYPHS))
        else:
            out.append(" " if p < 0.02 else rnd.choice(GLYPHS) if rnd.random() < 0.35 else " ")
    return "".join(out)


def bez(p0, p1, t, lift=0.0):
    (x0, y0), (x1, y1) = p0, p1
    mx, my = (x0 + x1) / 2, (y0 + y1) / 2 - lift
    u = 1 - t
    return u * u * x0 + 2 * u * t * mx + t * t * x1, u * u * y0 + 2 * u * t * my + t * t * y1


def glyph_stream(cv, p0, p1, p, col, seed=0, frame=0, n=16, lift=80):
    """A ribbon of ASCII glyphs travelling from p0 to p1; p in [0,1]."""
    if p <= 0 or p >= 1.15:
        return
    rnd = random.Random(seed)
    for k in range(n):
        off = rnd.random() * 0.35
        tt = clamp(p * 1.3 - off)
        if tt <= 0 or tt >= 1:
            continue
        x, y = bez(p0, p1, tt, lift)
        jitter = rnd.uniform(-14, 14)
        a = math.sin(tt * math.pi) * 0.9
        ch = GLYPHS[(k + frame // 3) % len(GLYPHS)]
        cv.text(x, y + jitter, ch, rnd.choice((18, 20, 24)), col, a, "mono", 500)


def fog(cv, code, lines, a, frame, seed=3):
    """Unchecked code: dim it and drift ASCII haze over it."""
    if a <= 0.01:
        return
    rnd = random.Random(seed)
    for ln in lines:
        text = code.lines[ln]
        if not text.strip():
            continue
        y = code.y + ln * code.lh
        n = max(4, len(text.rstrip()) // 3)
        for k in range(n):
            x0 = code.x + rnd.random() * len(text.rstrip()) * code.cw
            drift = (frame * (0.4 + rnd.random() * 0.6) + rnd.random() * 200) % 60 - 30
            ch = GLYPHS[(k + ln + frame // 6) % len(GLYPHS)]
            cv.text(x0 + drift, y - 4, ch, 22, (120, 130, 150), a * (0.25 + 0.35 * rnd.random()), "mono", 400)


def gutter(cv, code, line, kind, a=1.0):
    if a <= 0.01:
        return
    x = code.x - 44
    y = code.y + line * code.lh - code.size * 0.32
    if kind == "known":
        cv.d.ellipse([(x - 5) * S, (y - 5) * S, (x + 5) * S, (y + 5) * S], fill=mix(BG, TEAL, a))
    elif kind == "meta":
        cv.d.ellipse([(x - 5) * S, (y - 5) * S, (x + 5) * S, (y + 5) * S], fill=mix(BG, META, a))
    else:
        cv.text(x, y + 7, "?", 20, FAINT, a, "mono", 500, anchor="ms")


def pill(cv, x, y, label, active=0.0, a=1.0, size=17, col=None, done=False):
    w = cv.tw(label, size, "sans", 560) + 30
    h = size * 2
    fill = mix((30, 32, 38), col or WHITE, active)
    tc = mix(DIM if not done else TEAL, (12, 12, 14), active)
    if col is not None and active > 0.5:
        tc = (12, 12, 14)
    cv.rect(x, y, x + w, y + h, fill=fill, outline=(52, 55, 64) if active < 0.5 else fill, r=h / 2, w=1, a=a)
    cv.text(x + w / 2, y + h / 2 + size * 0.36, label, size, tc, a, "sans", 560, anchor="ms", under=fill)
    return x + w


PHASES = ["records", "signatures", "traits · impls · natives", "bodies", "lower to IR"]


def phase_track(cv, active=None, a=1.0, meta_p=0.0, x=128, y=196, size=17, done_upto=None):
    names = PHASES[:3] + (["@meta"] if meta_p > 0.01 else []) + PHASES[3:]
    centers = {}
    for n in names:
        is_meta = n == "@meta"
        on = 1.0 if n == active else 0.0
        done = done_upto is not None and n in PHASES[:PHASES.index(done_upto)]
        aa = a * (meta_p if is_meta else 1)
        if is_meta:
            w = (cv.tw(n, size, "sans", 560) + 30) * meta_p
            if w > 8:
                cv.rect(x, y, x + w, y + size * 2, fill=mix(BG, META, 0.85 * meta_p), r=size, a=aa)
                if meta_p > 0.6:
                    cv.text(x + w / 2, y + size * 1.36, n, size, (12, 12, 14), aa, "sans", 620, anchor="ms",
                            under=mix(BG, META, 0.85))
            centers[n] = (x + w / 2, y + size * 2)
            x += w + 10 * meta_p
            continue
        x0 = x
        x = pill(cv, x, y, n, on, aa, size, done=done)
        centers[n] = ((x0 + x) / 2, y + size * 2)
        x += 10
    return centers


def pointer(cv, keys, t, code, col=TEAL):
    """keys: [(time, (b, e)) ...]; the marker glides between spans."""
    keys = [k for k in keys if k[0] <= t]
    if not keys:
        return
    cur = keys[-1]
    a = 1.0
    if cur[1] is None:
        return
    box = code.box(*cur[1], pad=2)
    if len(keys) > 1 and keys[-2][1] is not None:
        p = ease((t - cur[0]) / 0.45)
        prev = code.box(*keys[-2][1], pad=2)
        box = tuple(lerp(pv, bx, p) for pv, bx in zip(prev, box))
    else:
        a = ease((t - cur[0]) / 0.3)
    x0, y0, x1, y1 = box
    cv.line([(x0, y1 + 5), (x1, y1 + 5)], col, 3, a)
    xm = (x0 + x1) / 2
    cv.poly([(xm - 8, y0 - 16), (xm + 8, y0 - 16), (xm, y0 - 6)], col, a)


def span_bracket(cv, code, b, e, col, a, label=True):
    if a <= 0.01:
        return
    x0, y0, x1, y1 = code.box(b, e, 0)
    y = y1 + 10
    cv.line([(x0, y - 6), (x0, y + 6), (x1, y + 6), (x1, y - 6)], col, 2, a)
    if label:
        cv.text(x0 - 4, y + 30, str(b), 18, col, a, "mono", 520, anchor="rs")
        cv.text(x1 + 4, y + 30, str(e), 18, col, a, "mono", 520, anchor="ls")


def big_text(cv, x, y, text, size, a, col=WHITE, frame=0, p=1.0, seed=1, weight=600, kind="sans", anchor="ls"):
    cv.text(x, y, scramble(text, p, seed, frame), size, col, a, kind, weight, anchor=anchor)


# ---------------------------------------------------------------- the tree
NODES = {
    "root": (1450, 300, "body"),
    "let": (1205, 410, "length ="),
    "e2": (1205, 530, "join_be"),
    "e0": (1115, 650, "b1"),
    "e1": (1295, 650, "b2"),
    "e5": (1640, 410, "Header"),
    "e3": (1515, 530, "b0"),
    "e4": (1745, 530, "length"),
}
EDGES = [("root", "let", "stmt"), ("root", "e5", "tail"), ("let", "e2", None), ("e2", "e0", None),
         ("e2", "e1", None), ("e5", "e3", "kind"), ("e5", "e4", "length")]
POST = ["e0", "e1", "e2", "e3", "e4", "e5"]
TOKENS_A = {"let": A.find("length ="), "e2": (109, 116), "e0": (117, 119), "e1": (121, 123),
            "e5": (130, 136), "e3": (143, 145), "e4": (155, 161)}
NH = 44


def node_box(cv, key, label=None):
    x, y, default = NODES[key]
    label = label if label is not None else default
    w = max(64, cv.tw(label, 22, "mono", 480) + 34)
    return x - w / 2, y - NH / 2, x + w / 2, y + NH / 2


def anchor(key, side="top"):
    x, y, _ = NODES[key]
    if side == "top":
        return x, y - NH / 2
    if side == "bottom":
        return x, y + NH / 2
    if side == "left":
        return x - 40, y
    return x + 40, y


def draw_tree(cv, st, frame):
    """st: per-node dicts and per-edge progress."""
    for parent, child, label in EDGES:
        p = st.get("edge", {}).get((parent, child), 0)
        if p <= 0.01:
            continue
        a = st.get("tree_a", 1)
        x0, y0 = anchor(parent, "bottom")
        x1, y1 = anchor(child, "top")
        xe, ye = lerp(x0, x1, p), lerp(y0, y1, p)
        col = st.get("edge_col", {}).get(child, (70, 76, 92))
        cv.line([(x0, y0), (xe, ye)], col, 2, a)
        if label and p > 0.9:
            lc = st.get("edge_label_col", {}).get(child, DIM)
            cv.text((x0 + x1) / 2 + (-12 if x1 < x0 else 12), (y0 + y1) / 2 + 4, label + ":" if child in ("e3", "e4") else label,
                    17, lc, a * st.get("edge_label_a", {}).get(child, 1), "mono", 480, anchor="rs" if x1 < x0 else "ls")
    for key in NODES:
        n = st.get("nodes", {}).get(key)
        if not n or n.get("a", 0) <= 0.01:
            continue
        a = n["a"] * st.get("tree_a", 1)
        label = n.get("label", NODES[key][2])
        shown = scramble(label, n.get("settle", 1), hash(key) % 97, frame)
        x0, y0, x1, y1 = node_box(cv, key, label)
        col = n.get("col", (80, 86, 104))
        fill = n.get("fill", (22, 24, 30))
        if n.get("glow", 0) > 0.01:
            g = n["glow"]
            cv.rect(x0 - 6, y0 - 6, x1 + 6, y1 + 6, fill=mix(BG, col, 0.18 * g), r=NH / 2 + 6, a=a)
        cv.rect(x0, y0, x1, y1, fill=fill, outline=col, r=NH / 2, w=1.6, a=a)
        cv.text((x0 + x1) / 2, y0 + NH / 2 + 8, shown, 22, n.get("text_col", TEXT), a, "mono", 480, anchor="ms", under=fill)
        if n.get("id_a", 0) > 0.01 and key.startswith("e"):
            cv.text(x0 - 8, y0 + NH / 2 + 6, key, 16, TEAL, a * n["id_a"], "mono", 560, anchor="rs")
        xr = x1 + 10
        if n.get("tag") and n.get("tag_a", 0) > 0.01:
            ta = a * n["tag_a"]
            tc = n.get("tag_col", TYPE)
            tw = cv.tw(n["tag"], 18, "mono", 520) + 18
            ty = (y0 + y1) / 2 - 14
            cv.rect(xr, ty, xr + tw, ty + 28, fill=mix(BG, tc, 0.16), outline=tc, r=14, w=1.2, a=ta)
            cv.text(xr + tw / 2, ty + 20, n["tag"], 18, tc, ta, "mono", 520, anchor="ms", under=mix(BG, tc, 0.16))
            xr += tw * min(1, n["tag_a"] * 3) + 8
        if n.get("mark"):
            kind, ma = n["mark"]
            if kind == "ok":
                cv.check(xr + 4, (y0 + y1) / 2 - 4, OK, a * ma)
            else:
                cv.cross(xr + 10, (y0 + y1) / 2, ERR, a * ma)
        if n.get("note") and n.get("note_a", 0) > 0.01:
            cv.text((x0 + x1) / 2, (y1 + 30) if n.get("note_below") else (y0 - 12), n["note"], 17, n.get("note_col", DIM), a * n["note_a"], "mono", 500, anchor="ms")


def edge_label_pt(child):
    """Left end of the 'kind:' / 'length:' edge label, where field-check threads start."""
    parent = "e5"
    x0, y0 = anchor(parent, "bottom")
    x1, y1 = anchor(child, "top")
    xm, ym = (x0 + x1) / 2, (y0 + y1) / 2
    if x1 < x0:
        return xm - 12 - 70, ym
    return xm + 6, ym - 4


def walker(cv, seq, t, t0, step=0.0, a=1.0, times=None, col=TEAL):
    """A glowing dot hopping node to node in post-order."""
    if times is None:
        times = [t0 + i * step for i in range(len(seq))]
    if t < times[0] - 0.4 or a <= 0.01:
        return None
    k = bisect.bisect_right(times, t) - 1
    if k < 0:
        x, y = NODES[seq[0]][:2]
        p = 1
        cur = None
    else:
        cur = seq[k]
        x, y = NODES[cur][:2]
        if k > 0:
            p = ease((t - times[k]) / 0.35)
            px, py = NODES[seq[k - 1]][:2]
            x, y = lerp(px, x, p), lerp(py, y, p)
    y -= NH / 2 + 12
    for rr, aa in ((16, 0.12), (10, 0.3), (5, 1.0)):
        cv.d.ellipse([(x - rr) * S, (y - rr) * S, (x + rr) * S, (y + rr) * S], fill=mix(BG, col, aa * a))
    return cur


def thread(cv, frm, to, col, p=1.0, a=1.0, w=2.0, dashed=False, mode="arc", lift=None):
    """Quadratic curve with a bounded bulge, so long jumps stay on screen."""
    if p <= 0.01 or a <= 0.01:
        return
    d = math.dist(frm, to)
    lift = min(110, d * 0.18) if lift is None else lift
    pts = [bez(frm, to, i / 60 * p, lift) for i in range(61)]
    if dashed:
        for i in range(0, 60, 4):
            cv.line(pts[i:i + 3], col, w, a)
    else:
        cv.line(pts, col, w, a)
    if p > 0.97:
        (ax, ay), (bx, by) = pts[-4], pts[-1]
        ang = math.atan2(by - ay, bx - ax)
        L = 11
        cv.poly([(bx, by), (bx - L * math.cos(ang - 0.45), by - L * math.sin(ang - 0.45)),
                 (bx - L * math.cos(ang + 0.45), by - L * math.sin(ang + 0.45))], col, a)


def ttop(code, b, e):
    x0, y0, x1, y1 = code.box(b, e, 2)
    return (x0 + x1) / 2, y0 - 4


# ---------------------------------------------------------------- background glow, grain, transitions
PALETTES = {
    "cur": [(30, 120, 140), (40, 70, 160), (20, 90, 90)],
    "err": [(170, 60, 50), (180, 100, 40), (90, 30, 60)],
    "meta": [(110, 70, 200), (60, 60, 180), (150, 80, 170)],
}


def palette_for(name):
    if name in ("error",):
        return "err"
    if name.startswith("meta") or name == "proposal":
        return "meta"
    return "cur"


@lru_cache(8)
def grain(k):
    rnd = random.Random(k)
    im = Image.effect_noise((W // 2, H // 2), 40).resize((W, H), Image.NEAREST)
    im = im.point(lambda v: max(0, v - 140) // 6)
    return Image.merge("RGB", (im, im, im))


def glow(t, pal, intensity=1.0):
    small = Image.new("RGB", (240, 135), (0, 0, 0))
    d = ImageDraw.Draw(small)
    cols = PALETTES[pal]
    for k, col in enumerate(cols):
        cx = 120 + 90 * math.sin(t * 0.11 + k * 2.1)
        cy = 70 + 40 * math.cos(t * 0.09 + k * 1.3)
        rx, ry = 70 + 15 * math.sin(t * 0.2 + k), 30 + 10 * math.cos(t * 0.17 + k)
        d.ellipse([cx - rx, cy - ry, cx + rx, cy + ry], fill=tuple(int(c * 0.42 * intensity) for c in col))
    small = small.filter(ImageFilter.GaussianBlur(22))
    return small.resize((W, H), Image.BILINEAR)


def grid_lines(cv):
    for x in range(192, W, 192):
        cv.line([(x, 0), (x, H)], (255, 255, 255), 1, 0.025)


# ---------------------------------------------------------------- chrome
INFO = {
    "intro": ("THE QUESTION", "Two questions, asked in the right order"),
    "tree": ("PARSE", "The text becomes a tree"),
    "span": ("PARSE", "Every node keeps its return address"),
    "records": ("SEMA · RECORDS", "Records first"),
    "signatures": ("SEMA · SIGNATURES", "Every promise before any body"),
    "bind": ("SEMA · BODIES", "Open a scope"),
    "walk": ("SEMA · BODIES", "Children first"),
    "let": ("SEMA · BODIES", "A name for e2"),
    "tail": ("SEMA · BODIES", "Does the body keep its promise?"),
    "frozen": ("SEMA · BODIES", "Frozen"),
    "ir": ("LOWER", "Names disappear"),
    "error": ("DIAGNOSTICS", "Breaking it on purpose"),
    "rule": ("THE RULE", "Every answer exists before its question"),
    "proposal": ("PROPOSAL", "@meta"),
    "meta_source": ("PROPOSAL", "Same signature, no body"),
    "meta_when": ("PROPOSAL · WHEN", "One gap fits"),
    "meta_reads": ("PROPOSAL · READS", "What the generator can see"),
    "meta_writes": ("PROPOSAL · WRITES", "Borrowed return addresses"),
    "meta_check": ("PROPOSAL · CHECK", "Checked like any body"),
    "meta_error": ("PROPOSAL · ERRORS", "Following the thread home"),
    "meta_close": ("PROPOSAL", "One step, one field"),
}
REFS = {
    "tree": "ast.cpp  append(): each subtree stored in post-order",
    "span": "ast.hpp  struct Expr { Span span; … }",
    "records": "sema.cpp:508  check_records",
    "signatures": "sema.cpp:543  // Collect every signature before checking bodies so forward calls can resolve.",
    "bind": "sema.cpp:640  BodyChecker::check → bind_parameters",
    "walk": "sema_expr.cpp  check_through · check_name · check_call → check_function_call",
    "let": "sema_body.cpp  check_let → Binding{LocalRef{e2}, u16}",
    "tail": "sema_expr.cpp  check_record → constrain(arg, field type) · check_return",
    "frozen": "sema_body.cpp  CheckedExpr{span, type, node} · sema.cpp:642 check_ownership",
    "ir": "driver.cpp  IrModule::lower(*checked)   — real output of zen --emit=ir",
    "error": "sema_expr.cpp  constrain → throw Diagnostic{OperandTypeMismatch, span}  ·  diagnostic.cpp write_diagnostic",
    "proposal": "grammar.js meta_expression  ·  ast.cpp: outside the bootstrap subset",
    "meta_when": "proposed: new step in check(), after natives, before the body loop",
    "meta_writes": "proposed: generated Expr carries an origin span",
    "meta_check": "unchanged: BodyChecker · constrain · check_ownership · IrModule::lower",
    "meta_error": "proposed: Diagnostic gains a related location",
}


def chrome(cv, c, gt):
    crumb, title = INFO[c.name]
    proposal = palette_for(c.name) == "meta"
    col = META if proposal else TEAL
    cv.text(64, 60, "ZEN  ·  SEMANTIC ANALYSIS", 15, DIM, 1, "sans", 600)
    cv.text(64 + cv.tw("ZEN  ·  SEMANTIC ANALYSIS     ", 15, "sans", 600), 60, crumb, 15, col, 1, "sans", 650)
    label = "PROPOSAL · NOT IN THE COMPILER" if proposal else "CURRENT COMPILER · src/bootstrap"
    wl = cv.tw(label, 15, "sans", 650) + 40
    cv.rect(W - 64 - wl, 36, W - 64, 70, fill=mix(BG, col, 0.14), outline=col, r=17, w=1.2)
    cv.text(W - 64 - wl / 2, 59, label, 15, col, 1, "sans", 650, anchor="ms", under=mix(BG, col, 0.14))
    big_text(cv, 64, 140, title, 42, 1, WHITE, c.frame, c.r(0.05, 0.9), hash(title) % 50, 650)
    ref = REFS.get(c.name)
    if ref:
        cv.text(64, H - 30, ref, 16, DIM, c.r(0.3, 0.6), "mono", 420)
    cv.line([(0, H - 2), (W * gt / TIMING["total"], H - 2)], col, 3, 0.7)


def terminal(cv, lines, a, y=926, label="terminal"):
    if a <= 0.01:
        return
    fill = (8, 9, 12)
    cv.rect(96, y, W - 96, y + 40 + 34 * len(lines), fill=fill, outline=(46, 48, 56), r=14, w=1.2, a=a)
    cv.text(118, y + 24, label, 13, FAINT, a, "sans", 650, under=fill)
    for k, parts in enumerate(lines):
        cv.segs(118, y + 56 + 34 * k, parts, 20, a, under=fill)


# ---------------------------------------------------------------- shared states
def code_draw(cv, code, la=None, fog_lines=(), fog_a=0.0, frame=0, known=(), known_a=1.0, q_lines=(), meta_known=()):
    la = dict(la or {})
    for ln in fog_lines:
        la[ln] = la.get(ln, 1) * (1 - 0.72 * fog_a)
    code.draw(cv, line_alpha=la)
    fog(cv, code, fog_lines, fog_a, frame)
    for ln in known:
        gutter(cv, code, ln, "known", known_a)
    for ln in meta_known:
        gutter(cv, code, ln, "meta", known_a)
    for ln in q_lines:
        gutter(cv, code, ln, "q", fog_a)


def tree_full(id_a=1.0, tree_a=1.0):
    st = {"nodes": {k: {"a": 1, "id_a": id_a} for k in NODES}, "edge": {(p, c): 1 for p, c, _ in EDGES}, "tree_a": tree_a}
    return st


TYPES = {"e0": "u8", "e1": "u8", "e2": "u16", "e3": "u8", "e4": "u16", "e5": "Header"}


def typed_tree(upto=6, tree_a=1.0):
    st = tree_full(1, tree_a)
    for k in POST[:upto]:
        st["nodes"][k].update(tag=TYPES[k], tag_a=1)
    return st


BODY_FOG = (6, 7, 11)
SIG_LINES = (5, 10)
REC_LINES = (0, 1, 2, 3)


# ---------------------------------------------------------------- beats
def beat_intro(cv, c):
    f = c.frame
    la = {i: c.r(0.1 + i * 0.1, 0.5) for i in range(len(A.lines))}
    A.draw(cv, line_alpha=la)
    pointer(cv, [(c.at(1, "record"), (0, 6)), (c.at(1, "function"), A.find("decode_header")),
                 (c.at(1, "helper"), A.find("join_be =")), (c.at(2), None)], c.t, A)
    q1 = c.ri(3, "What")
    q2 = c.ri(3, "And what")
    big_text(cv, 1100, 470, "what does this name refer to?", 34, q1, NAME, f, c.ri(3, "What", d=1.2), 11, 560)
    big_text(cv, 1100, 540, "what type is this value?", 34, q2, TYPE, f, c.ri(3, "And what", d=1.2), 12, 560)
    ra = c.ri(4, "one rule", d=0.5)
    big_text(cv, 1100, 680, "only ask a question", 30, ra, WHITE, f, c.ri(4, "one rule", d=1.2), 13, 500)
    big_text(cv, 1100, 722, "once its answer already exists", 30, ra, WHITE, f, c.ri(4, "once", d=1.2), 14, 500)
    # point at names and values in the code while the questions land
    for k, (b, e) in enumerate([A.find("join_be(b1"), A.find("b0"), A.find("length: length")]):
        A.highlight(cv, b, b + (7 if k == 0 else 2 if k == 1 else 6), NAME, q1 * (1 - c.ri(4)) * 0.8, "under")


def grow_state(c, births):
    """births: {node: t}. Nodes appear as their source token streams into place."""
    st = {"nodes": {}, "edge": {}}
    for k, t0 in births.items():
        p = c.r(t0, 0.9)
        st["nodes"][k] = {"a": c.r(t0 + 0.55, 0.35), "settle": c.r(t0 + 0.6, 0.6)}
    for p_, ch, _ in EDGES:
        if p_ in births and ch in births:
            st["edge"][(p_, ch)] = c.r(max(births[p_], births[ch]) + 0.7, 0.5)
    return st


def streams(cv, c, births, code=A, tokens=None, col=TEAL):
    tokens = tokens or TOKENS_A
    for k, t0 in births.items():
        if k == "root" or k not in tokens:
            continue
        p = (c.t - t0) / 0.9
        if 0 < p < 1.15:
            b, e = tokens[k]
            src = code.mid_right(b, e)
            glyph_stream(cv, src, NODES[k][:2], p, col, seed=hash(k) % 1000, frame=c.frame)
            code.highlight(cv, b, e, col, math.sin(clamp(p) * math.pi) * 0.9)


def tree_births(c):
    return {"root": c.at(1, "two parts"), "let": c.at(1, "a let"), "e5": c.at(1, "final"),
            "e2": c.at(2, "call"), "e0": c.at(2, "b1"), "e1": c.at(2, "b2"),
            "e3": c.at(3, "b0"), "e4": c.at(3, "length", 1)}


def beat_tree(cv, c):
    A.draw(cv, line_alpha={i: (1 if 5 <= i <= 8 else 0.4) for i in range(13)})
    births = tree_births(c)
    st = grow_state(c, births)
    times = [c.at(4, "b1"), c.at(4, "b2"), c.at(4, "call"), c.at(4, "b0"), c.at(4, "length"), c.at(4, "e5")]
    for k, tt in zip(POST, times):
        if k in st["nodes"]:
            st["nodes"][k]["id_a"] = c.r(tt, 0.3)
    draw_tree(cv, st, c.frame)
    streams(cv, c, births)
    walker(cv, POST, c.t, 0, times=times, a=1 - c.r(c.dur - 0.8, 0.5))
    la = c.ri(4, "flat list", d=0.5)
    cv.text(1060, 790, "stored as:", 18, DIM, la, "sans", 500)
    x = 1060
    for k, tt in zip(POST, times):
        a = c.r(tt, 0.3)
        lab = f"{k} {NODES[k][2]}"
        cv.text(x, 826, lab, 19, TEXT, a, "mono", 460)
        x += cv.tw(lab, 19, "mono") + 22


def beat_span(cv, c):
    A.draw(cv, line_alpha={i: (1 if 5 <= i <= 8 else 0.4) for i in range(13)})
    st = tree_full()
    st["nodes"]["e0"]["glow"] = c.ri(0, "span")
    st["nodes"]["e0"]["col"] = TYPE
    q = c.ri(2, "no idea")
    for k in POST:
        st["nodes"][k].update(tag="?", tag_a=q, tag_col=ERR, note="refers to ?" if k in ("e0", "e1", "e3", "e4") else None,
                              note_a=q * 0.9, note_col=ERR)
    draw_tree(cv, st, c.frame)
    pa = c.ri(1, "117", d=0.5)
    span_bracket(cv, A, 117, 119, TYPE, pa, label=False)
    A.highlight(cv, 117, 119, TYPE, c.ri(0, "span"))
    x0, y0, x1, y1 = node_box(cv, "e0")
    cv.text(x0 - 10, y1 + 30, "[117,119)", 18, TYPE, pa * (1 - q * 0.5), "mono", 520, anchor="rs")
    thread(cv, (x0, NODES["e0"][1]), A.line_end(117), TYPE, c.ri(0, "span", d=0.9), 1, dashed=True)
    big_text(cv, 1060, 820, "span = where the node came from", 24, c.ri(0, "two byte", d=0.6), TYPE, c.frame,
             c.ri(0, "two byte", d=1.0), 21, 500)


def beat_records(cv, c):
    f = c.frame
    scan = c.ri(1, "fields", d=1.6)
    fog_lines = (5, 6, 7, 10, 11)
    code_draw(cv, A, fog_lines=fog_lines, fog_a=c.r(0, 0.8), frame=f, known=REC_LINES, known_a=c.ri(1, "kind", d=0.6),
              q_lines=fog_lines)
    phase_track(cv, active="records", a=c.r(0, 0.5))
    if 0 < scan < 1:
        y = lerp(CY - 40, CY + 3 * A.lh + 10, scan)
        cv.line([(CX - 20, y), (CX + 400, y)], TEAL, 2, 0.8)
    for word, needle in (("kind", "u8"), ("length", "u16")):
        b, e = A.find(needle)
        A.highlight(cv, b, e, TYPE, c.ri(1, word))
    A.highlight(cv, 0, 6, TEAL, c.ri(0, "records"))
    # signatures mention Header
    sb = A.find("Header {")
    pa = c.ri(2, "mention", d=0.9)
    A.highlight(cv, sb[0], sb[0] + 6, TYPE, pa)
    cv.arrow(A.mid_left(sb[0], sb[0] + 6), A.mid_left(0, 6), TYPE, pa, 1, 2.2, "arc")
    draw_tree(cv, tree_full(1, 0.35), f)
    big_text(cv, 1060, 820, "a signature can only name Header", 24, c.ri(2, "already", d=0.5), TYPE, f,
             c.ri(2, "already", d=1.0), 31, 500)
    big_text(cv, 1060, 856, "after Header means something", 24, c.ri(2, "already", d=0.5), TYPE, f,
             c.ri(2, "already", off=0.4, d=1.0), 32, 500)


def beat_signatures(cv, c):
    f = c.frame
    t_dec = c.at(1, "decode_header")
    t_jb = c.at(2, "join_be")
    sig_a = {5: c.r(t_dec - 0.3, 0.5), 10: c.r(t_jb - 0.3, 0.5)}
    la = {5: 1, 10: 1}
    fog_lines = [6, 7, 11] + [ln for ln in SIG_LINES if sig_a[ln] < 0.5]
    known = list(REC_LINES) + [ln for ln in SIG_LINES if sig_a[ln] > 0.5]
    code_draw(cv, A, la=la, fog_lines=fog_lines, fog_a=1, frame=f, known=known, q_lines=[6, 7, 11])
    phase_track(cv, active="signatures", done_upto="signatures")
    s1 = A.find("decode_header* = (b0: u8, b1: u8, b2: u8) Header")
    s2 = A.find("join_be = (high: u8, low: u8) u16")
    A.highlight(cv, *s1, TEAL, sig_a[5] * (1 - c.r(t_jb, 0.5) * 0.7))
    A.highlight(cv, *s2, TEAL, sig_a[10])
    for (b, e), lab, a in ((s1, "fn 0  ·  (u8, u8, u8) → Header", sig_a[5]), (s2, "fn 1  ·  (u8, u8) → u16", sig_a[10])):
        x, y = A.line_end(b)
        big_text(cv, 1100, y + 8, lab, 22, a, TEAL, f, a, b, 520, "mono")
    # forward call
    fa = c.ri(3, "below", d=0.8)
    cb = A.find("join_be(b1")
    A.highlight(cv, cb[0], cb[0] + 7, NAME, fa * (1 - c.ri(4, "fog") * 0.8))
    cv.arrow(A.mid_left(cb[0], cb[0] + 7), A.mid_left(s2[0], s2[0] + 7), NAME, fa, 1 - c.ri(4, "fog") * 0.7, 2.2, "arc")
    pa = c.ri(4, "promises", d=0.5)
    big_text(cv, 1060, 820, "known: what each function promises", 24, pa, TEAL, f, c.ri(4, "promises", d=1.0), 41, 500)
    big_text(cv, 1060, 856, "not yet: whether the body keeps it", 24, pa, DIM, f, c.ri(4, "promises", off=0.6, d=1.0), 42, 500)


def scope_strip(cv, c, items, y=918):
    """items: [(label, type, alpha, src_xy or None, highlight)]"""
    a0 = max([it[2] for it in items] + [0])
    if a0 <= 0.01:
        return {}
    cv.text(CX, y - 14, "scope", 15, DIM, a0, "sans", 650)
    x = CX
    pos = {}
    for lab, typ, a, src, hl in items:
        w = cv.tw(f"{lab}: {typ}", 20, "mono", 480) + 28
        if a > 0.01:
            dx, dy = x, y
            if src is not None and a < 1:
                dx, dy = lerp(src[0], x, a), lerp(src[1], y, a)
            fill = mix(BG, NAME, 0.12 + 0.2 * hl)
            cv.rect(dx, dy, dx + w, dy + 38, fill=fill, outline=mix(BG, NAME, 0.6 + 0.4 * hl), r=19, w=1.2, a=min(1, a * 2))
            cv.segs(dx + 14, dy + 26, [(lab, NAME), (": ", PUNCT), (typ, TYPE)], 20, min(1, a * 2), under=fill)
        pos[lab] = (x + w / 2, y)
        x += w + 12
    return pos


def body_code(cv, c, open_a=1.0, extra_fog=(11,), code=A):
    known = list(REC_LINES) + list(SIG_LINES)
    code_draw(cv, code, fog_lines=[6, 7] if open_a < 1 else list(extra_fog), fog_a=1, frame=c.frame, known=known,
              q_lines=list(extra_fog))
    if open_a < 1:
        fog(cv, code, [], 0, 0)


def beat_bind(cv, c):
    f = c.frame
    open_a = c.ri(0, "one at a time", d=0.8)
    la = {6: lerp(0.28, 1, open_a), 7: lerp(0.28, 1, open_a)}
    code_draw(cv, A, la=la, fog_lines=[11], fog_a=1, frame=f, known=list(REC_LINES) + list(SIG_LINES), q_lines=[11])
    fog(cv, A, [6, 7], 1 - open_a, f)
    phase_track(cv, active="bodies", done_upto="bodies")
    items = []
    for k in range(3):
        b, e = A.find(f"b{k}: u8")
        t0 = c.at(1, f"b{k}")
        a = c.r(t0, 0.8)
        A.highlight(cv, b, e, NAME, c.r(t0 - 0.2, 0.3) * (1 - c.r(t0 + 1.5, 0.5)))
        items.append((f"b{k}", "u8", a, A.mid_bottom(b, e), 0))
    scope_strip(cv, c, items)
    st = tree_full(1, lerp(0.35, 1, c.ri(2, "walks", d=0.6)))
    draw_tree(cv, st, f)
    w = c.ri(2, "children", d=0.5)
    walker(cv, POST, c.t, c.at(2, "children"), step=0.45, a=w * (1 - c.r(c.dur - 0.6, 0.4)))


def tag_from(cv, c, t0, src_xy, key, typ, col=TYPE):
    p = (c.t - t0) / 0.8
    if 0 < p < 1:
        x, y = bez(src_xy, (NODES[key][0], NODES[key][1] + NH / 2 + 22), ease(p), 60)
        cv.text(x, y, typ, 20, col, 1, "mono", 560, anchor="ms")


def beat_walk(cv, c):
    f = c.frame
    code_draw(cv, A, fog_lines=[11], fog_a=1, frame=f, known=list(REC_LINES) + list(SIG_LINES), q_lines=[11])
    phase_track(cv, active="bodies", done_upto="bodies")
    t0, t1, t2 = c.at(0, "e0"), c.at(1, "e1"), c.at(2, "e2")
    t_fn = c.at(2, "function table")
    t_args = c.at(3, "Two")
    t_ty = c.at(3, "u16")
    t_why = c.at(4, "children")
    st = tree_full()
    hl = {k: 0 for k in ("b0", "b1", "b2")}
    # e0
    b1 = A.find("b1: u8")
    b2 = A.find("b2: u8")
    a0 = c.ri(0, "finds", d=0.6)
    thread(cv, anchor("e0", "left"), ttop(A, b1[0], b1[0] + 2), NAME, a0, 1 - c.r(t1, 0.4) )
    A.highlight(cv, *b1, NAME, a0 * (1 - c.r(t1, 0.4)))
    tag_from(cv, c, c.at(0, "u8"), A.mid_bottom(b1[0] + 4, b1[1]), "e0", "u8")
    st["nodes"]["e0"].update(tag="u8", tag_a=c.r(c.at(0, "u8") + 0.7, 0.2))
    hl["b1"] = a0 * (1 - c.r(t1, 0.4))
    # e1
    a1 = c.r(t1 + 0.3, 0.6)
    thread(cv, anchor("e1", "left"), ttop(A, b2[0], b2[0] + 2), NAME, a1, 1 - c.r(t2, 0.4) )
    A.highlight(cv, *b2, NAME, a1 * (1 - c.r(t2, 0.4)))
    tag_from(cv, c, c.at(1, "u8"), A.mid_bottom(b2[0] + 4, b2[1]), "e1", "u8")
    st["nodes"]["e1"].update(tag="u8", tag_a=c.r(c.at(1, "u8") + 0.7, 0.2))
    hl["b2"] = a1 * (1 - c.r(t2, 0.4))
    # e2: not a local, not a record, function table
    notes = [("not a local", c.at(2, "isn't a local")), ("not a record", c.at(2, "isn't a record"))]
    cur = None
    for txt, tt in notes:
        if c.t > tt:
            cur = txt
    if cur and c.t < t_fn + 0.4:
        st["nodes"]["e2"].update(note=cur, note_a=1, note_col=ERR)
    s2 = A.find("join_be = (high: u8, low: u8) u16")
    fa = c.r(t_fn, 0.8)
    thread(cv, anchor("e2", "left"), A.mid_right(s2[0], s2[1]), TEAL, fa, 1 - c.r(t_why, 0.5) * 0.8)
    A.highlight(cv, *s2, TEAL, fa * (1 - c.r(t_why, 0.5)))
    # argument checks
    ca = c.r(t_args, 0.4)
    for k in ("e0", "e1"):
        st["nodes"][k]["mark"] = ("ok", c.r(c.at(3, "Both") + (0.3 if k == "e1" else 0), 0.3))
    pb = A.find("high: u8")
    pl = A.find("low: u8")
    A.highlight(cv, pb[0] + 6, pb[1], TYPE, c.r(c.at(3, "Both"), 0.3) * (1 - c.r(t_ty, 0.4)))
    A.highlight(cv, pl[0] + 5, pl[1], TYPE, c.r(c.at(3, "Both") + 0.3, 0.3) * (1 - c.r(t_ty, 0.4)))
    rb = A.find("u16 {")
    A.highlight(cv, rb[0], rb[0] + 3, TYPE, c.r(t_ty - 0.2, 0.3))
    tag_from(cv, c, t_ty, A.mid_bottom(rb[0], rb[0] + 3), "e2", "u16")
    st["nodes"]["e2"].update(tag="u16", tag_a=c.r(t_ty + 0.7, 0.2))
    st["nodes"]["e2"].update(note="2 args = 2 params" if t_args < c.t < t_ty + 1 else None, note_a=ca, note_col=OK)
    # why children first: pulse arg tags
    wa = c.r(t_why, 0.5)
    for k in ("e0", "e1"):
        st["nodes"][k]["glow"] = wa * (0.6 + 0.4 * math.sin(c.t * 5))
        st["nodes"][k]["col"] = mix((80, 86, 104), TYPE, wa)
    if wa > 0:
        for k in ("e0", "e1"):
            cv.arrow(anchor(k, "top"), (NODES["e2"][0] + (-22 if k == "e0" else 22), NODES["e2"][1] + NH / 2 + 4), TYPE, wa, 1, 2.2, "v")
    draw_tree(cv, st, f)
    walker(cv, POST[:3], c.t, 0, times=[t0 - 0.2, t1 - 0.2, t2 - 0.2])
    items = [(f"b{k}", "u8", 1, None, hl.get(f"b{k}", 0)) for k in range(3)]
    scope_strip(cv, c, items)


def beat_let(cv, c):
    f = c.frame
    code_draw(cv, A, fog_lines=[11], fog_a=1, frame=f, known=list(REC_LINES) + list(SIG_LINES), q_lines=[11])
    phase_track(cv, active="bodies", done_upto="bodies")
    st = typed_tree(3)
    st["nodes"]["let"]["glow"] = c.ri(0, "length", d=0.4)
    st["nodes"]["let"]["col"] = NAME
    draw_tree(cv, st, f)
    t = c.at(0, "enters")
    lb = A.find("length =")
    A.highlight(cv, lb[0], lb[0] + 6, NAME, c.r(t - 0.4, 0.4))
    items = [(f"b{k}", "u8", 1, None, 0) for k in range(3)] + [("length", "u16 → e2", c.r(t, 0.8), A.mid_bottom(lb[0], lb[0] + 6), c.ri(1, "pointer"))]
    pos = scope_strip(cv, c, items)
    pa = c.ri(1, "pointer", d=0.9)
    if "length" in pos:
        px, py = pos["length"]
        thread(cv, (px, py), anchor("e2", "left"), NAME, pa, 1, 2, dashed=True)


def beat_tail(cv, c):
    f = c.frame
    code_draw(cv, A, fog_lines=[11], fog_a=1, frame=f, known=list(REC_LINES) + list(SIG_LINES), q_lines=[11])
    phase_track(cv, active="bodies", done_upto="bodies")
    st = typed_tree(3)
    t3, t4, t5 = c.at(0, "e3"), c.at(0, "e4"), c.at(1, "e5")
    t_k, t_l = c.at(2, "kind"), c.at(2, "length")
    t_ret = c.at(3, "promised")
    b0 = A.find("b0: u8")
    a3 = c.r(t3 + 0.3, 0.6)
    thread(cv, anchor("e3", "top"), ttop(A, b0[0], b0[0] + 2), NAME, a3, 1 - c.r(t4, 0.4) )
    st["nodes"]["e3"].update(tag="u8", tag_a=c.r(c.at(0, "u8") + 0.5, 0.3))
    lb = A.find("length =")
    a4 = c.r(t4 + 0.3, 0.6)
    A.highlight(cv, lb[0], lb[0] + 6, NAME, a4 * (1 - c.r(t5, 0.4)))
    thread(cv, anchor("e4", "top"), ttop(A, lb[0], lb[0] + 6), NAME, a4, 1 - c.r(t5, 0.4) )
    st["nodes"]["e4"].update(tag="u16", tag_a=c.r(c.at(0, "u16") + 0.4, 0.3))
    # e5 → record
    a5 = c.r(t5 + 0.3, 0.7)
    A.highlight(cv, 0, 6, TYPE, a5 * (1 - c.r(t_ret, 0.4)))
    thread(cv, anchor("e5", "top"), A.mid_right(0, 6), TYPE, a5, 1 - c.r(t_ret, 0.4) * 0.8)
    # fields
    kf = A.find("kind: u8")
    lf = A.find("length: u16")
    ka = c.r(t_k, 0.6)
    la_ = c.r(t_l, 0.6)
    A.highlight(cv, *kf, OK, ka * (1 - c.r(t_ret, 0.4)))
    A.highlight(cv, *lf, OK, la_ * (1 - c.r(t_ret, 0.4)))
    fade = 1 - c.r(t_ret, 0.4)
    thread(cv, edge_label_pt("e3"), A.line_end(kf[0]), OK, ka, fade, 1.6, lift=170)
    thread(cv, edge_label_pt("e4"), A.line_end(lf[0]), OK, la_, fade, 1.6, lift=200)
    st["nodes"]["e3"]["mark"] = ("ok", c.r(t_k + 0.8, 0.3))
    st["nodes"]["e4"]["mark"] = ("ok", c.r(t_l + 0.8, 0.3))
    st["edge_label_col"] = {"e3": mix(DIM, OK, ka), "e4": mix(DIM, OK, la_)}
    st["nodes"]["e5"].update(tag="Header", tag_a=c.r(c.at(3, "Header") - 0.2, 0.4), mark=("ok", c.ri(3, "keeps")))
    rb = A.find("Header {")
    ra = c.r(t_ret, 0.6)
    A.highlight(cv, rb[0], rb[0] + 6, OK, ra)
    thread(cv, anchor("e5", "top"), A.mid_right(rb[0], rb[0] + 6), OK, ra, 1)
    draw_tree(cv, st, f)
    walker(cv, POST[2:], c.t, 0, times=[-1, t3 - 0.2, t4 - 0.2, t5 - 0.2])
    items = [(f"b{k}", "u8", 1, None, 1 if (k == 0 and t3 < c.t < t4) else 0) for k in range(3)] + \
            [("length", "u16 → e2", 1, None, 1 if t4 < c.t < t5 else 0)]
    scope_strip(cv, c, items)


def beat_frozen(cv, c):
    f = c.frame
    open_jb = c.ri(1, "join_be", d=0.8)
    code_draw(cv, A, fog_lines=[11], fog_a=1 - open_jb, frame=f, known=list(REC_LINES) + list(SIG_LINES) + [6, 7],
              known_a=1, q_lines=[11])
    phase_track(cv, active="bodies", done_upto="bodies")
    st = typed_tree(6)
    fr = c.ri(0, "frozen", d=0.6)
    for k in POST:
        st["nodes"][k]["glow"] = fr * 0.6
        st["nodes"][k]["col"] = mix((80, 86, 104), TEAL, fr)
    draw_tree(cv, st, f)
    # three facts for one node
    x, y = 1060, 790
    fa = [c.ri(0, "span", d=0.4), c.ri(0, "type", d=0.4), c.ri(0, "resolved", d=0.4)]
    cv.text(x, y, "e2 =", 22, TEAL, fa[0], "mono", 520)
    parts = [("span ", DIM, "[109,124)", TYPE, fa[0]), ("type ", DIM, "u16", TYPE, fa[1]), ("resolved to ", DIM, "fn 1 join_be", NAME, fa[2])]
    xx = x + 74
    for lab, lc, val, vc, a in parts:
        xx = cv.segs(xx, y, [(lab, lc), (val, vc)], 21, a) + 26
    oa = c.ri(1, "Ownership", d=0.5)
    pill(cv, 1060, 830, "check_ownership ✓" if False else "check_ownership", 0, oa)
    cv.check(1060 + cv.tw("check_ownership", 17, "sans", 560) + 44, 846, OK, oa)
    if open_jb > 0:
        jb = A.find("join_be = (high")
        cv.line([(CX - 26, CY + 10 * A.lh - 30), (CX - 26, CY + 12 * A.lh + 8)], TEAL, 4, open_jb)


def beat_ir(cv, c):
    f = c.frame
    la = {i: 0.45 for i in range(13)}
    for i in (5, 6, 7):
        la[i] = 1
    A.draw(cv, line_alpha=la)
    phase_track(cv, active="lower to IR", done_upto="lower to IR")
    st = typed_tree(6)
    regs = {"e3": ("r0", c.at(1, "r0")), "e0": ("r1", c.at(1, "r1")), "e1": ("r2", c.at(1, "r2")),
            "e2": ("r3", c.at(1, "r3")), "e4": ("= r3", c.at(2, "simply")), "e5": ("r4", c.at(3, "built"))}
    gone = c.ri(0, "disappear", d=0.8)
    for k, (reg, tt) in regs.items():
        p = c.r(tt - 0.2, 0.7)
        n = st["nodes"][k]
        if p > 0:
            n["label"] = reg
            n["settle"] = p
            n["col"] = mix((80, 86, 104), OK, p)
            n["text_col"] = OK
        n["tag_a"] = 1 - gone
    for k in ("let", "root"):
        st["nodes"][k]["a"] = 1 - gone * 0.8
    st["tree_a"] = 1
    draw_tree(cv, st, f)
    # params in code → registers
    for k, reg in ((0, "e3"), (1, "e0"), (2, "e1")):
        b, e = A.find(f"b{k}: u8")
        p = c.r(regs[reg][1] - 0.2, 0.5)
        A.highlight(cv, b, b + 2, OK, p * (1 - c.r(c.at(2), 0.5)))
    # length points to e2's register
    la4 = c.ri(2, "pointer", d=0.9)
    x4, y4 = anchor("e4", "left")
    thread(cv, anchor("e4", "top"), anchor("e2", "top"), OK, la4, 1, 2.4, dashed=True, lift=90)
    # IR text
    ia = c.ri(3, "real output", d=0.5)
    rev = {0: c.at(1, "r0"), 1: c.at(1, "r3"), 2: c.at(3, "built"), 3: c.at(3, "returned")}
    for ln in range(4):
        p = c.r(rev[ln], 0.8)
        if p <= 0:
            continue
        txt = scramble(IR4.lines[ln], p, ln, f)
        cv.text(IR4.x, IR4.y + ln * IR4.lh, txt, 20, CODE if p < 1 else TEXT, 1, "mono", 430)
    if ia > 0:
        IR4.draw(cv, a=ia)
    cv.text(IR4.x, IR4.y - 34, "zen --emit=ir hdr.z", 15, FAINT, c.ri(1, "r0"), "mono", 450)


def beat_error(cv, c):
    f = c.frame
    edit = c.ri(0, "Pass", d=0.8)
    la = {i: (0.45 if i <= 4 else 1) for i in range(13)}
    la7 = dict(la)
    la7[7] = 1 - edit
    never = c.ri(4, "never", d=0.6)
    code_draw(cv, A, la=la7, fog_lines=[11], fog_a=1, frame=f, known=list(REC_LINES) + list(SIG_LINES), q_lines=[11])
    BAD.draw(cv, only={7}, line_alpha={7: edit})
    phase_track(cv, active="bodies", done_upto="bodies")
    t_re = c.at(1, "walk")
    t_e4 = c.at(1, "e4")
    t_fail = c.at(2, "fails")
    t_span = c.at(3, "155")
    st = typed_tree(0)
    st["nodes"]["e4"]["label"] = "b1"
    st["nodes"]["e4"]["settle"] = edit
    times = [t_re + 0.3 * i for i in range(4)] + [t_e4]
    for k, tt in zip(POST[:4], times):
        st["nodes"][k].update(tag=TYPES[k], tag_a=c.r(tt + 0.2, 0.2), mark=("ok", c.r(tt + 0.3, 0.2)))
    st["nodes"]["e4"].update(tag="u8", tag_a=c.r(t_e4 + 0.6, 0.3), tag_col=ERR)
    lf = A.find("length: u16")
    fa = c.ri(2, "wants", d=0.6)
    A.highlight(cv, *lf, ERR, fa)
    thread(cv, edge_label_pt("e4"), A.line_end(lf[0]), ERR, fa, 1, 1.8, lift=200)
    st["edge_label_col"] = {"e4": mix(DIM, ERR, fa)}
    fail = c.r(t_fail, 0.4)
    st["nodes"]["e4"].update(mark=("err", fail), col=mix((80, 86, 104), ERR, fail), glow=fail,
                             note="OperandTypeMismatch", note_a=c.ri(2, "diagnostic"), note_col=ERR, note_below=True)
    st["nodes"]["e5"]["a"] = 1 - 0.6 * fail
    draw_tree(cv, st, f)
    walker(cv, POST[:5], c.t, 0, times=times, col=ERR if c.t > t_fail else TEAL)
    # span home
    sa = c.r(t_span - 0.3, 0.5)
    span_bracket(cv, BAD, 155, 157, ERR, sa)
    BAD.highlight(cv, 155, 157, ERR, max(c.r(t_fail, 0.4), 0))
    x0, y0, x1, y1 = node_box(cv, "e4", "b1")
    bx0, by0, bx1, by1 = BAD.box(155, 157, 2)
    thread(cv, (NODES["e4"][0], NODES["e4"][1] + 62), ((bx0 + bx1) / 2, by1 + 50), ERR, c.ri(2, "span of the node", d=1.0), 1, 2.4, lift=-240)
    ta = c.ri(3, "driver", d=0.5)
    msg = [("hdr_bad.z", TEXT), (":", PUNCT), ("155-157", TYPE), (": operands must have the same type", ERR), (": b1", NAME)]
    reveal = c.ri(3, "driver", d=2.0)
    shown, total = [], sum(len(s) for s, _ in msg)
    budget = int(total * reveal)
    for s, col in msg:
        shown.append((s[:max(0, budget)], col))
        budget -= len(s)
    terminal(cv, [[("$ zen --emit=ir hdr_bad.z", DIM)], shown], ta)
    cv.text(CX + 640, CY + 11 * A.lh, "never opened", 18, ERR, never, "sans", 600)


def beat_rule(cv, c):
    f = c.frame
    code_draw(cv, A, frame=f, known=list(REC_LINES) + list(SIG_LINES) + [6, 7, 11])
    draw_tree(cv, typed_tree(6), f)
    a1, a2, a3 = c.ri(1, None, d=0.9), c.ri(2, None, d=0.9), c.ri(3, None, d=0.9)
    sb = A.find("Header {")
    cv.arrow(A.mid_left(sb[0], sb[0] + 6), A.mid_left(0, 6), TYPE, a1, 1, 2.6, "arc")
    A.highlight(cv, sb[0], sb[0] + 6, TYPE, a1 * (1 - a2 * 0.6))
    A.highlight(cv, 0, 6, TYPE, a1 * (1 - a2 * 0.6))
    cb = A.find("join_be(b1")
    s2 = A.find("join_be = (")
    cv.arrow(A.mid_left(cb[0], cb[0] + 7), A.mid_left(s2[0], s2[0] + 7), NAME, a2, 1, 2.6, "arc")
    A.highlight(cv, cb[0], cb[0] + 7, NAME, a2 * (1 - a3 * 0.6))
    A.highlight(cv, s2[0], s2[0] + 7, NAME, a2 * (1 - a3 * 0.6))
    for k in ("e0", "e1"):
        cv.arrow(anchor(k, "top"), (NODES["e2"][0] + (-22 if k == "e0" else 22), NODES["e2"][1] + NH / 2 + 4), OK, a3, 1, 2.6, "v")
    rows = [("records  →  signatures", a1, TYPE), ("signatures  →  bodies", a2, NAME), ("children  →  parents", a3, OK)]
    for k, (txt, a, col) in enumerate(rows):
        big_text(cv, 1060, 790 + k * 40, txt, 24, a, col, f, a, 60 + k, 520, "mono")
    ra = c.ri(4, None, d=0.6)
    big_text(cv, W / 2, 1000, "every question is asked after its answer exists", 30, ra, WHITE, f, c.ri(4, None, d=1.6), 70, 600,
             anchor="ms")


# ---------------------------------------------------------------- proposal beats
def beat_proposal(cv, c):
    f = c.frame
    A.draw(cv, a=0.5)
    draw_tree(cv, typed_tree(6, tree_a=0.35), f)
    pa = c.ri(0, "design", d=0.6)
    big_text(cv, 1060, 500, "from here on: design", 34, pa, META, f, c.ri(0, "design", d=1.2), 80, 600)
    big_text(cv, 1060, 544, "not compiler behavior", 34, pa, META, f, c.ri(0, "design", off=0.4, d=1.2), 81, 600)
    ta = c.ri(1, "Right now", d=0.5)
    pill(cv, 1060, 620, "grammar.js: parses @meta", 0, c.ri(1, "accepts"), 17)
    pill(cv, 1360, 620, "read_ast: rejects it", 0, c.ri(1, "rejects"), 17)
    terminal(cv, [[("$ zen --emit=ir m.z", DIM)],
                  [("m.z:21-29: ", TYPE), ("expression is outside the bootstrap subset", ERR), (": @meta(n)", NAME)]],
             c.ri(1, "outside", d=0.5), label="terminal · today")


def morph(cv, c, p, f):
    """Hand-written body fades out, then the @meta version settles in, line by line."""
    out = clamp(p * 2)
    inn = clamp(p * 2 - 1)
    la_a = {i: (1 if i < 5 else 1 - out) for i in range(13)}
    A.draw(cv, line_alpha=la_a)
    fog(cv, A, range(5, 13), math.sin(out * math.pi) * 0.8, f)
    for ln in range(5, len(B.lines)):
        txt = B.lines[ln]
        settle = clamp(inn * 1.4 - (ln - 5) * 0.08)
        if settle <= 0:
            continue
        if settle < 1:
            cv.text(B.x, B.y + ln * B.lh, scramble(txt, settle, ln, f), B.size, META if ln == 6 else CODE, settle, "mono", 430)
        else:
            B.draw(cv, only={ln})


def beat_meta_source(cv, c):
    f = c.frame
    p = c.ri(0, "don't write", d=1.4)
    morph(cv, c, p, f)
    draw_tree(cv, typed_tree(6, tree_a=0.35 * (1 - p)), f)
    sig = B.find("decode_header*: (b0: u8, b1: u8, b2: u8) Header")
    meta = B.find("@meta(Header).decoder(.BigEndian)")
    B.highlight(cv, *sig, TEAL, c.ri(0, "signature") * (1 - c.ri(1, "Instead") * 0.5), "under")
    ma = c.ri(1, "@meta", d=0.5)
    B.highlight(cv, *meta, META, ma)
    big_text(cv, 1060, 480, "a generator writes the body", 32, ma, META, f, c.ri(1, "generator", d=1.2), 90, 600)
    cv.segs(1060, 530, [("@meta(Header)", META), ("  reads the checked record", DIM)], 22, c.ri(1, "Header", d=0.5))
    cv.segs(1060, 566, [(".decoder(.BigEndian)", META), ("  picks the generator", DIM)], 22, c.ri(1, "decoder", d=0.5))


def beat_meta_when(cv, c):
    f = c.frame
    ins = c.ri(3, "one gap", d=1.2)
    ra = c.ri(1, "after", d=0.6)
    ba = c.ri(2, "before", d=0.6)
    B.draw(cv, a=0.75)
    # what it reads (checked first) and what it produces, pointed at in the code
    for needle in ("Header = {", "kind: u8", "length: u16", "decode_header*: (b0: u8, b1: u8, b2: u8) Header"):
        B.highlight(cv, *B.find(needle), TEAL, ra * (1 - ba * 0.6))
    B.highlight(cv, *B.find("@meta(Header).decoder(.BigEndian)"), TYPE, ba * (1 - ins * 0.5))
    Y = 860
    cen = phase_track(cv, active=None, x=200, y=Y, size=24, meta_p=ins, done_upto=None)
    xa0 = 200
    xa1 = cen["traits · impls · natives"][0] + 120
    cv.line([(xa0, Y + 60), (xa0, Y + 72), (xa1, Y + 72), (xa1, Y + 60)], TEAL, 2, ra)
    big_text(cv, (xa0 + xa1) / 2, Y + 108, "it reads these, so they come first", 22, ra, TEAL, f, c.ri(1, "after", d=1.2), 91, 520, anchor="ms")
    bx = cen["bodies"][0]
    cv.line([(bx - 70, Y + 60), (bx - 70, Y + 72), (bx + 70, Y + 72), (bx + 70, Y + 60)], TYPE, 2, ba)
    big_text(cv, bx, Y + 108, "it produces one of these", 22, ba, TYPE, f, c.ri(2, "before", d=1.2), 92, 520, anchor="ms")
    if "@meta" in cen:
        mx, my = cen["@meta"]
        cv.arrow((mx, Y - 70), (mx, Y - 8), META, ins, 1, 2.6, "v")
        big_text(cv, mx, Y - 82, "the only gap that fits", 24, ins, META, f, ins, 93, 600, anchor="ms")
    cv.text(1100, 300, "check() in sema.cpp, in order,", 18, DIM, c.r(0.3), "mono", 430)
    cv.text(1100, 330, "plus one proposed step", 18, META, c.r(0.3) * ins, "mono", 430)


B_REC = (0, 1, 2, 3)
B_SIG = (5, 8)


def beat_meta_reads(cv, c):
    f = c.frame
    code_draw(cv, B, fog_lines=[9], fog_a=1, frame=f, known=list(B_REC) + list(B_SIG), q_lines=[9],
              known_a=c.ri(0, "already", d=0.5))
    phase_track(cv, active="@meta", meta_p=1, done_upto="bodies")
    meta = B.find("@meta(Header)")
    B.highlight(cv, *meta, META, 1)
    mb = B.box(*meta, 2)
    top = ((mb[0] + mb[2]) / 2, mb[1] - 2)
    bot = ((mb[0] + mb[2]) / 2, mb[3] + 4)
    pf = c.ri(1, "fields", d=0.9)
    for k, needle in enumerate(("kind: u8", "length: u16")):
        b, e = B.find(needle)
        p = c.ri(1, "fields", off=0.2 * k, d=0.9)
        B.highlight(cv, b, e, META, p * 0.8)
        thread(cv, (B.box(*meta, 2)[2] + 6, (mb[1] + mb[3]) / 2), B.mid_right(b, e), META, p, 1, 2, lift=-120)
    ps = c.ri(2, "signature", d=0.6)
    B.highlight(cv, *B.find("(b0: u8, b1: u8, b2: u8) Header"), META, ps * 0.8)
    pj = c.ri(2, "join_be", d=0.9)
    jb_sig = B.find("join_be = (high: u8, low: u8) u16")
    B.highlight(cv, *jb_sig, META, pj * 0.8)
    thread(cv, bot, ttop(B, jb_sig[0] + 20, jb_sig[0] + 26), META, pj, 1, 2, lift=0)
    xa = c.ri(3, "can't see", d=0.6)
    jb = B.find("(high.as_u16()")
    x, y = B.line_end(jb[0])
    cv.cross(x + 20, y, ERR, xa, 16)
    big_text(cv, x + 44, y + 7, "no checked bodies exist yet", 22, xa, ERR, f, xa, 94, 520)
    labels = [("checked record: kind u8, length u16", c.ri(1, "fields")), ("signature: (u8, u8, u8) → Header", c.ri(2, "signature")),
              ("other signatures: join_be (u8, u8) → u16", c.ri(2, "join_be"))]
    for k, (txt, a) in enumerate(labels):
        big_text(cv, 1060, 520 + k * 44, txt, 23, a, META, f, a, 95 + k, 500, "mono")


GEN_TOK = {"e3": B.find("kind: u8"), "e2": B.find("length: u16"), "e0": B.find("length: u16"), "e1": B.find("length: u16"),
           "let": B.find("length: u16"), "e4": B.find("length: u16"), "e5": B.find("@meta(Header)"), "root": B.find("@meta(Header)")}


def meta_tree(c, births, violet=1.0):
    st = grow_state(c, births)
    for k, n in st["nodes"].items():
        n["col"] = mix((80, 86, 104), META, violet)
    return st


def beat_meta_writes(cv, c):
    f = c.frame
    code_draw(cv, B, frame=f, known=list(B_REC) + list(B_SIG), fog_lines=[9], fog_a=1, q_lines=[9])
    phase_track(cv, active="@meta", meta_p=1, done_upto="bodies")
    births = {"root": c.at(0, "writes"), "e3": c.at(0, "b0"), "e5": c.at(0, "kind") - 0.4,
              "let": c.at(1, "length"), "e2": c.at(1, "join_be"), "e0": c.at(1, "b1"), "e1": c.at(1, "b2"),
              "e4": c.at(1, "length") + 0.5}
    st = meta_tree(c, births)
    same = c.ri(2, "same tree", d=0.5)
    for k in POST:
        if k in st["nodes"]:
            st["nodes"][k]["id_a"] = same
    nospan = c.ri(3, "No span", d=0.5) * (1 - c.ri(4, "borrows", d=0.5))
    for k in POST:
        if k in st["nodes"]:
            st["nodes"][k].update(tag="span: none", tag_a=nospan, tag_col=ERR)
    draw_tree(cv, st, f)
    streams(cv, c, births, code=B, tokens=GEN_TOK, col=META)
    # borrowed spans: threads from each node to its origin field
    ba = c.ri(4, "borrows", d=1.2)
    origin = {"e0": "length: u16", "e1": "length: u16", "e2": "length: u16", "e3": "kind: u8", "e4": "length: u16"}
    for k, needle in origin.items():
        b, e = B.find(needle)
        thread(cv, anchor(k, "left"), B.line_end(b), META, ba, 0.55, 1.5, dashed=True, lift=160)
    ra = c.ri(4, "related", d=0.6)
    meta = B.find("@meta(Header).decoder(.BigEndian)")
    B.highlight(cv, *meta, META, ra, "under")
    thread(cv, anchor("e5", "left"), B.line_end(meta[0]), META, ra, 0.8, 1.8, dashed=True)
    big_text(cv, 1060, 800, "origin: the field that caused the node", 22, ba, META, f, ba, 101, 520)
    big_text(cv, 1060, 836, "related: the @meta call", 22, ra, META, f, ra, 102, 520)


def beat_meta_check(cv, c):
    f = c.frame
    code_draw(cv, B, frame=f, known=list(B_REC) + list(B_SIG), fog_lines=[9], fog_a=1, q_lines=[9])
    phase_track(cv, active="bodies", meta_p=1, done_upto="bodies")
    st = tree_full()
    for k in NODES:
        st["nodes"][k]["col"] = META
    t0 = c.at(0, "walk")
    times = [t0 + 0.35 * i for i in range(6)]
    for k, tt in zip(POST, times):
        st["nodes"][k].update(tag=TYPES[k], tag_a=c.r(tt + 0.2, 0.25), mark=("ok", c.r(tt + 0.3, 0.25)))
    draw_tree(cv, st, f)
    walker(cv, POST, c.t, 0, times=times)
    ia = c.ri(1, "IR", d=0.6)
    IR4.draw(cv, a=ia)
    big_text(cv, IR4.x, IR4.y - 34, "same IR as the hand-written body", 18, ia, OK, f, ia, 110, 600)
    ga = c.ri(1, "isn't trusted", d=0.5)
    big_text(cv, CX, 900, "the generator is just another source of syntax", 24, ga, WHITE, f, c.ri(1, "isn't trusted", d=1.2), 111, 500)


def beat_meta_error(cv, c):
    f = c.frame
    edit = c.ri(0, "widens", d=0.8)
    la = {i: 1 for i in range(len(B.lines))}
    la[2] = 1 - edit
    code_draw(cv, B, la=la, frame=f, known=list(B_REC) + list(B_SIG), fog_lines=[9], fog_a=1, q_lines=[9])
    if edit > 0:
        cv.text(B32.x, B32.y + 2 * B32.lh, scramble(B32.lines[2], edit, 7, f), B32.size, CODE, edit, "mono", 430)
        if edit >= 1:
            B32.draw(cv, only={2})
    phase_track(cv, active="bodies", meta_p=1, done_upto="bodies")
    t_e4 = c.at(1, "e4")
    t_back = c.at(2, "thread")
    t_rel = c.at(2, "related")
    st = tree_full()
    for k in NODES:
        st["nodes"][k]["col"] = META
    times = [c.at(1, "walk") - 1.6 + 0.3 * i for i in range(4)] + [t_e4]
    for k, tt in zip(POST[:4], times):
        st["nodes"][k].update(tag=TYPES[k], tag_a=c.r(tt, 0.2), mark=("ok", c.r(tt + 0.2, 0.2)))
    fail = c.ri(1, "fails", d=0.4)
    st["nodes"]["e4"].update(tag="u16", note="needs u32", note_a=1, note_col=ERR, note_below=True, tag_a=c.r(t_e4 + 0.4, 0.3), tag_col=ERR, mark=("err", fail),
                             col=mix(META, ERR, fail), glow=fail)
    st["nodes"]["e5"]["a"] = 1 - 0.6 * fail
    draw_tree(cv, st, f)
    walker(cv, POST[:5], c.t, 0, times=times, col=ERR if fail > 0.5 else META)
    lf = B32.find("length: u32")
    # origin thread lights up red, travelling home
    p = c.r(t_back - 0.2, 1.2)
    thread(cv, anchor("e4", "left"), B.line_end(lf[0]), META, 1, 0.45, 1.5, dashed=True, lift=220)
    thread(cv, anchor("e4", "left"), B.line_end(lf[0]), ERR, p, 1, 3, lift=220)
    B32.highlight(cv, *lf, ERR, c.r(t_back + 0.8, 0.4))
    meta = B.find("@meta(Header).decoder(.BigEndian)")
    B.highlight(cv, *meta, META, c.r(t_rel, 0.4), "under")
    da = c.r(t_back + 0.6, 0.5)
    terminal(cv, [[("hdr.z:", TEXT), (f"{lf[0]}-{lf[1]}", TYPE), (": operands must have the same type", ERR), (": length: u32", NAME)],
                  [("  related: ", DIM), (f"hdr.z:{meta[0]}-{meta[1]}", TYPE), (": ", PUNCT), ("@meta(Header).decoder(.BigEndian)", META)]],
             da, y=900, label="terminal · proposed output")
    na = c.ri(3, "one span", d=0.5)
    cv.segs(1060, 830, [("Diagnostic { code, span, ", CODE), ("related", META), (" }", CODE)], 21, na)


def beat_meta_close(cv, c):
    f = c.frame
    code_draw(cv, B, frame=f, known=list(B_REC) + list(B_SIG), meta_known=[6])
    draw_tree(cv, typed_tree(6, 0.5), f)
    phase_track(cv, active="@meta", meta_p=1)
    a0 = c.ri(0, "new kind", d=0.6)
    big_text(cv, 1060, 790, "no new kind of checking", 28, a0, TEAL, f, c.ri(0, "new kind", d=1.2), 120, 600)
    a1 = c.ri(1, "one new step", d=0.6)
    big_text(cv, 1060, 836, "one new step: where the rule allows", 26, a1, META, f, c.ri(1, "one new step", d=1.2), 121, 520)
    a2 = c.ri(1, "one new field", d=0.6)
    big_text(cv, 1060, 878, "one new field: origin, so errors find home", 26, a2, META, f, c.ri(1, "one new field", d=1.4), 122, 520)


BEAT_FN = {
    "intro": beat_intro, "tree": beat_tree, "span": beat_span, "records": beat_records, "signatures": beat_signatures,
    "bind": beat_bind, "walk": beat_walk, "let": beat_let, "tail": beat_tail, "frozen": beat_frozen, "ir": beat_ir,
    "error": beat_error, "rule": beat_rule, "proposal": beat_proposal, "meta_source": beat_meta_source,
    "meta_when": beat_meta_when, "meta_reads": beat_meta_reads, "meta_writes": beat_meta_writes,
    "meta_check": beat_meta_check, "meta_error": beat_meta_error, "meta_close": beat_meta_close,
}
STARTS = [b["start"] for b in TIMING["beats"]]


def draw_beat(k, local, gt, frame):
    b = TIMING["beats"][k]
    cv = Canvas()
    grid_lines(cv)
    c = Clock(b, local, SENT, frame)
    BEAT_FN[b["beat"]](cv, c)
    chrome(cv, c, gt)
    im = cv.frame()
    g = glow(gt, palette_for(b["beat"]))
    im = ImageChops.screen(im, g)
    return im


def render(gt, frame=None):
    frame = int(gt * FPS) if frame is None else frame
    k = max(0, bisect.bisect_right(STARTS, gt) - 1)
    b = TIMING["beats"][k]
    local = gt - b["start"]
    im = draw_beat(k, local, gt, frame)
    if k > 0 and local < 0.5:
        prev = TIMING["beats"][k - 1]
        pim = draw_beat(k - 1, prev["dur"] - 0.02, gt, frame)
        p = ease(local / 0.5)
        pim = pim.filter(ImageFilter.GaussianBlur(10 * p))
        im = Image.blend(pim, im, p)
    im = ImageChops.add(im, grain(frame % 6))
    return im


def render_segment(args):
    idx, f0, f1, path = args
    ff = imageio_ffmpeg.get_ffmpeg_exe()
    proc = subprocess.Popen([ff, "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}",
                             "-r", str(FPS), "-i", "-", "-c:v", "libx264", "-preset", "medium", "-crf", "16",
                             "-pix_fmt", "yuv420p", path], stdin=subprocess.PIPE)
    for fr in range(f0, f1):
        proc.stdin.write(render(fr / FPS, fr).tobytes())
    proc.stdin.close()
    proc.wait()
    return path


def main():
    if sys.argv[1] == "preview":
        out = HERE / "preview2"
        out.mkdir(exist_ok=True)
        for s in sys.argv[2:]:
            t = float(s)
            render(t).save(out / f"t{t:07.2f}.png")
        return
    total = TIMING["total"]
    nframes = int(total * FPS)
    seg_dir = HERE / "segments2"
    seg_dir.mkdir(exist_ok=True)
    n = 10
    per = math.ceil(nframes / n)
    jobs = [(i, i * per, min(nframes, (i + 1) * per), str(seg_dir / f"seg{i:02d}.mp4")) for i in range(n)]
    with Pool(n) as pool:
        paths = pool.map(render_segment, jobs)
    lst = seg_dir / "list.txt"
    lst.write_text("".join(f"file '{p}'\n" for p in paths))
    ff = imageio_ffmpeg.get_ffmpeg_exe()
    out = HERE / "zen-sema-and-meta-v2.mp4"
    subprocess.run([ff, "-y", "-loglevel", "error", "-f", "concat", "-safe", "0", "-i", str(lst), "-i", str(HERE / "narration2.wav"),
                    "-c:v", "copy", "-c:a", "aac", "-b:a", "192k", "-ar", "48000", "-shortest", "-movflags", "+faststart", str(out)],
                   check=True)
    print(out)


if __name__ == "__main__":
    main()

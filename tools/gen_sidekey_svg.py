#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Builds the M4 / M5 keycaps (mouse side buttons) from Wheeler's M and digit keycaps.

Regenerates SKSE/Plugins/wheeler/resources/key/M4_Key_Dark.svg and M5_Key_Dark.svg, the two keycaps the mod's package
ships into Wheeler's key/ folder (spec 022, FR-005a). Taken from the fork of the mod (commit aa1c2b3).

Why a square canvas:
    every keycap of the icon pack has a 100x100 canvas. Wide legends (Shift / Caps Lock / Enter) do not widen the
    canvas; they use a smaller scale, so the wider keycap fits the same square:
        letter and digit keys  matrix(0.35802887, ...)  body 16.05..84.95 x 17.30..83.65
        wide keys              matrix(0.29430849, ...)  body  8.05..92.95 x 22.10..78.80
    Both fill the canvas with the 5-unit stroke. This script copies the wide-key geometry: body and panel are the
    same as Shift and Caps Lock, only the legend differs.

Why the legend is scaled by 1.2165:
    the legend is taken from the stock M / 4 / 5 glyphs (content coordinates). The wide-key scale is smaller than the
    letter-key scale (0.29430849 vs 0.35802887), so the glyphs are scaled by 0.35802887 / 0.29430849 ~ 1.21652 in
    content coordinates to render at the size of a normal M key (about 9 px high at 1440p).

Usage: python gen_sidekey_svg.py <source folder> <output folder>
The source folder holds the stock M_Key_Dark.svg / 4_Key_Dark.svg / 5_Key_Dark.svg (Wheeler's resources/key/).

Output: M4_Key_Dark.svg / M5_Key_Dark.svg, square 100x100 (no special drawing logic needed).
"""
import os
import re
import sys

# The transform of the wide keys (Shift / Caps Lock / Enter), copied as is
SCALE_W = 0.29430849
TX_W = -1.6334121
TY_W = -1.6144881
SCALE_LETTER = 0.35802887      # letter/digit key scale, gives the legend scale-up
VIEWBOX = 26.458333
PX = 100.0

# Keycap geometry (content coordinates): identical to Shift / Caps Lock
BODY_X0, BODY_X1 = 8.05, 92.95
BODY_Y0, BODY_Y1 = 22.10, 78.80
BODY_R, BODY_BULGE, BODY_STROKE = 5.85, 1.25, 5.0
PANEL_X0, PANEL_X1 = 15.85, 85.10
PANEL_Y0, PANEL_Y1 = 29.95, 70.95
PANEL_R, PANEL_BULGE, PANEL_STROKE = 4.2, 1.15, 4.0

LEGEND_SCALE = SCALE_LETTER / SCALE_W      # 1.21652: the stock glyph size once scaled in content coordinates
M_LEFT, M_RIGHT = 36.5, 64.45              # horizontal extent of the stock M glyph
GLYPH_GAP = 3.0                            # gap between M and the digit (content coordinates)
DIGIT_SLOT_W = 19.05                       # digit slot width ("4" is the widest), same for both keycaps
CENTER_X = (BODY_X0 + BODY_X1) / 2.0       # 50.5
CENTER_Y = (PANEL_Y0 + PANEL_Y1) / 2.0     # 50.45
GLYPH_H = 24.8                             # stock glyph height, for vertical centering

FILL_BODY = "#353535"
FILL_PANEL = "#595959"
FILL_GLYPH = "#cdcdcd"
STROKE_OUTER = "#1d1d1d"
STROKE_INNER = "#696969"

CMD_ARITY = {"M": 2, "L": 2, "T": 2, "H": 1, "V": 1, "C": 6, "S": 4, "Q": 4, "A": 7, "Z": 0}
X_ARG_INDEX = {"M": (0,), "L": (0,), "T": (0,), "H": (0,), "C": (0, 2, 4), "S": (0, 2), "Q": (0, 2), "A": (5,)}
Y_ARG_INDEX = {"M": (1,), "L": (1,), "T": (1,), "V": (0,), "C": (1, 3, 5), "S": (1, 3), "Q": (1, 3), "A": (6,)}

TOKEN_RE = re.compile(r"[MmLlHhVvCcSsQqTtAaZz]|-?\d*\.?\d+(?:[eE][-+]?\d+)?")


def path_tokens(d):
    return TOKEN_RE.findall(d)


def fmt(v):
    s = f"{v:.4f}".rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s


def glyph_bbox(d):
    """Glyph bounding box (x0, x1, y0, y1). Used for layout only; approximate is enough."""
    tokens = path_tokens(d)
    xs, ys = [], []
    i, cmd, cx, cy = 0, None, 0.0, 0.0
    while i < len(tokens):
        tok = tokens[i]
        if tok.isalpha():
            cmd = tok
            i += 1
            continue
        arity = CMD_ARITY[cmd.upper()]
        args = [float(t) for t in tokens[i:i + arity]]
        i += arity
        for idx in X_ARG_INDEX.get(cmd.upper(), ()):
            if idx < len(args):
                xs.append(args[idx] if cmd.isupper() else cx + args[idx])
        for idx in Y_ARG_INDEX.get(cmd.upper(), ()):
            if idx < len(args):
                ys.append(args[idx] if cmd.isupper() else cy + args[idx])
        u = cmd.upper()
        if u in ("M", "L", "T"):
            cx, cy = (args[0], args[1]) if cmd.isupper() else (cx + args[0], cy + args[1])
        elif u == "H":
            cx = args[0] if cmd.isupper() else cx + args[0]
        elif u == "V":
            cy = args[0] if cmd.isupper() else cy + args[0]
        elif u in ("C", "S", "Q"):
            cx, cy = (args[-2], args[-1]) if cmd.isupper() else (cx + args[-2], cy + args[-1])
        elif u == "A":
            cx, cy = (args[5], args[6]) if cmd.isupper() else (cx + args[5], cy + args[6])
    return min(xs), max(xs), min(ys), max(ys)


def rect_path(x0, x1, y0, y1, r, bulge):
    """Rounded rectangle with slightly concave sides (the barrel shape of the stock keycaps)."""
    y0r, y1r = y0 + r, y1 - r
    ymid = (y0r + y1r) / 2.0
    return " ".join([
        f"M {fmt(x1)},{fmt(y0r)}",
        f"Q {fmt(x1 - bulge)},{fmt(ymid)} {fmt(x1)},{fmt(y1r)}",
        f"Q {fmt(x1)},{fmt(y1)} {fmt(x1 - r)},{fmt(y1)}",
        f"H {fmt(x0 + r)}",
        f"Q {fmt(x0)},{fmt(y1)} {fmt(x0)},{fmt(y1r)}",
        f"Q {fmt(x0 + bulge)},{fmt(ymid)} {fmt(x0)},{fmt(y0r)}",
        f"Q {fmt(x0)},{fmt(y0)} {fmt(x0 + r)},{fmt(y0)}",
        f"H {fmt(x1 - r)}",
        f"Q {fmt(x1)},{fmt(y0)} {fmt(x1)},{fmt(y0r)}",
        "Z",
    ])


def glyph_of(svg_path):
    """The glyph path of a keycap SVG (the 3rd <path>: the first two are the body and the panel)."""
    src = open(svg_path, encoding="utf-8").read()
    tags = re.findall(r"<path\b[^>]*>", src)
    return re.search(r'(?:^|\s)d="([^"]*)"', tags[2]).group(1)


def glyph_transform(bbox, left, top, scale):
    """Scales the glyph by `scale` and puts its bounding box's top-left corner at (left, top)."""
    tx = left - scale * bbox[0]
    ty = top - scale * bbox[2]
    return f"matrix({fmt(scale)},0,0,{fmt(scale)},{fmt(tx)},{fmt(ty)})"


def build(src_dir, out_dir, digit_svg, out_name):
    m_glyph = glyph_of(os.path.join(src_dir, "M_Key_Dark.svg"))
    d_glyph = glyph_of(os.path.join(src_dir, digit_svg))
    m_box = glyph_bbox(m_glyph)
    d_box = glyph_bbox(d_glyph)

    s = LEGEND_SCALE
    m_w = (m_box[1] - m_box[0]) * s
    d_w = (d_box[1] - d_box[0]) * s
    legend_w = m_w + GLYPH_GAP * s + DIGIT_SLOT_W * s
    left = CENTER_X - legend_w / 2.0
    top = CENTER_Y - (GLYPH_H * s) / 2.0
    slot_left = left + m_w + GLYPH_GAP * s
    d_left = slot_left + (DIGIT_SLOT_W * s - d_w) / 2.0     # digit centered in its slot

    body_d = rect_path(BODY_X0, BODY_X1, BODY_Y0, BODY_Y1, BODY_R, BODY_BULGE)
    panel_d = rect_path(PANEL_X0, PANEL_X1, PANEL_Y0, PANEL_Y1, PANEL_R, PANEL_BULGE)

    svg = f'''<?xml version="1.0" encoding="UTF-8" standalone="no"?>
<svg
   width="{PX:.0f}"
   height="{PX:.0f}"
   viewBox="0 0 {VIEWBOX:.6f} {VIEWBOX:.6f}"
   version="1.1"
   xmlns="http://www.w3.org/2000/svg">
  <g transform="matrix({SCALE_W},0,0,{SCALE_W},{fmt(TX_W)},{fmt(TY_W)})">
    <path d="{body_d}" fill="{FILL_BODY}" />
    <path d="{panel_d}" fill="{FILL_PANEL}" />
    <path d="{m_glyph}" transform="{glyph_transform(m_box, left, top, s)}" fill="{FILL_GLYPH}" />
    <path d="{d_glyph}" transform="{glyph_transform(d_box, d_left, top, s)}" fill="{FILL_GLYPH}" />
    <path d="{body_d}" fill="none" stroke="{STROKE_OUTER}" stroke-width="{BODY_STROKE}" />
    <path d="{panel_d}" fill="none" stroke="{STROKE_INNER}" stroke-width="{PANEL_STROKE}" />
  </g>
</svg>
'''
    out_path = os.path.join(out_dir, out_name)
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(svg)
    print(f"{out_name}: legend {left:.2f}..{left + legend_w:.2f} (width {legend_w:.2f}), "
          f"glyph height {GLYPH_H * s:.2f}, keycap {BODY_X0}..{BODY_X1}, legend scale {s:.5f}, {len(svg)} B")


def main():
    src_dir = sys.argv[1] if len(sys.argv) > 1 else "."
    out_dir = sys.argv[2] if len(sys.argv) > 2 else "."
    os.makedirs(out_dir, exist_ok=True)
    build(src_dir, out_dir, "4_Key_Dark.svg", "M4_Key_Dark.svg")
    build(src_dir, out_dir, "5_Key_Dark.svg", "M5_Key_Dark.svg")


if __name__ == "__main__":
    main()

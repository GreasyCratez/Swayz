#!/usr/bin/env python3
"""Swayz skin: writes Plugin Skins (TUI.json, Q-Links.json, every PNG) from code, plus screen previews.

1.2.0 (2026-12-13): the SWAY page is a two-circle stereo modulator in the style of the flat sage-green
phaser / flanger / chorus plugin the original Sway was made after (the user's reference). Drawn from code, no
copied artwork, our own wordmark and mark.

Two tabs (function keys):
  SWAY    top left: the bubbly, swaying wordmark with PHASER / FLANGER / CHORUS stacked beside it (the lit word is Mode).
          Two big circles, LEFT and RIGHT: the dark arc at the top of each ring is Rate, the blob and the pale arc at
          the bottom are Depth. The link between the circles; SHAPE (sine / triangle / square) top centre; the
          Greasy.wtf mark and the on / off switch (Engage) top right; FEEDBACK, OUT and DRY / WET sliders along the
          bottom. Our spin: the blob centres are record labels on a spindle (two decks, LEFT and RIGHT).
          Q-Links: three columns read top to bottom (left side, centre, right side).
  BENT    the circuit-bent board (tools/bent_board.py + tools/bent_spec.py): two Q-Link rows, as before.

One layout table (sway_widgets) drives both TUI.json and the previews. No MenuOverlay anywhere (it draws blank on the
MPC): every choice is a row of touch buttons; knobs and sliders open the KnobOverlay on a double tap.

Usage:  make_skin.py <build/params.json> <out skins dir> [--preview <dir>]
"""
import argparse
import json
import math
import os
import shutil
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
from gen_ui import (Obj, obj, dump_json, entry, component_definition, action, knob_filmstrip_data,  # noqa: E402
                    button_data, knob_overlay_data, overlay_component)
import bent_board  # noqa: E402  the BENT page, shared look across the GreasyCratez family
import bent_spec   # noqa: E402  (also registers the lime mask and the jellyfish with bent_board)
import gc_mark     # noqa: E402  the Greasy.wtf mark

FONT_SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
FONT_MED = os.path.join(HERE, "fonts", "BarlowSemiCondensed-Medium.ttf")
FONT_HEAVY = os.path.join(HERE, "fonts", "ArchivoBlack-Regular.ttf")   # the bubbly wordmark is grown from this

# ------------------------------------------------------------------------------------------------------------------
# Parameters: a mirror of src/Swayz.cpp (checked against build/params.json)
# ------------------------------------------------------------------------------------------------------------------
PARAMS = ["Output", "Mode", "Rate L", "Depth L", "Rate R", "Depth R", "Link", "Feedback", "Mix", "Engage",
          "Starve", "Drunk", "Jet Lock", "Clk Bleed", "Neg FB", "Leak", "Stages", "Bend", "Shape"]
P = {n: i for i, n in enumerate(PARAMS)}
CHOICES = {"Mode": ["Phaser", "Flanger", "Chorus"], "Stages": ["4", "6", "12"], "Shape": ["Sine", "Triangle", "Square"]}
BOOLS = ["Link", "Engage", "Bend"]
RANGES = {"Output": (-12.0, 12.0, False), "Rate L": (0.02, 10.0, True), "Rate R": (0.02, 10.0, True)}   # else 0..100


def H(name):
    return "Parameter %d" % P[name]


# ------------------------------------------------------------------------------------------------------------------
# Palette: dusty blue (1.2.0: the user chose blue so it is not the reference's green); the light / dark steps
# follow the reference's flat ground (outer, panel, blob), pale rings, one darker ink
# ------------------------------------------------------------------------------------------------------------------
BG = (139, 179, 219)            # the outer face
PANEL = (130, 169, 208)         # the big inner panel
BOX = (128, 167, 206)           # the wordmark / shape boxes
BOX2 = (154, 191, 228)          # the mark's box, a step lighter
BLOB = (104, 137, 170)
GROOVE = (114, 147, 180)        # record grooves in the blob, a shade lighter than it
LINE = (186, 213, 241)          # pale rings and outlines
LIGHT = (226, 240, 253)         # wordmark, lit words, the depth arc
ARC = (81, 116, 151)            # the rate arc
INK = (76, 113, 150)            # printed captions
VALUE = (34, 67, 100)            # live values (the MPC draws them)
W, HT = 1280, 628
SS = 4

# Geometry
CY, RING = 340, 200             # circle centre line, ring radius
CX_L, CX_R = 300, 980
BAND_W, BAND_H = 210, 76        # the arc half of a ring band (top: Rate, bottom: Depth)
BAND_IN = 134                   # a band runs from RING + 10 out to this far from the centre
BLOB_S = 264                    # the blob knob (Depth)
BLOB_FRAMES, ARC_FRAMES, SLIDER_FRAMES = 48, 61, 101
LINK_Y = 192
SLD_Y, SLD_H = 596, 30          # slider strips (centre line, height)
CAP_Y = 568                     # slider captions / values
WORD_BOX = (22, 16, 384, 112)
SHAPE_BOX = (556, 18, 724, 112)
MARK_BOX = (1098, 16, 1258, 112)
PANEL_BOX = (22, 124, 1258, 616)
ENGAGE = (1040, 64, 56)         # cx, cy, size of the power ring
ENGAGE_BOX = (1004, 16, 72, 96)  # the button (ring + its ON / OFF caption)
SLIDERS = {"Feedback": (22, 300), "Output": (560, 720), "Mix": (980, 1258)}


def font(path, size):
    return ImageFont.truetype(path, size)


def rgba(rgb, a=255):
    return tuple(rgb) + (a,)


def argb(rgb, a=255):
    return "%02x%02x%02x%02x" % (a, rgb[0], rgb[1], rgb[2])


def mix(c1, c2, t):
    return tuple(int(round(c1[i] + (c2[i] - c1[i]) * t)) for i in range(3))


def tracked(d, xy, text, fnt, fill, track=1.5, anchor="mm"):
    """Text with letter spacing. anchor 'mm' = centred on xy, 'lm' / 'rm' = left / right."""
    widths = [d.textlength(ch, font=fnt) for ch in text]
    total = sum(widths) + track * (len(text) - 1)
    x = xy[0] - total / 2 if anchor[0] == "m" else (xy[0] - total if anchor[0] == "r" else xy[0])
    asc, desc = fnt.getmetrics()
    y = xy[1] - (asc + desc) / 2 + desc * 0.35 if anchor[1] == "m" else xy[1]
    for ch, w_ in zip(text, widths):
        d.text((x, y), ch, font=fnt, fill=fill)
        x += w_ + track
    return total


def downsample(im, w, h):
    return im.resize((w, h), Image.LANCZOS)


def comp(dst, src, xy=(0, 0)):
    dst.paste(src, (int(xy[0]), int(xy[1])), src)


def norm_value(p, v):
    if p in CHOICES:
        return v / max(1, len(CHOICES[p]) - 1)
    if p in BOOLS:
        return float(v)
    lo, hi, log = RANGES.get(p, (0.0, 100.0, False))
    return math.log(v / lo) / math.log(hi / lo) if log else (v - lo) / (hi - lo)


# ------------------------------------------------------------------------------------------------------------------
# Live pieces (film strips and button images)
# ------------------------------------------------------------------------------------------------------------------
def arc_span(v):
    """Degrees of arc for a normalised value: a short stub at 0, 46 degrees at full (it stays inside its band)."""
    return 3.0 + 43.0 * v


def band_strip(side, where, frames=ARC_FRAMES):
    """One ring band's arc half. side 'L' / 'R'; where 'top' (Rate: the dark arc from 12 o'clock outwards) or
    'bottom' (Depth: the pale arc from 6 o'clock outwards). Left circles grow anticlockwise at the top and clockwise
    at the bottom, so the two circles mirror each other."""
    w, h = BAND_W * SS, BAND_H * SS
    # the circle centre in strip coordinates
    cx = BAND_W * SS if side == "L" else 0
    cy = (RING + 10) * SS if where == "top" else -BAND_IN * SS
    r = RING * SS
    col, width = (ARC, 9) if where == "top" else (LIGHT, 9)
    strip = Image.new("RGBA", (BAND_W, BAND_H * frames), (0, 0, 0, 0))
    for fi in range(frames):
        span = arc_span(fi / (frames - 1))
        if where == "top":
            a0, a1 = (-90 - span, -90) if side == "L" else (-90, -90 + span)
        else:
            a0, a1 = (90, 90 + span) if side == "L" else (90 - span, 90)
        im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        d.arc([cx - r, cy - r, cx + r, cy + r], a0, a1, fill=rgba(col), width=width * SS)
        strip.paste(downsample(im, BAND_W, BAND_H), (0, fi * BAND_H))
    return strip


def blob_strip(lobes, twist, frames=BLOB_FRAMES, size=BLOB_S):
    """Depth: the blob grows and wobbles more with depth. Its centre is a record label on a spindle (our spin),
    with a few grooves showing in the blob."""
    big = size * SS
    c = big / 2
    strip = Image.new("RGBA", (size, size * frames), (0, 0, 0, 0))
    for fi in range(frames):
        v = fi / (frames - 1)
        base = (44 + 64 * v) * SS
        amp = (3.0 + 13.0 * v) * SS
        pts = []
        for k in range(720):
            th = 2 * math.pi * k / 720
            r = base + amp * math.sin(lobes * th + twist + 0.9 * v) + 0.32 * amp * math.sin((lobes + 2) * th + 1.3 + twist)
            pts.append((c + r * math.cos(th), c + r * math.sin(th)))
        im = Image.new("RGBA", (big, big), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        d.polygon(pts, fill=rgba(BLOB))
        # grooves: thin rings between the label and the blob's narrowest point
        rmin = base - amp * 1.32
        k = 0
        rg = 38 * SS
        while rg < rmin - 6 * SS:
            d.ellipse([c - rg, c - rg, c + rg, c + rg], outline=rgba(GROOVE), width=int(SS * 1.2))
            rg += 9 * SS
            k += 1
        d.line(pts + [pts[0]], fill=rgba(LINE), width=int(SS * 2.0), joint="curve")
        # the label and the spindle
        lr = 30 * SS
        d.ellipse([c - lr, c - lr, c + lr, c + lr], fill=rgba(PANEL), outline=rgba(LINE), width=int(SS * 1.6))
        d.ellipse([c - 4 * SS, c - 4 * SS, c + 4 * SS, c + 4 * SS], fill=rgba(LINE))
        strip.paste(downsample(im, size, size), (0, fi * size))
    return strip


def slider_strip(w, h=SLD_H, frames=SLIDER_FRAMES, bipolar=False):
    """A thin pale track with a round handle; the part from the start (or the centre) to the handle in the dark ink."""
    big_w, big_h = w * SS, h * SS
    pad = 10 * SS
    y = big_h / 2
    strip = Image.new("RGBA", (w, h * frames), (0, 0, 0, 0))
    for fi in range(frames):
        v = fi / (frames - 1)
        im = Image.new("RGBA", (big_w, big_h), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        x0, x1 = pad, big_w - pad
        hx = x0 + (x1 - x0) * v
        d.line([(x0, y), (x1, y)], fill=rgba(LINE), width=int(2 * SS))
        start = (x0 + x1) / 2 if bipolar else x0
        if abs(hx - start) > SS:
            d.line([(min(start, hx), y), (max(start, hx), y)], fill=rgba(ARC), width=int(4 * SS))
        if bipolar:
            d.line([((x0 + x1) / 2, y - 6 * SS), ((x0 + x1) / 2, y + 6 * SS)], fill=rgba(LINE), width=int(2 * SS))
        r = 8 * SS
        d.ellipse([hx - r, y - r, hx + r, y + r], fill=rgba(LIGHT), outline=rgba(ARC), width=int(1.6 * SS))
        strip.paste(downsample(im, w, h), (0, fi * h))
    return strip


def word_button(text, on, w, h, size=19):
    """A stacked mode word: lit words in the pale wordmark colour with a small bar, the others in the printed ink."""
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    col = LIGHT if on else INK
    tracked(d, (6 * SS, h * SS / 2), text, font(FONT_SEMI, size * SS), rgba(col), track=1.6 * SS, anchor="lm")
    return downsample(big, w, h)


def shape_points(kind, x0, y0, x1, y1, n=64):
    pts = []
    for k in range(n + 1):
        t = k / n
        if kind == 0:
            v = math.sin(2 * math.pi * t)
        elif kind == 1:
            v = 4 * t if t < 0.25 else (2 - 4 * t if t < 0.75 else 4 * t - 4)
        else:
            v = max(-1.0, min(1.0, 5 * math.sin(2 * math.pi * t)))
        pts.append((x0 + (x1 - x0) * t, (y0 + y1) / 2 - (y1 - y0) / 2 * v))
    return pts


def shape_button(kind, on, w, h):
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    if on:
        d.rounded_rectangle([SS, SS, w * SS - SS, h * SS - SS], radius=8 * SS, fill=rgba(BLOB))
    pts = shape_points(kind, 9 * SS, 12 * SS, w * SS - 9 * SS, h * SS - 12 * SS)
    d.line(pts, fill=rgba(LIGHT if on else INK), width=int(2.6 * SS), joint="curve")
    return downsample(big, w, h)


def link_button(on, w=72, h=40):
    """The link: two interlocked rounded links in a pill, like a chain."""
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    pill = [SS * 2, SS * 2, w * SS - SS * 2, h * SS - SS * 2]
    if on:
        d.rounded_rectangle(pill, radius=8 * SS, fill=rgba(LIGHT), outline=rgba(LINE), width=int(1.6 * SS))
    else:
        d.rounded_rectangle(pill, radius=8 * SS, fill=rgba(PANEL), outline=rgba(LINE), width=int(1.6 * SS))
    col = rgba(ARC if on else INK)
    cx, cy = w * SS / 2, h * SS / 2
    lw, lh = 17 * SS, 13 * SS
    for dx in (-7 * SS, 7 * SS):
        d.rounded_rectangle([cx + dx - lw / 2, cy - lh / 2, cx + dx + lw / 2, cy + lh / 2], radius=6 * SS, outline=col,
                            width=int(2.6 * SS))
    if not on:   # unlinked: a gap cut through the middle
        d.rectangle([cx - 2.5 * SS, cy - lh / 2 - 2 * SS, cx + 2.5 * SS, cy + lh / 2 + 2 * SS], fill=rgba(PANEL))
    return downsample(big, w, h)


def engage_button(on):
    """On / off: a power glyph in a ring (lit = a filled pale disc), its ON / OFF caption under it."""
    bw, bh = ENGAGE_BOX[2], ENGAGE_BOX[3]
    s = ENGAGE[2]
    big = Image.new("RGBA", (bw * SS, bh * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    c, r = bw * SS / 2, s * SS / 2 - 3 * SS
    cyy = 8 * SS + s * SS / 2
    if on:
        d.ellipse([c - r, cyy - r, c + r, cyy + r], fill=rgba(LIGHT), outline=rgba(LINE), width=int(2 * SS))
        col = ARC
    else:
        d.ellipse([c - r, cyy - r, c + r, cyy + r], fill=rgba(BOX), outline=rgba(LINE), width=int(2 * SS))
        col = INK
    g = r * 0.48
    d.arc([c - g, cyy - g, c + g, cyy + g], -60, 240, fill=rgba(col), width=int(3 * SS))
    d.line([(c, cyy - g - 3 * SS), (c, cyy - 2 * SS)], fill=rgba(col), width=int(3 * SS))
    tracked(d, (c, bh * SS - 13 * SS), "ON" if on else "OFF", font(FONT_SEMI, 16 * SS), rgba(LIGHT if on else INK), track=2 * SS)
    return downsample(big, bw, bh)


# ------------------------------------------------------------------------------------------------------------------
# Background
# ------------------------------------------------------------------------------------------------------------------
def bubbly_wordmark(text, w, h, seed_phase=1.6, grow_px=0, blur=6, thresh=0.45, gap=14, wave=34.0, outline=VALUE):
    """The trippy, bubbly wordmark (user, 2026-12-13): heavy letters swollen into round blobs that melt into each
    other a little, then swayed by a slow wave (the plugin's own LFO, drawn into the letters). Pale fill, a dark
    outline, a pale echo ring round the outside and a soft drop under it. Built from Archivo Black in code; no
    bubble font is shipped. RGBA, w x h."""
    k = 4                                            # work at 4x
    f = ImageFont.truetype(FONT_HEAVY, 220)
    probe = ImageDraw.Draw(Image.new("L", (4, 4)))
    l, t, r, b = probe.textbbox((0, 0), text, font=f)
    pad = 120
    m = Image.new("L", (r - l + 2 * pad, b - t + 2 * pad), 0)
    d = ImageDraw.Draw(m)
    x = pad
    for ch in text:                                  # tight letters, so the swollen ones touch and merge
        d.text((x - l, pad - t), ch, font=f, fill=255)
        x += d.textlength(ch, font=f) + gap
    # swell + round: grow, blur, threshold (a metaball melt)
    if grow_px:
        m = m.filter(ImageFilter.MaxFilter(2 * grow_px + 1))
    m = m.filter(ImageFilter.GaussianBlur(blur))
    a = np.asarray(m, np.float32) / 255.0
    a = np.clip((a - thresh) * 6.0 + 0.5, 0.0, 1.0)
    # the sway: letters ride a slow wave and lean with it
    H_, W_ = a.shape
    yy, xx = np.mgrid[0:H_, 0:W_].astype(np.float32)
    dy = wave * np.sin(2 * np.pi * xx / (W_ * 0.62) + seed_phase)
    dx = wave * 0.4 * np.sin(2 * np.pi * yy / (H_ * 1.1) + 2 * np.pi * xx / (W_ * 0.62) + seed_phase)
    sx = np.clip(xx + dx, 0, W_ - 1).astype(np.int32)
    sy = np.clip(yy + dy, 0, H_ - 1).astype(np.int32)
    a = a[sy, sx]
    body = Image.fromarray(np.uint8(a * 255)).filter(ImageFilter.GaussianBlur(1.5))
    body = body.crop(body.getbbox())
    # fit into w x h (at 4x), keeping proportions, room for the echo ring and the drop
    ring, drop = 9 * k, 5 * k
    sc = min((w * k - 2 * ring - drop) / body.width, (h * k - 2 * ring - drop) / body.height)
    body = body.resize((int(body.width * sc), int(body.height * sc)), Image.LANCZOS)
    W2, H2 = w * k, h * k
    ox = (W2 - body.width) // 2 - drop // 2
    oy = (H2 - body.height) // 2 - drop // 2
    base = Image.new("L", (W2, H2), 0)
    base.paste(body, (ox, oy))
    out = Image.new("RGBA", (W2, H2), (0, 0, 0, 0))

    def layer(mask, col):
        lyr = Image.new("RGBA", (W2, H2), rgba(col))
        lyr.putalpha(mask)
        out.alpha_composite(lyr)

    grow = lambda msk, n: msk.filter(ImageFilter.MaxFilter(n * 2 + 1)) if n > 0 else msk
    echo = grow(base, 9 * k // 2)                                    # the pale echo ring (60s poster inline)
    layer(ImageChops_sub(echo, grow(base, 6 * k // 2)), LIGHT)
    shadow = Image.new("L", (W2, H2), 0)
    shadow.paste(grow(base, 9 * k // 2), (drop, drop))
    layer(shadow.filter(ImageFilter.GaussianBlur(2 * k)), BLOB)      # soft drop
    layer(grow(base, 5 * k // 2), outline)                           # dark outline
    layer(base, LIGHT)                                               # pale body
    # a highlight along the top of each blob: the body, shifted down, cut away from itself
    hl = Image.new("L", (W2, H2), 0)
    hl.paste(base, (0, 0))
    lower = Image.new("L", (W2, H2), 0)
    lower.paste(base, (k * 2, k * 4))
    hi = ImageChops_sub(base.filter(ImageFilter.MinFilter(2 * k + 1)), lower).filter(ImageFilter.GaussianBlur(k))
    layer(hi.point(lambda v: v * 150 // 255), (255, 255, 255))
    return out.resize((w, h), Image.LANCZOS)


def ImageChops_sub(a, b):
    from PIL import ImageChops
    return ImageChops.subtract(a, b)


def draw_sway_tab():
    im = Image.new("RGB", (W, HT), BG)
    d = ImageDraw.Draw(im, "RGBA")
    # top boxes
    d.rounded_rectangle(WORD_BOX, radius=6, fill=rgba(BOX))
    d.rounded_rectangle(SHAPE_BOX, radius=6, fill=rgba(BOX))
    d.rounded_rectangle(MARK_BOX, radius=6, fill=rgba(BOX))
    ww = WORD_BOX[2] - 110 - WORD_BOX[0] - 8
    wm = bubbly_wordmark("Swayz", ww, WORD_BOX[3] - WORD_BOX[1] - 4)
    comp(im, wm, (WORD_BOX[0] + 4, WORD_BOX[1] + 2))
    tracked(d, ((SHAPE_BOX[0] + SHAPE_BOX[2]) / 2, SHAPE_BOX[3] - 17), "SHAPE", font(FONT_SEMI, 16), rgba(INK), track=3)
    mw = 132
    mh = mw / gc_mark.ASPECT
    gc_mark.stamp(im, (MARK_BOX[0] + MARK_BOX[2]) / 2 - mw / 2, (MARK_BOX[1] + MARK_BOX[3]) / 2 - mh / 2, mw, LIGHT)

    # the panel, the two rings, their titles and captions
    d.rounded_rectangle(PANEL_BOX, radius=8, fill=rgba(PANEL))
    for cx, title in ((CX_L, "LEFT"), (CX_R, "RIGHT")):
        d.ellipse([cx - RING, CY - RING, cx + RING, CY + RING], outline=rgba(LINE), width=2)
        tracked(d, (cx, CY - RING + 26), title, font(FONT_MED, 19), rgba(INK), track=3)
        tracked(d, (cx, CY + RING - 24), "DEPTH", font(FONT_MED, 15), rgba(INK), track=3)
    # the link and its lines to the rings (like a chain between them)
    for cx, sgn in ((CX_L, 1), (CX_R, -1)):
        a = math.radians(-58 if sgn > 0 else -122)
        px, py = cx + RING * math.cos(a), CY + RING * math.sin(a)
        d.line([(640 - sgn * 36, LINK_Y), (px, py)], fill=rgba(LINE), width=2)
    tracked(d, (640, LINK_Y + 36), "LINK", font(FONT_SEMI, 15), rgba(INK), track=3)
    # slider captions
    capf = font(FONT_SEMI, 16)
    for p, (x0, x1) in SLIDERS.items():
        cap = {"Feedback": "FEEDBACK", "Output": "OUT", "Mix": "DRY / WET"}[p]
        tracked(d, (x0 + (20 if p != "Output" else 10), CAP_Y), cap, capf, rgba(INK), track=2.5, anchor="lm")
    return im


# ------------------------------------------------------------------------------------------------------------------
# Layout table: every live control on the SWAY tab, shared by TUI.json and the previews
# ------------------------------------------------------------------------------------------------------------------
def sway_widgets():
    wg = []
    # Mode: the three stacked words beside the wordmark
    mx, my, mwid, mh = WORD_BOX[2] - 110, WORD_BOX[1], 104, (WORD_BOX[3] - WORD_BOX[1]) // 3
    for k, t in enumerate(("PHASER", "FLANGER", "CHORUS")):
        wg.append(dict(kind="button", param="Mode", idx=k, n=3, x=mx, y=my + k * mh, w=mwid, h=mh, img="mode_%d" % k,
                       make=lambda on, t=t, w=mwid, h=mh: word_button(t, on, w, h)))
    # the two circles: Rate band (top), Depth blob, Depth band (bottom)
    for side, cx in (("L", CX_L), ("R", CX_R)):
        rate, depth = "Rate " + side, "Depth " + side
        bx = cx - RING - 10
        sx = 0 if side == "L" else BAND_W
        wg.append(dict(kind="cell", param=rate, x=bx, y=CY - RING - 10, w=2 * BAND_W, h=BAND_H, strip="arc_rate_%s.png" % side,
                       frames=ARC_FRAMES, sbox=(sx, 0, BAND_W, BAND_H), value=(2 * BAND_W // 2 - 60, BAND_H - 30, 120, 24)))
        wg.append(dict(kind="cell", param=depth, x=cx - BLOB_S // 2, y=CY - BLOB_S // 2, w=BLOB_S, h=BLOB_S,
                       strip="blob_%s.png" % side, frames=BLOB_FRAMES, sbox=(0, 0, BLOB_S, BLOB_S), value=None))
        wg.append(dict(kind="cell", param=depth, x=bx, y=CY + BAND_IN, w=2 * BAND_W, h=BAND_H, strip="arc_depth_%s.png" % side,
                       frames=ARC_FRAMES, sbox=(sx, 0, BAND_W, BAND_H), value=(2 * BAND_W // 2 - 60, 4, 120, 24), name=depth + " ring"))
    # Link
    wg.append(dict(kind="toggle", param="Link", x=640 - 36, y=LINK_Y - 20, w=72, h=40, img="link",
                   make=lambda on: link_button(on)))
    # Shape: three wave buttons
    sw, sh = 50, 44
    sx0 = (SHAPE_BOX[0] + SHAPE_BOX[2]) // 2 - sw * 3 // 2
    for k in range(3):
        wg.append(dict(kind="button", param="Shape", idx=k, n=3, x=sx0 + k * sw, y=SHAPE_BOX[1] + 10, w=sw, h=sh,
                       img="shape_%d" % k, make=lambda on, k=k: shape_button(k, on, sw, sh)))
    # Engage
    ex, ey, ew, eh = ENGAGE_BOX
    wg.append(dict(kind="toggle", param="Engage", x=ex, y=ey, w=ew, h=eh, img="engage",
                   make=lambda on: engage_button(on)))
    # sliders: caption (printed) and value on one line, the strip under them
    for p, (x0, x1) in SLIDERS.items():
        w = x1 - x0
        top = CAP_Y - 12
        wg.append(dict(kind="cell", param=p, x=x0, y=top, w=w, h=SLD_Y + SLD_H // 2 - top, strip="slider_%s.png" % p.lower(),
                       frames=SLIDER_FRAMES, sbox=(0, SLD_Y - SLD_H // 2 - top, w, SLD_H), drag="Horizontal",
                       value=(w - 96, 0, 86, 24), just="right", bipolar=(p == "Output")))
    return wg


# Q-Link columns (top to bottom) and the printed things each frame must also enclose (lettering stays clear of frames)
COLUMNS = [["Mode", "Rate L", "Depth L", "Feedback"],
           ["Shape", "Link", "Output"],
           ["Engage", "Rate R", "Depth R", "Mix"]]
COLUMN_ART = [[WORD_BOX], [SHAPE_BOX], [MARK_BOX]]
QPAD = 8


def widget_box(wd):
    return (wd["x"], wd["y"], wd["x"] + wd["w"], wd["y"] + wd["h"])


def column_qrects(widgets):
    rects = []
    for col, art in zip(COLUMNS, COLUMN_ART):
        boxes = [widget_box(wd) for wd in widgets if wd["param"] in col] + list(art)
        x0 = min(b[0] for b in boxes) - QPAD
        y0 = min(b[1] for b in boxes) - QPAD
        x1 = max(b[2] for b in boxes) + QPAD
        y1 = max(b[3] for b in boxes) + QPAD
        rects.append("%d %d %d %d" % (x0, y0, x1 - x0, y1 - y0))
    return rects


# ------------------------------------------------------------------------------------------------------------------
# TUI
# ------------------------------------------------------------------------------------------------------------------
FONT_NAME = "Titillium Web"


def label(kind, colour, height, just="horizontallyCentred verticallyCentred", style="SemiBold", handle="Data"):
    return Obj([("version", 1),
                ("textStyle", obj(("version", 1),
                                  ("font", obj(("version", 1), ("name", FONT_NAME), ("style", style), ("height", float(height)))),
                                  ("colour", colour), ("justification", just), ("case", "Original"))),
                ("type", kind), ("handleName", handle)])


def focus_child(w, h, accent=VALUE):
    return entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "18ffffff"), ("outlineColour", argb(accent)),
                                       ("backgroundInset", 2.0), ("outlineThickness", 1.0)),
                 "0 0 %d %d" % (w, h), "No", "Show", "WhenFocussed")


def cell_def(wd):
    """(name, definition) of a control cell: a film-strip Knob (dragged up / down, or sideways for sliders) and its
    value readout. Touching it selects its Q-Link bank; a double tap opens the KnobOverlay."""
    w, h = wd["w"], wd["h"]
    overlay = "knob overlay bipolar" if wd.get("bipolar") else "knob overlay"
    sx, sy, sw, sh = wd["sbox"]
    children = [focus_child(w, h),
                entry("knob", "Knob", knob_filmstrip_data(wd["strip"], wd["frames"], drag=wd.get("drag")),
                      "%d %d %d %d" % (sx, sy, sw, sh), "No", "Show", "Always")]
    if wd.get("value"):
        vx, vy, vw, vh = wd["value"]
        just = "right verticallyCentred" if wd.get("just") == "right" else "horizontallyCentred verticallyCentred"
        children.append(entry("value", "Label", label("Value", argb(VALUE), 19.0, just=just),
                              "%d %d %d %d" % (vx, vy, vw, vh), "No", "Show", "Always"))
    acts = [action("Mouse Down", "Q-Link", "Data", ""), action("Double Click", "Show Overlay", "Data", overlay),
            action("Enter Pressed", "Show Overlay", "Data", overlay)]
    name = "cell_%s_%dx%d%s" % (wd["strip"].split(".")[0], w, h, "_v" if wd.get("value") else "")
    return name, component_definition(acts, children, "00000000")


def build_tui(widgets):
    defs = {}
    ch = []
    for wd in widgets:
        p, k = wd["param"], wd["kind"]
        remap = [("Data", H(p))]
        bounds = "%d %d %d %d" % (wd["x"], wd["y"], wd["w"], wd["h"])
        if k == "cell":
            name, cd = cell_def(wd)
            defs[name] = cd
            ch.append(entry(wd.get("name", p + " " + wd["strip"].split(".")[0]), name,
                            obj(("version", 1), ("handleName", "Data")), bounds, "Yes", "Hide", "Always", remap=remap))
        elif k == "button":
            ch.append(entry("%s %d" % (p, wd["idx"]), "Button", button_data(wd["img"] + "_on.png", wd["img"] + "_off.png", wd["idx"], wd["n"]),
                            bounds, "No", "Hide", "Always", remap=remap))
        elif k == "toggle":
            ch.append(entry(p, "Button", button_data(wd["img"] + "_on.png", wd["img"] + "_off.png", 1, 1),
                            bounds, "No", "Hide", "Always", remap=remap))
    bgc = "ff2a3442"
    defs_list = list(defs.items())
    bdefs, bchildren, brects = bent_board.tui_page(bent_spec.SPEC, H)
    defs_list.extend(bdefs.items())
    defs_list.append(("knob overlay", overlay_component("KnobOverlay", knob_overlay_data(False), bgc)))
    defs_list.append(("knob overlay bipolar", overlay_component("KnobOverlay", knob_overlay_data(True), bgc)))
    tabs = [obj(("version", 1), ("tabName", "SWAY"), ("fnKeyIndex", 0), ("fnKeySubIndex", 0),
                ("componentDefinition", component_definition([], ch, bgc, bg_image="bg_sway.png")),
                ("qlinkBoundsData", column_qrects(widgets))),
            obj(("version", 1), ("tabName", "BENT"), ("fnKeyIndex", 1), ("fnKeySubIndex", 0),
                ("componentDefinition", component_definition([], bchildren, bgc, bg_image="bg_bent.png")),
                ("qlinkBoundsData", brects))]
    replacements = [obj(("key", H(n)), ("value", list(c))) for n, c in CHOICES.items()]
    replacements += [obj(("key", H(n)), ("value", ["Off", "On"])) for n in BOOLS]
    page = obj(("version", 1),
               ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                            ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs_list]))),
               ("replacementStrings", replacements),
               ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("tabs", tabs))
    return obj(("pageData", page))


def qmap_cols(cols):
    """Columns, top to bottom: column c = Q-Links 13+c, 9+c, 5+c, 1+c."""
    m = {}
    for c, params in enumerate(cols):
        for r, p in enumerate(params):
            m[13 + c - 4 * r] = P[p]
    return Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17))


def qmap_rows(rows):
    m = {}
    for r, params in enumerate(rows):
        for c, p in enumerate(params):
            m[13 + c - 4 * r] = P[p]
    return Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17))


# Program Mode (no screen): the three SWAY columns, then the main bends in the fourth
PROGRAM_COLUMNS = COLUMNS + [["Starve", "Drunk", "Jet Lock", "Bend"]]


def build_qlinks():
    entries = [obj(("Tab", 1), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap_cols(COLUMNS))),
               obj(("Tab", 2), ("SubTab", 1), ("Bank Direction", "RowTopDown"),
                   ("Q-Links", qmap_rows(bent_board.qlink_rows(bent_spec.SPEC))))]
    return obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("Screen Mode Q-Links", obj(("version", 4), ("map", entries))),
               ("Program Mode Q-Links", qmap_cols(PROGRAM_COLUMNS)))


# ------------------------------------------------------------------------------------------------------------------
# Previews (the "Swayz" program: the plugin's defaults)
# ------------------------------------------------------------------------------------------------------------------
DEMO = {"Output": 0.0, "Mode": 1, "Rate L": 0.20, "Depth L": 70, "Rate R": 0.27, "Depth R": 70, "Link": 0,
        "Feedback": 45, "Mix": 50, "Engage": 1, "Shape": 0}
DEMO_TEXT = {"Output": "0.0 dB", "Rate L": "0.20 Hz", "Depth L": "70 %", "Rate R": "0.27 Hz", "Depth R": "70 %",
             "Feedback": "45 %", "Mix": "50 %"}


def frame(img, k, frames):
    hh = img.height // frames
    return img.crop((0, k * hh, img.width, (k + 1) * hh))


def render_preview(bg, widgets, assets, qrects=()):
    im = bg.copy()
    d = ImageDraw.Draw(im, "RGBA")
    vf = font(FONT_SEMI, 18)
    for wd in widgets:
        p, k = wd["param"], wd["kind"]
        if k == "cell":
            n = wd["frames"]
            fi = int(round(norm_value(p, DEMO.get(p, 0)) * (n - 1)))
            sx, sy, sw, sh = wd["sbox"]
            comp(im, frame(assets[wd["strip"]], fi, n), (wd["x"] + sx, wd["y"] + sy))
            if wd.get("value"):
                vx, vy, vw, vh = wd["value"]
                if wd.get("just") == "right":
                    tracked(d, (wd["x"] + vx + vw, wd["y"] + vy + vh / 2), DEMO_TEXT.get(p, ""), vf, rgba(VALUE), track=0.5, anchor="rm")
                else:
                    tracked(d, (wd["x"] + vx + vw / 2, wd["y"] + vy + vh / 2), DEMO_TEXT.get(p, ""), vf, rgba(VALUE), track=0.5)
        elif k == "button":
            on = int(round(DEMO.get(p, 0))) == wd["idx"]
            comp(im, assets[wd["img"] + ("_on.png" if on else "_off.png")], (wd["x"], wd["y"]))
        elif k == "toggle":
            comp(im, assets[wd["img"] + ("_on.png" if DEMO.get(p, 0) else "_off.png")], (wd["x"], wd["y"]))
    for q in qrects:
        x, y, w, h = map(int, q.split())
        d.rounded_rectangle([x, y, x + w, y + h], radius=12, outline=(255, 162, 26, 255), width=3)
    return im


# ------------------------------------------------------------------------------------------------------------------
def check_params(params_json):
    with open(params_json, encoding="utf-8") as f:
        params = json.load(f)["params"]
    names = [p["name"] for p in params]
    if names != PARAMS:
        for i, (a, b) in enumerate(zip(names, PARAMS)):
            if a != b:
                sys.exit('make_skin: parameter %d is "%s", the skin expects "%s"' % (i, a, b))
        sys.exit("make_skin: the plugin has %d parameters, the skin expects %d" % (len(names), len(PARAMS)))
    for p in params:
        if p["name"] in CHOICES and p.get("choices") and p["choices"] != CHOICES[p["name"]]:
            sys.exit("make_skin: choices of %s differ: %s" % (p["name"], p["choices"]))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("params")
    ap.add_argument("out")
    ap.add_argument("--preview")
    ap.add_argument("--marker-font", default="sedgwick", help="sedgwick (ships) or a path to a font for mock-ups only")
    a = ap.parse_args()
    if a.marker_font != "sedgwick":
        bent_board.set_marker_font("slopdogz", a.marker_font)
    check_params(a.params)
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    assets = {}

    def save(name, im):
        assets[name] = im
        im.save(os.path.join(a.out, name), optimize=True)

    for side in ("L", "R"):
        save("arc_rate_%s.png" % side, band_strip(side, "top"))
        save("arc_depth_%s.png" % side, band_strip(side, "bottom"))
    save("blob_L.png", blob_strip(6, 0.4))
    save("blob_R.png", blob_strip(3, 1.9))
    for p, (x0, x1) in SLIDERS.items():
        save("slider_%s.png" % p.lower(), slider_strip(x1 - x0, bipolar=(p == "Output")))
    widgets = sway_widgets()
    for wd in widgets:
        if wd["kind"] in ("button", "toggle") and (wd["img"] + "_on.png") not in assets:
            save(wd["img"] + "_on.png", wd["make"](True))
            save(wd["img"] + "_off.png", wd["make"](False))

    bg = draw_sway_tab()
    bg.save(os.path.join(a.out, "bg_sway.png"), optimize=True)

    # BENT page: the circuit-bent board
    bg_bent = bent_board.render_page(bent_spec.SPEC)
    bg_bent.save(os.path.join(a.out, "bg_bent.png"), optimize=True)
    for n, im in bent_board.make_assets(bent_spec.SPEC).items():
        save(n, im)

    with open(os.path.join(a.out, "TUI.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(build_tui(widgets)) + "\n")
    with open(os.path.join(a.out, "Q-Links.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(build_qlinks()) + "\n")

    if a.preview:
        os.makedirs(a.preview, exist_ok=True)
        for old in os.listdir(a.preview):
            if old.endswith(".png"):
                os.remove(os.path.join(a.preview, old))
        render_preview(bg, widgets, assets).convert("RGB").save(os.path.join(a.preview, "Swayz - SWAY.png"))
        render_preview(bg, widgets, assets, column_qrects(widgets)).convert("RGB").save(
            os.path.join(a.preview, "Swayz - SWAY (Q-Link columns).png"))
        bent_board.page_with_widgets(bg_bent, bent_spec.SPEC, assets, bent_spec.DEMO).convert("RGB").save(
            os.path.join(a.preview, "Swayz - BENT.png"))
    total = sum(os.path.getsize(os.path.join(a.out, n)) for n in os.listdir(a.out))
    print("make_skin: %d files, %.1f KB" % (len(os.listdir(a.out)), total / 1024))


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""bent_board.py - the GreasyCratez "BENT" page: the board inside the pedal, after a circuit bender got to it.

One look for the whole family (Rodent Drive's GUTS page started it):

  THE BOARD   a solder mask in the plugin's own colour over a copper pour, clearance moats around every trace, gold
              (ENIG) traces from every control into the parts, via stitching, white silkscreen, and a mascot hidden
              tone-on-tone in the copper pour (Rodent: a rat; MoodRing: a ring; Old Habits: an elephant; Nth Gen: a
              cassette; The Lost Hertz: a bitten heart; DualBank: a tank).
  THE BEND    what the bender added: bodge wires, alligator-clip leads, hot glue, kapton, masking tape, body-contact
              screws, a toggle hot-glued to the board, the WARRANTY VOID IF BENT sticker, a red "bent" tag and
              thin-marker notes by every control.
  THE PANELS  four dark panels on top (knobs) and four at the bottom (knobs, a segmented switch, the BEND toggle),
              so each row is one Q-Link bank of four.

The same file is copied into every plugin's tools/ folder (keep the copies identical). Each plugin's make_skin.py
passes a spec (controls, parts, wires, notes) to render_page(), which returns the background and the widget layout.

Fonts: marker notes use Sedgwick Ave (SIL Open Font License 1.1, tools/fonts/). set_marker_font("slopdogz", path)
switches them to Slopdogz for mock-ups only: the personal-use build of that font is not licensed for anything you
distribute, and it draws its digits as a "PERSONAL USE ONLY" box, so digits fall back to Sedgwick Ave.
"""

import math
import os

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

import gc_mark

HERE = os.path.dirname(os.path.abspath(__file__))
FONTS = os.path.join(HERE, "fonts")
SYS_FONTS = r"C:\Windows\Fonts"

W, H = 1280, 628
K = 2                                     # drawn at 2x, scaled down at the end
SLOT_X = [23, 343, 663, 983]
SLOT_W, SLOT_H = 278, 112
TOP_Y, BOT_Y = 26, 490
KNOB = 76                                 # knob film strip size on the page

RED = (226, 38, 43)
GOLD = (206, 164, 84)
GOLD_HI = (246, 218, 148)
GOLD_LO = (138, 100, 46)
SILK = (232, 238, 230)
TAPE = (226, 211, 172)
INK = (26, 24, 30)
PAINT = (240, 242, 236)
PAINT_RED = (232, 44, 50)
NAME_COL = (176, 182, 178)
VALUE_COL = (245, 245, 242)

# solder masks: substrate (moats), pour, trace under mask, trace highlight, mascot hatch, panel, panel outline,
# dim silkscreen
MASKS = {
    "green":  dict(sub=(10, 40, 26), pour=(22, 70, 45), hi=(30, 86, 55), hi2=(44, 112, 72), hatch=(40, 108, 68),
                   panel=(8, 22, 15), line=(200, 214, 204), dim=(176, 200, 184), edge=(6, 26, 16), bevel=(40, 96, 64)),
    "purple": dict(sub=(30, 14, 40), pour=(64, 30, 84), hi=(80, 40, 104), hi2=(108, 62, 136), hatch=(104, 58, 132),
                   panel=(20, 9, 26), line=(214, 196, 222), dim=(200, 180, 214), edge=(20, 8, 28), bevel=(96, 56, 120)),
    "navy":   dict(sub=(10, 18, 44), pour=(22, 40, 92), hi=(30, 52, 114), hi2=(48, 76, 146), hatch=(46, 72, 142),
                   panel=(7, 12, 30), line=(196, 206, 232), dim=(176, 190, 226), edge=(6, 10, 28), bevel=(44, 66, 128)),
    "black":  dict(sub=(6, 6, 8), pour=(26, 27, 30), hi=(36, 37, 41), hi2=(56, 58, 63), hatch=(52, 54, 60),
                   panel=(10, 10, 12), line=(200, 200, 204), dim=(170, 172, 178), edge=(0, 0, 0), bevel=(60, 62, 68)),
    "maroon": dict(sub=(40, 6, 22), pour=(94, 18, 54), hi=(114, 26, 66), hi2=(146, 44, 90), hatch=(140, 40, 86),
                   panel=(26, 4, 14), line=(236, 200, 216), dim=(230, 186, 206), edge=(28, 2, 12), bevel=(128, 40, 80)),
    "red":    dict(sub=(44, 8, 8), pour=(118, 22, 22), hi=(140, 30, 30), hi2=(174, 52, 48), hatch=(168, 46, 42),
                   panel=(26, 6, 6), line=(236, 206, 200), dim=(232, 192, 186), edge=(30, 4, 4), bevel=(150, 44, 40)),
    "blue":   dict(sub=(8, 30, 70), pour=(18, 74, 156), hi=(26, 90, 180), hi2=(50, 122, 210), hatch=(46, 116, 202),
                   panel=(6, 16, 38), line=(210, 224, 246), dim=(186, 206, 238), edge=(4, 14, 34), bevel=(48, 104, 184)),
    "pink":   dict(sub=(52, 8, 30), pour=(150, 30, 84), hi=(172, 40, 100), hi2=(206, 70, 128), hatch=(198, 62, 120),
                   panel=(30, 5, 17), line=(246, 214, 228), dim=(240, 196, 216), edge=(34, 4, 18), bevel=(184, 58, 112)),
}

_marker = {"mode": "sedgwick", "path": None}


def set_marker_font(mode, path=None):
    """'sedgwick' (default, ships) or 'slopdogz' (mock-ups only, see the module notes)."""
    _marker["mode"] = mode
    _marker["path"] = path


# ---- geometry and fonts ---------------------------------------------------------------------------------------
def P(v):
    return v * K


def PW(v):
    return max(1, int(round(v * K)))


def pts(points):
    return [(P(x), P(y)) for x, y in points]


def sys_font(name, size):
    for d in (SYS_FONTS, FONTS):
        p = os.path.join(d, name)
        if os.path.isfile(p):
            return ImageFont.truetype(p, int(size * K))
    return ImageFont.load_default()


def own_font(name, size):
    return ImageFont.truetype(os.path.join(FONTS, name), int(size * K))


def _sedgwick(size, tag=False):
    return own_font("SedgwickAveDisplay-Regular.ttf" if tag else "SedgwickAve-Regular.ttf", size)


def bezier(p0, p1, p2, p3, n=80):
    out = []
    for i in range(n + 1):
        u = i / n
        a, b, c, d = (1 - u) ** 3, 3 * (1 - u) ** 2 * u, 3 * (1 - u) * u * u, u ** 3
        out.append((a * p0[0] + b * p1[0] + c * p2[0] + d * p3[0], a * p0[1] + b * p1[1] + c * p2[1] + d * p3[1]))
    return out


def layer():
    return Image.new("RGBA", (W * K, H * K), (0, 0, 0, 0))


def over(base, top):
    base.alpha_composite(top)


def shadow_of(lyr, blur=3.0, offset=(2, 3), alpha=0.55):
    a = lyr.getchannel("A").point(lambda v: int(v * alpha))
    sh = Image.new("RGBA", lyr.size, (0, 0, 0, 0))
    sh.putalpha(a)
    sh = sh.filter(ImageFilter.GaussianBlur(P(blur)))
    out = layer()
    out.paste(sh, (int(P(offset[0])), int(P(offset[1]))), sh)
    return out


def route(p, q, chamfer=16):
    """A PCB-style trace from p to q: vertical, a 45 degree corner, horizontal."""
    (x0, y0), (x1, y1) = p, q
    dx, dy = x1 - x0, y1 - y0
    if abs(dx) < 1:
        return [p, q]
    c = min(chamfer, abs(dx), abs(dy))
    sx, sy = (1 if dx > 0 else -1), (1 if dy > 0 else -1)
    return [p, (x0, y1 - sy * c), (x0 + sx * c, y1), q]


def route_hv(p, q, chamfer=16):
    """Horizontal first, then vertical."""
    (x0, y0), (x1, y1) = p, q
    dx, dy = x1 - x0, y1 - y0
    if abs(dy) < 1:
        return [p, q]
    c = min(chamfer, abs(dx), abs(dy))
    sx, sy = (1 if dx > 0 else -1), (1 if dy > 0 else -1)
    return [p, (x1 - sx * c, y0), (x1, y0 + sy * c), q]


# ================================================================================================================
# Mascots: silhouettes hidden in the copper pour (page coordinates, s = scale)
# ================================================================================================================
def _ell(d, cx, cy, rx, ry, fill=255):
    d.ellipse([P(cx - rx), P(cy - ry), P(cx + rx), P(cy + ry)], fill=fill)


def mascot_mask(kind, x, y, s=1.0):
    """Returns (mask on the 2x canvas, gold extras: list of (points, width), dots: list of (x, y, r))."""
    m = Image.new("L", (W * K, H * K), 0)
    d = ImageDraw.Draw(m)
    extras, dots = [], []

    def T(px, py):
        return (x + px * s, y + py * s)

    def ell(cx, cy, rx, ry, fill=255):
        (ax, ay) = T(cx, cy)
        _ell(d, ax, ay, rx * s, ry * s, fill)

    def poly(points, fill=255):
        d.polygon(pts([T(*q) for q in points]), fill=fill)

    def rrect(x0, y0, x1, y1, r, fill=255):
        (ax, ay), (bx, by) = T(x0, y0), T(x1, y1)
        d.rounded_rectangle([P(ax), P(ay), P(bx), P(by)], radius=P(r * s), fill=fill)

    if kind == "rat":
        ell(120, 60, 62, 36); ell(152, 62, 42, 38); ell(60, 58, 30, 25)
        poly([(62, 36), (30, 46), (10, 62), (5, 67), (12, 72), (34, 78), (64, 82)])
        ell(76, 30, 13, 16); ell(38, 56, 4.5, 4.5, 0)
        extras.append((bezier(T(186, 70), T(230, 90), T(230, 150), T(190, 150), 40), 3))
    elif kind == "ring":        # a mood ring: band, setting, a big oval stone with a swirl cut out of it
        ell(100, 92, 70, 58); ell(100, 92, 52, 40, 0)                            # band
        rrect(58, 10, 142, 58, 18)                                               # setting
        ell(100, 34, 34, 22, 0); ell(100, 34, 28, 17)                            # stone in its bezel
        for a in range(0, 300, 30):                                              # a swirl in the stone
            r = 4 + a / 300 * 14
            ell(100 + math.cos(math.radians(a)) * r, 34 + math.sin(math.radians(a)) * r * 0.6, 2.2, 2.2, 0)
        for k in range(8):                                                       # claws
            a = math.radians(k * 45)
            ell(100 + math.cos(a) * 40, 34 + math.sin(a) * 26, 4, 4)
    elif kind == "elephant":    # side-on, trunk curled up: it never forgets
        ell(110, 70, 64, 44)                                                     # body
        ell(54, 52, 34, 32)                                                      # head
        poly([(30, 52), (20, 72), (16, 98), (22, 112), (32, 110), (30, 96), (36, 76), (46, 66)])   # trunk
        ell(70, 50, 22, 28, 0); ell(70, 52, 17, 23)                              # ear (cut, then filled smaller)
        for lx in (72, 100, 128, 152):
            rrect(lx - 11, 96, lx + 11, 132, 5)                                  # legs
        ell(44, 44, 3.5, 3.5, 0)                                                 # eye
        extras.append((bezier(T(172, 60), T(190, 64), T(192, 88), T(182, 98), 20), 2.4))   # tail
        extras.append(([T(26, 76), T(8, 84)], 2.0))                              # tusk
    elif kind == "cassette":
        rrect(0, 0, 210, 132, 10)
        rrect(14, 12, 196, 64, 6, 0); rrect(20, 18, 190, 58, 4)                  # label area
        rrect(44, 66, 166, 104, 8, 0)                                            # window
        for cx in (74, 136):
            ell(cx, 85, 15, 15); ell(cx, 85, 7, 7, 0)                            # reels
        poly([(40, 132), (52, 112), (158, 112), (170, 132)], 0)                  # bottom ramp
        for hx in (70, 105, 140):
            ell(hx, 123, 4, 4)
        extras.append(([T(84, 85), T(126, 85)], 1.6))                            # tape across the window
    elif kind == "heart":       # a heart with bites (lost packets) taken out of it
        ell(62, 46, 46, 42); ell(138, 46, 46, 42)
        poly([(18, 62), (100, 150), (182, 62), (100, 40)])
        for bx, by, bs in ((150, 18, 16), (166, 34, 16), (182, 18, 16), (120, 100, 12), (132, 112, 12), (40, 70, 10)):
            (ax, ay) = T(bx, by)
            d.rectangle([P(ax - bs * s / 2), P(ay - bs * s / 2), P(ax + bs * s / 2), P(ay + bs * s / 2)], fill=0)
        for k in range(5):
            dots.append((T(196 + k * 14, 8 - k * 9)[0], T(196 + k * 14, 8 - k * 9)[1], 3.2 - k * 0.4))
    elif kind == "tank":
        rrect(10, 72, 220, 112, 20)                                              # tracks
        for wx in range(30, 210, 26):
            ell(wx, 92, 9, 9, 0); ell(wx, 92, 4, 4)
        poly([(20, 72), (36, 50), (196, 50), (214, 72)])                         # hull
        rrect(70, 22, 158, 54, 14)                                               # turret
        rrect(150, 30, 238, 40, 3)                                               # barrel
        rrect(232, 26, 246, 44, 3)                                               # muzzle
        ell(96, 18, 10, 6)                                                       # hatch
    elif kind == "octopus":     # eight arms, eight filters (QuadBank)
        ell(120, 46, 46, 40)                                                     # mantle
        ell(120, 82, 40, 18)                                                     # under the eyes
        ell(102, 58, 8, 9, 0); ell(138, 58, 8, 9, 0)                             # eyes
        ell(104, 60, 3.5, 4); ell(140, 60, 3.5, 4)                               # pupils
        for k in range(8):
            sx = 86 + k * 9.7
            dx = (k - 3.5) * 22.0
            curl = 1 if k % 2 else -1
            path = bezier(T(sx, 86), T(sx + dx * 0.35, 118), T(sx + dx * 0.95, 150), T(sx + dx * 1.1 + curl * 16, 128), 40)
            for i, (px_, py_) in enumerate(path):
                r = (7.5 - 5.0 * i / 40.0) * s
                _ell(d, px_, py_, r, r)
            for i in (14, 24, 32):
                px_, py_ = path[i]
                dots.append((px_, py_ + 1.5 * s, 1.6 * s))
        extras.append((bezier(T(84, 30), T(96, 8), T(144, 8), T(156, 30), 24), 2.2))   # a gold rim on the mantle
    elif kind == "cloud":       # a rain cloud with a frown: down bad (DownBad)
        ell(70, 64, 46, 36); ell(118, 46, 50, 44); ell(166, 66, 42, 32)          # puffs
        rrect(36, 62, 204, 100, 30)                                              # flat base
        ell(96, 62, 6, 7, 0); ell(140, 62, 6, 7, 0)                              # eyes
        for k in range(10):                                                      # the frown
            a = math.radians(200 + k * 14)
            ell(118 + math.cos(a) * 20, 98 + math.sin(a) * 12, 3, 3, 0)
        for k, (rx, ry) in enumerate(((60, 116), (96, 128), (132, 118), (168, 130), (114, 152), (78, 150), (150, 154))):
            poly([(rx, ry - 12), (rx - 6, ry + 2), (rx + 6, ry + 2)])            # rain drops
            ell(rx, ry + 3, 6.2, 6.2)
        extras.append(([T(186, 110), T(176, 132), T(190, 132), T(178, 156)], 2.4))   # a little lightning bolt
    return m, extras, dots


# ================================================================================================================
# The board: copper is collected first so the pour can be cut around it (moats), then drawn
# ================================================================================================================
class Board:
    def __init__(self):
        self.features = []

    def trace(self, points, w=4, exposed=False):
        self.features.append(("trace", (points, w), exposed))

    def pad(self, x, y, r, exposed=True):
        self.features.append(("pad", (x, y, r), exposed))

    def via(self, x, y, r=3.4):
        self.features.append(("via", (x, y, r), True))


def draw_trace(d, points, w, fill):
    d.line(pts(points), fill=fill, width=PW(w), joint="curve")
    for x, y in (points[0], points[-1]):
        d.ellipse([P(x - w / 2), P(y - w / 2), P(x + w / 2), P(y + w / 2)], fill=fill)


def render_board(mask, bd, mascot, seed=5):
    pal = MASKS[mask]
    img = Image.new("RGBA", (W * K, H * K), pal["sub"] + (255,))
    rng = np.random.default_rng(seed)

    mm, extras, dots = mascot_mask(*mascot) if mascot else (Image.new("L", (W * K, H * K), 0), [], [])
    for e, w in extras:
        bd.trace(e, w, True)
    for x, y, r in dots:
        bd.via(x, y, r)

    pour = Image.new("L", img.size, 0)
    dp = ImageDraw.Draw(pour)
    dp.rounded_rectangle([P(16), P(16), P(W - 16), P(H - 16)], radius=P(14), fill=255)
    clear = 5
    for kind, data, _exp in bd.features:
        if kind == "trace":
            points, w = data
            draw_trace(dp, points, w + 2 * clear, 0)
        elif kind == "pad":
            x, y, r = data
            dp.ellipse([P(x - r - clear), P(y - r - clear), P(x + r + clear), P(y + r + clear)], fill=0)
        else:
            x, y, r = data
            dp.ellipse([P(x - r - 3), P(y - r - 3), P(x + r + 3), P(y + r + 3)], fill=0)
    ring = mm.filter(ImageFilter.MaxFilter(P(5) * 2 + 1))
    pour = Image.fromarray(np.where(np.asarray(ring) > 0, 0, np.asarray(pour)).astype(np.uint8))
    hatch = Image.new("L", img.size, 0)
    dh = ImageDraw.Draw(hatch)
    for k in range(-H * K, W * K, P(9)):
        dh.line([k, 0, k + H * K, H * K], fill=255, width=PW(3))
    hatch = Image.fromarray((np.asarray(hatch, np.uint16) * np.asarray(mm, np.uint16) // 255).astype(np.uint8))
    img.paste(pal["pour"] + (255,), (0, 0), pour)
    img.paste(pal["hatch"] + (255,), (0, 0), hatch)

    # mask texture: fine noise, a soft gloss from the top left, a vignette
    n = rng.normal(0, 1, (H * K, W * K)).astype(np.float32)
    a = np.asarray(img, np.float32)
    yy, xx = np.mgrid[0:H * K, 0:W * K].astype(np.float32)
    gloss = np.exp(-(((xx - W * K * 0.22) / (W * K * 0.55)) ** 2 + ((yy - H * K * 0.05) / (H * K * 0.7)) ** 2)) * 10
    vign = (1.0 - 0.22 * (((xx / (W * K) - 0.5) * 1.6) ** 2 + ((yy / (H * K) - 0.5) * 1.6) ** 2))
    for c in range(3):
        a[..., c] = (a[..., c] + n * 2.2 + gloss) * vign
    img = Image.fromarray(np.uint8(np.clip(a, 0, 255)), "RGBA")
    d = ImageDraw.Draw(img)

    for kind, data, exposed in bd.features:
        if kind == "trace":
            points, w = data
            if exposed:
                draw_trace(d, points, w + 1.2, GOLD_LO)
                draw_trace(d, points, w, GOLD)
                draw_trace(d, [(x - 0.8, y - 0.8) for x, y in points], max(1.2, w * 0.28), GOLD_HI)
            else:
                draw_trace(d, points, w, pal["hi"])
                draw_trace(d, [(x - 0.5, y - 0.5) for x, y in points], max(1.0, w * 0.3), pal["hi2"])
        elif kind == "pad":
            x, y, r = data
            d.ellipse([P(x - r), P(y - r), P(x + r), P(y + r)], fill=GOLD, outline=GOLD_LO, width=PW(1))
            d.arc([P(x - r + 2), P(y - r + 2), P(x + r - 2), P(y + r - 2)], 200, 290, fill=GOLD_HI, width=PW(1.5))
            d.ellipse([P(x - r * 0.38), P(y - r * 0.38), P(x + r * 0.38), P(y + r * 0.38)], fill=(30, 26, 20))
        else:
            x, y, r = data
            d.ellipse([P(x - r), P(y - r), P(x + r), P(y + r)], fill=GOLD, outline=GOLD_LO, width=1)
            d.ellipse([P(x - r * 0.45), P(y - r * 0.45), P(x + r * 0.45), P(y + r * 0.45)], fill=(14, 18, 14))
    # the mascot: a gold outline around its hatched silhouette
    edge = np.asarray(mm.filter(ImageFilter.MaxFilter(5)), np.int16) - np.asarray(mm, np.int16)
    edge_img = Image.fromarray(np.clip(edge, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.1))
    img.paste(GOLD + (255,), (0, 0), edge_img.point(lambda v: min(255, int(v * 1.6))))

    d.rounded_rectangle([P(4), P(4), P(W - 4), P(H - 4)], radius=P(18), outline=pal["edge"], width=PW(3))
    d.rounded_rectangle([P(7), P(7), P(W - 7), P(H - 7)], radius=P(16), outline=pal["bevel"], width=PW(1))
    return img


# ================================================================================================================
# Parts (top view)
# ================================================================================================================
def silk_rect(d, box, r=4, w=1.4, col=SILK):
    d.rounded_rectangle([P(box[0]), P(box[1]), P(box[2]), P(box[3])], radius=P(r), outline=col, width=PW(w))


def silk_text(d, xy, text, size=15, fill=SILK, bold=False, anchor="la"):
    d.text((P(xy[0]), P(xy[1])), text, font=sys_font("consolab.ttf" if bold else "consola.ttf", size), fill=fill,
           anchor=anchor)


def leads(d, a, b, w=2.4):
    d.line(pts([a, b]), fill=(196, 196, 192), width=PW(w))
    d.line(pts([(a[0], a[1] - 0.7), (b[0], b[1] - 0.7)]), fill=(240, 240, 236), width=max(1, int(P(w * 0.3))))


def solder_joint(d, x, y, r=5.5):
    d.ellipse([P(x - r), P(y - r), P(x + r), P(y + r)], fill=(176, 178, 176), outline=(110, 112, 110), width=PW(1))
    d.ellipse([P(x - r * 0.55), P(y - r * 0.7), P(x + r * 0.05), P(y - r * 0.1)], fill=(236, 238, 236))


def axial(d, x0, x1, y, body, bands=(), length=58, height=18, glass=False):
    cx = (x0 + x1) / 2
    leads(d, (x0, y), (x1, y))
    solder_joint(d, x0, y)
    solder_joint(d, x1, y)
    bx0, bx1 = cx - length / 2, cx + length / 2
    d.rounded_rectangle([P(bx0), P(y - height / 2), P(bx1), P(y + height / 2)], radius=P(height / 2), fill=body,
                        outline=tuple(int(c * 0.55) for c in body), width=PW(1))
    for k, col in enumerate(bands):
        bxx = bx0 + 12 + k * 9 if not glass else bx1 - 14
        d.rectangle([P(bxx), P(y - height / 2 + 1), P(bxx + 5), P(y + height / 2 - 1)], fill=col)
    d.rounded_rectangle([P(bx0 + 6), P(y - height / 2 + 3), P(bx1 - 6), P(y - height / 2 + 6)], radius=P(2),
                        fill=tuple(min(255, int(c * 1.35) + 30) for c in body))


def resistor(d, x0, x1, y, bands=((150, 90, 30), (20, 20, 20), (220, 120, 30)), body=(198, 168, 118)):
    axial(d, x0, x1, y, body, bands, length=34, height=14)


def electrolytic(d, x, y, r, label, col=(22, 30, 74)):
    d.ellipse([P(x - r - 4), P(y - r - 4), P(x + r + 4), P(y + r + 4)], outline=SILK, width=PW(1.4))
    d.text((P(x - r - 14), P(y - r - 6)), "+", font=sys_font("consolab.ttf", 16), fill=SILK)
    d.ellipse([P(x - r), P(y - r), P(x + r), P(y + r)], fill=col, outline=(8, 10, 26), width=PW(1))
    d.pieslice([P(x - r), P(y - r), P(x + r), P(y + r)], 20, 80, fill=tuple(min(255, c + 90) for c in col))
    rr = r * 0.66
    d.ellipse([P(x - rr), P(y - rr), P(x + rr), P(y + rr)], fill=(176, 178, 186), outline=(120, 122, 130), width=PW(1))
    for ang in (45, 135):
        a = math.radians(ang)
        dx, dy = math.cos(a) * rr * 0.8, math.sin(a) * rr * 0.8
        d.line(pts([(x - dx, y - dy), (x + dx, y + dy)]), fill=(120, 122, 130), width=PW(1.5))
    d.arc([P(x - rr + 3), P(y - rr + 3), P(x + rr - 3), P(y + rr - 3)], 200, 280, fill=(232, 234, 240), width=PW(2))
    if label:
        silk_text(d, (x - 14, y + r + 8), label, 14)


def film_box(d, x, y, w, h, label, col=(184, 36, 40)):
    d.rounded_rectangle([P(x - w / 2), P(y - h / 2), P(x + w / 2), P(y + h / 2)], radius=P(4), fill=col,
                        outline=tuple(int(c * 0.5) for c in col), width=PW(1))
    d.rounded_rectangle([P(x - w / 2 + 4), P(y - h / 2 + 3), P(x + w / 2 - 4), P(y - h / 2 + 6)], radius=P(2),
                        fill=tuple(min(255, int(c * 1.3) + 30) for c in col))
    f = sys_font("bahnschrift.ttf", 12)
    d.text((P(x), P(y)), label, font=f, fill=(250, 236, 226), anchor="mm")


def ceramic(d, x, y, r, label):
    d.ellipse([P(x - r), P(y - r), P(x + r), P(y + r)], fill=(206, 128, 48), outline=(120, 70, 24), width=PW(1))
    d.arc([P(x - r + 3), P(y - r + 3), P(x + r - 3), P(y + r - 3)], 200, 280, fill=(246, 190, 120), width=PW(2))
    d.text((P(x), P(y)), label, font=sys_font("bahnschrift.ttf", 10), fill=(70, 36, 12), anchor="mm")


def dip(d, cx, cy, pins, w, h, lines=(), socket=True, print_size=None):
    """A DIP package from above, pins/2 legs along each long side, printed lines centred."""
    per = pins // 2
    if socket:
        silk_rect(d, (cx - w / 2 - 10, cy - h / 2 - 20, cx + w / 2 + 10, cy + h / 2 + 20), r=3)
    for k in range(per):
        px = cx - w / 2 + w * (k + 0.5) / per
        lw = min(w * 0.045, 0.32 * w / per)
        for sgn in (-1, 1):
            y0 = cy + sgn * h / 2
            d.rectangle([P(px - lw), P(min(y0, y0 + sgn * 12)), P(px + lw), P(max(y0, y0 + sgn * 12))], fill=(196, 196, 192))
    d.rectangle([P(cx - w / 2), P(cy - h / 2), P(cx + w / 2), P(cy + h / 2)], fill=(26, 26, 28), outline=(64, 64, 68), width=PW(1))
    d.line(pts([(cx - w / 2 + 2, cy - h / 2 + 2), (cx + w / 2 - 2, cy - h / 2 + 2)]), fill=(70, 70, 74), width=PW(1))
    nr = min(h * 0.13, 9)
    d.ellipse([P(cx - w / 2 - nr), P(cy - nr), P(cx - w / 2 + nr), P(cy + nr)], fill=(12, 12, 14))
    d.ellipse([P(cx - w / 2 + nr * 1.4), P(cy + h / 2 - nr * 2.6), P(cx - w / 2 + nr * 2.4), P(cy + h / 2 - nr * 1.6)],
              fill=(60, 60, 64))
    if lines:
        size = print_size or max(9, min(22, h * 0.24))
        f = sys_font("consolab.ttf", size)
        total = len(lines) * size * 1.15
        for k, t in enumerate(lines):
            d.text((P(cx + 3), P(cy - total / 2 + (k + 0.5) * size * 1.15)), t, font=f, fill=(196, 196, 190), anchor="mm")


def crystal(d, x, y, label="16.000", w=58, h=22):
    """HC-49 crystal can."""
    d.rounded_rectangle([P(x - w / 2), P(y - h / 2), P(x + w / 2), P(y + h / 2)], radius=P(h / 2),
                        fill=(186, 188, 192), outline=(96, 98, 104), width=PW(1.2))
    d.rounded_rectangle([P(x - w / 2 + 4), P(y - h / 2 + 4), P(x + w / 2 - 4), P(y + h / 2 - 4)], radius=P(h / 2 - 4),
                        fill=(210, 212, 216), outline=(150, 152, 158), width=PW(1))
    d.line(pts([(x - w / 2 + 10, y - h / 2 + 6), (x + w / 2 - 10, y - h / 2 + 6)]), fill=(244, 246, 248), width=PW(2))
    d.text((P(x), P(y + 1)), label, font=sys_font("consolab.ttf", 11), fill=(70, 72, 78), anchor="mm")


def trimpot(d, x, y, s=26, ang=40):
    """Blue square cermet trimmer with a brass screw slot."""
    d.rounded_rectangle([P(x - s / 2), P(y - s / 2), P(x + s / 2), P(y + s / 2)], radius=P(3),
                        fill=(36, 90, 190), outline=(14, 40, 96), width=PW(1))
    r = s * 0.32
    d.ellipse([P(x - r), P(y - r), P(x + r), P(y + r)], fill=(222, 190, 110), outline=(120, 90, 40), width=PW(1))
    a = math.radians(ang)
    dx, dy = math.cos(a) * r * 0.8, math.sin(a) * r * 0.8
    d.line(pts([(x - dx, y - dy), (x + dx, y + dy)]), fill=(90, 62, 24), width=PW(2))


def ldr(d, x, y, r=13):
    """CdS photocell: the bender's favourite part."""
    d.ellipse([P(x - r), P(y - r), P(x + r), P(y + r)], fill=(232, 200, 120), outline=(130, 100, 50), width=PW(1))
    for k in range(-3, 4):
        yy = y + k * r * 0.24
        d.line(pts([(x - r * 0.7, yy), (x + r * 0.7, yy)]), fill=(150, 40, 30), width=PW(1.6))
    d.ellipse([P(x - r * 0.9), P(y - r * 0.9), P(x + r * 0.2), P(y - r * 0.2)], fill=(255, 255, 255))


def led(d, cx, cy, r=10, col=(222, 30, 38)):
    leads(d, (cx - 4, cy + r - 2), (cx - 4, cy + r + 14), 2)
    leads(d, (cx + 4, cy + r - 2), (cx + 4, cy + r + 10), 2)
    d.ellipse([P(cx - r - 2), P(cy - r - 2), P(cx + r + 2), P(cy + r + 2)], fill=tuple(int(c * 0.65) for c in col))
    d.ellipse([P(cx - r), P(cy - r), P(cx + r), P(cy + r)], fill=col)
    d.ellipse([P(cx - r * 0.55), P(cy - r * 0.6), P(cx - r * 0.05), P(cy - r * 0.15)],
              fill=tuple(min(255, c + 120) for c in col))


def glass_diode(d, cx, cy, body, band, length=34, height=13):
    leads(d, (cx - length / 2 - 12, cy), (cx + length / 2 + 12, cy), 2)
    d.rounded_rectangle([P(cx - length / 2), P(cy - height / 2), P(cx + length / 2), P(cy + height / 2)],
                        radius=P(height / 2), fill=body, outline=tuple(int(c * 0.55) for c in body), width=PW(1))
    d.rectangle([P(cx + length / 2 - 9), P(cy - height / 2 + 1), P(cx + length / 2 - 5), P(cy + height / 2 - 1)], fill=band)


def body_contact(d, x, y, r=12):
    """A brass screw head wired in as a body contact (touch it and you become part of the circuit)."""
    d.ellipse([P(x - r - 3), P(y - r - 3), P(x + r + 3), P(y + r + 3)], fill=(110, 84, 36))
    d.ellipse([P(x - r), P(y - r), P(x + r), P(y + r)], fill=(214, 172, 80), outline=(130, 96, 40), width=PW(1))
    d.ellipse([P(x - r * 0.75), P(y - r * 0.8), P(x + r * 0.1), P(y - r * 0.15)], fill=(250, 226, 160))
    d.line(pts([(x - r * 0.6, y + r * 0.1), (x + r * 0.6, y - r * 0.1)]), fill=(110, 80, 30), width=PW(2.4))


def motor(d, x, y, r=34, label="6V DC"):
    d.ellipse([P(x - r), P(y - r), P(x + r), P(y + r)], fill=(176, 178, 182), outline=(90, 92, 98), width=PW(1.4))
    d.ellipse([P(x - r * 0.7), P(y - r * 0.7), P(x + r * 0.7), P(y + r * 0.7)], fill=(150, 152, 158))
    d.ellipse([P(x - 6), P(y - 6), P(x + 6), P(y + 6)], fill=(90, 92, 96))
    d.ellipse([P(x - 2.5), P(y - 2.5), P(x + 2.5), P(y + 2.5)], fill=(230, 232, 236))
    d.arc([P(x - r + 4), P(y - r + 4), P(x + r - 4), P(y + r - 4)], 200, 290, fill=(240, 242, 246), width=PW(2.5))
    silk_text(d, (x, y + r + 16), label, 13, anchor="mm")


def tape_head(d, x, y, w=70, h=40):
    """A cassette record/play head, chrome with the gap line."""
    d.rounded_rectangle([P(x - w / 2), P(y - h / 2), P(x + w / 2), P(y + h / 2)], radius=P(8),
                        fill=(198, 200, 206), outline=(96, 98, 106), width=PW(1.4))
    d.rounded_rectangle([P(x - w / 2 + 6), P(y - h / 2 + 4), P(x + w / 2 - 6), P(y - h / 2 + 10)], radius=P(3),
                        fill=(240, 242, 246))
    d.line(pts([(x, y - h / 2 + 2), (x, y + h / 2 - 2)]), fill=(40, 42, 48), width=PW(1.2))
    for k in (-1, 1):
        d.rectangle([P(x + k * 14 - 3), P(y + h / 2), P(x + k * 14 + 3), P(y + h / 2 + 10)], fill=(196, 196, 192))


def pot(d, x, y, r=24, label=""):
    """A 16 mm pot from above, its three legs bent toward the board."""
    for k in (-1, 0, 1):
        leads(d, (x + k * 10, y + r - 2), (x + k * 10, y + r + 14), 2.4)
        solder_joint(d, x + k * 10, y + r + 14, 4)
    d.ellipse([P(x - r), P(y - r), P(x + r), P(y + r)], fill=(150, 152, 158), outline=(80, 82, 88), width=PW(1.2))
    d.ellipse([P(x - r * 0.45), P(y - r * 0.45), P(x + r * 0.45), P(y + r * 0.45)], fill=(206, 208, 212))
    d.line(pts([(x - r * 0.3, y), (x + r * 0.3, y)]), fill=(70, 72, 78), width=PW(2))
    if label:
        silk_text(d, (x, y - r - 12), label, 13, anchor="mm")


def battery_9v(d, bx, by, w=200, h=110):
    d.rounded_rectangle([P(bx), P(by), P(bx + w), P(by + h)], radius=P(10), fill=(24, 24, 26), outline=(80, 80, 84), width=PW(2))
    d.rectangle([P(bx), P(by), P(bx + w * 0.3), P(by + h)], fill=RED)
    d.text((P(bx + w * 0.66), P(by + h / 2)), "9V", font=sys_font("ariblk.ttf", 44), fill=(238, 236, 230), anchor="mm")


# ================================================================================================================
# The bend: tape, wires, glue, notes, sticker
# ================================================================================================================
def rotated_paste(dst, src, center, angle):
    r = src.rotate(angle, resample=Image.BICUBIC, expand=True)
    dst.alpha_composite(r, (int(P(center[0]) - r.width / 2), int(P(center[1]) - r.height / 2)))


def tape_piece(w, h, seed, col=TAPE, alpha=238):
    rng = np.random.default_rng(seed)
    t = Image.new("RGBA", (P(w) + 2, P(h) + 2), (0, 0, 0, 0))
    d = ImageDraw.Draw(t)
    left = [(rng.uniform(0, 5), y) for y in np.linspace(0, h, 9)]
    right = [(w - rng.uniform(0, 5), y) for y in np.linspace(h, 0, 9)]
    d.polygon(pts(left + right), fill=col + (alpha,))
    a = np.asarray(t, np.float32)
    n = rng.normal(0, 1, a.shape[:2]).astype(np.float32)
    streak = np.repeat(rng.normal(0, 1, (1, a.shape[1])), a.shape[0], axis=0).astype(np.float32)
    for c in range(3):
        a[..., c] = a[..., c] + n * 5 + streak * 3
    return Image.fromarray(np.uint8(np.clip(a, 0, 255)), "RGBA")


def put_tape(base, cx, cy, w, h, angle, seed, col=TAPE, alpha=238):
    t = tape_piece(w, h, seed, col, alpha)
    sh = Image.new("RGBA", t.size, (0, 0, 0, 0))
    sh.putalpha(t.getchannel("A").point(lambda v: int(v * 0.45)))
    rotated_paste(base, sh.filter(ImageFilter.GaussianBlur(P(2.5))), (cx + 2, cy + 3), angle)
    rotated_paste(base, t, (cx, cy), angle)


def hand_line(d, points, width, col, seed=1, wobble=0.9, n=6):
    rng = np.random.default_rng(seed)
    dense = []
    for (x0, y0), (x1, y1) in zip(points, points[1:]):
        for i in range(n):
            u = i / n
            dense.append((x0 + (x1 - x0) * u, y0 + (y1 - y0) * u))
    dense.append(points[-1])
    off = np.cumsum(rng.normal(0, wobble * 0.35, (len(dense), 2)), axis=0)
    off -= np.linspace(0, 1, len(dense))[:, None] * off[-1]
    dense = [(x + ox, y + oy) for (x, y), (ox, oy) in zip(dense, off)]
    d.line(pts(dense), fill=col, width=PW(width), joint="curve")
    for x, y in (dense[0], dense[-1]):
        d.ellipse([P(x - width / 2), P(y - width / 2), P(x + width / 2), P(y + width / 2)], fill=col)


def arrow(d, points, col, width=2.0, seed=7):
    hand_line(d, points, width, col, seed=seed)
    tip, frm = points[-1], points[-2]
    ang = math.atan2(tip[1] - frm[1], tip[0] - frm[0])
    for sgn in (-1, 1):
        a = ang + math.pi + sgn * 0.5
        hand_line(d, [tip, (tip[0] + math.cos(a) * 11, tip[1] + math.sin(a) * 11)], width, col, seed=seed + sgn, n=2)


def hand_circle(d, cx, cy, rx, ry, col, width=2.2, seed=3, overshoot=40):
    rng = np.random.default_rng(seed)
    start = rng.uniform(0, 360)
    ptsl = []
    for k in range(0, 360 + overshoot, 6):
        a = math.radians(start + k)
        grow = 1 + 0.06 * k / 360
        ptsl.append((cx + math.cos(a) * rx * grow, cy + math.sin(a) * ry * grow))
    hand_line(d, ptsl, width, col, seed=seed, wobble=0.5, n=1)


def _runs(text):
    """Split text into (run, use_fallback) pieces: Slopdogz personal-use has no real digits."""
    if _marker["mode"] != "slopdogz":
        return [(text, False)]
    out, cur, fb = [], "", None
    for ch in text:
        f = ch.isdigit()
        if fb is None or f == fb:
            cur += ch
        else:
            out.append((cur, fb))
            cur = ch
        fb = f
    if cur:
        out.append((cur, fb))
    return out


def _font_for(size, tag, fallback):
    if _marker["mode"] == "slopdogz" and not fallback:
        return ImageFont.truetype(_marker["path"], int(size * K * 1.22))   # Slopdogz runs small for its size
    return _sedgwick(size, tag)


def marker_text(dst, xy, text, size, col, angle=0.0, tag=False, anchor="lt"):
    """Thin-marker lettering on its own layer, tilted, with a faint ink bleed."""
    runs = _runs(text)
    probe = ImageDraw.Draw(Image.new("L", (1, 1)))
    boxes = []
    for t, fb in runs:
        f = _font_for(size, tag, fb)
        boxes.append((t, f, probe.textbbox((0, 0), t, font=f)))
    top = min(b[1] for _t, _f, b in boxes)
    total_w = sum(b[2] for _t, _f, b in boxes)
    hgt = max(b[3] for _t, _f, b in boxes) - top
    pad = P(12)
    lyr = Image.new("RGBA", (int(total_w + 2 * pad), int(hgt + 2 * pad)), (0, 0, 0, 0))
    dl = ImageDraw.Draw(lyr)
    x = pad
    for t, f, b in boxes:
        dl.text((x, pad - top), t, font=f, fill=col + (255,))
        x += b[2]
    bleed = lyr.filter(ImageFilter.GaussianBlur(P(0.6)))
    bleed.putalpha(bleed.getchannel("A").point(lambda v: int(v * 0.45)))
    out = Image.alpha_composite(bleed, lyr).rotate(angle, resample=Image.BICUBIC, expand=True)
    w, h = out.width / K, out.height / K
    x0, y0 = xy
    if anchor == "mt":
        x0 -= w / 2
    elif anchor == "rt":
        x0 -= w
    dst.alpha_composite(out, (int(P(x0) - pad), int(P(y0) - pad)))
    return w, h


def skull(d, cx, cy, r, col, seed=30):
    hand_circle(d, cx, cy - r * 0.2, r, r * 0.9, col, 1.8, seed=seed, overshoot=10)
    hand_line(d, [(cx - r * 0.6, cy + r * 0.55), (cx - r * 0.55, cy + r * 1.25), (cx + r * 0.55, cy + r * 1.25),
                  (cx + r * 0.6, cy + r * 0.55)], 1.8, col, seed=seed + 1, n=2)
    for ex in (-0.4, 0.4):
        d.ellipse([P(cx + r * ex - r * 0.26), P(cy - r * 0.35), P(cx + r * ex + r * 0.26), P(cy + r * 0.15)], fill=col)


def star(d, sx, sy, col, r=9, seed=1):
    p = [(sx + math.cos(math.radians(-90 + k * 144)) * r, sy + math.sin(math.radians(-90 + k * 144)) * r) for k in range(6)]
    hand_line(d, p, 2, col, seed=seed, n=2)


def bodge_wire(base, p0, p1, p2, p3, col, joints=True):
    curve = bezier(p0, p1, p2, p3, 70)
    sh = layer()
    ImageDraw.Draw(sh).line(pts([(x + 2, y + 3) for x, y in curve]), fill=(0, 0, 0, 150), width=PW(4), joint="curve")
    over(base, sh.filter(ImageFilter.GaussianBlur(P(2))))
    w = layer()
    dw = ImageDraw.Draw(w)
    dw.line(pts(curve), fill=tuple(int(c * 0.55) for c in col), width=PW(4.4), joint="curve")
    dw.line(pts(curve), fill=col, width=PW(3.4), joint="curve")
    dw.line(pts([(x - 0.7, y - 0.7) for x, y in curve]), fill=tuple(min(255, c + 80) for c in col), width=PW(1))
    if joints:
        for (x, y) in (p0, p3):
            solder_joint(dw, x, y, 5)
    over(base, w)


def croc_clip(d, x, y, angle, col=(220, 40, 40)):
    """An alligator clip in a rubber boot, biting at (x, y), its lead leaving at angle (degrees)."""
    a = math.radians(angle)
    ux, uy = math.cos(a), math.sin(a)
    vx, vy = -uy, ux
    jaw = [(x, y), (x + ux * 22 + vx * 6, y + uy * 22 + vy * 6), (x + ux * 22 - vx * 6, y + uy * 22 - vy * 6)]
    d.polygon(pts(jaw), fill=(200, 202, 206), outline=(100, 102, 108))
    boot = [(x + ux * 18 + vx * 9, y + uy * 18 + vy * 9), (x + ux * 52 + vx * 7, y + uy * 52 + vy * 7),
            (x + ux * 52 - vx * 7, y + uy * 52 - vy * 7), (x + ux * 18 - vx * 9, y + uy * 18 - vy * 9)]
    d.polygon(pts(boot), fill=col, outline=tuple(int(c * 0.5) for c in col))
    d.line(pts([(x + ux * 22 + vx * 4, y + uy * 22 + vy * 4), (x + ux * 48 + vx * 3, y + uy * 48 + vy * 3)]),
           fill=tuple(min(255, c + 70) for c in col), width=PW(1.6))
    return (x + ux * 52, y + uy * 52)


def jumper_lead(base, a, b, a_ang, b_ang, col, reach=80):
    """An alligator-clip test lead biting at a and b; each clip points along its angle (degrees, 0 = right,
    90 = down), and the lead leaves the clip that way for `reach` pixels before it bends round."""
    lyr = layer()
    d = ImageDraw.Draw(lyr)
    ea = croc_clip(d, a[0], a[1], a_ang, col)
    eb = croc_clip(d, b[0], b[1], b_ang, col)
    ca = (ea[0] + math.cos(math.radians(a_ang)) * reach, ea[1] + math.sin(math.radians(a_ang)) * reach)
    cb = (eb[0] + math.cos(math.radians(b_ang)) * reach, eb[1] + math.sin(math.radians(b_ang)) * reach)
    bodge_wire(base, ea, ca, cb, eb, col, joints=False)
    over(base, shadow_of(lyr, 1.5, (1.5, 2), 0.5))
    over(base, lyr)


def hot_glue(base, x, y, rx, ry):
    g = layer()
    dg = ImageDraw.Draw(g)
    dg.ellipse([P(x - rx), P(y - ry), P(x + rx), P(y + ry)], fill=(236, 240, 232, 120))
    dg.ellipse([P(x - rx * 0.6), P(y - ry * 0.6), P(x + rx * 0.4), P(y + ry * 0.1)], fill=(255, 255, 255, 120))
    dg.arc([P(x - rx + 2), P(y - ry + 2), P(x + rx - 2), P(y + ry - 2)], 200, 300, fill=(255, 255, 255, 200), width=PW(2))
    over(base, g.filter(ImageFilter.GaussianBlur(P(0.6))))


def mini_toggle(base, x, y, up=True):
    sw = layer()
    dsw = ImageDraw.Draw(sw)
    hexagon = [(x + math.cos(math.radians(30 + 60 * k)) * 13, y + math.sin(math.radians(30 + 60 * k)) * 13) for k in range(6)]
    dsw.polygon(pts(hexagon), fill=(150, 152, 156, 255), outline=(80, 82, 86, 255))
    dsw.ellipse([P(x - 8), P(y - 8), P(x + 8), P(y + 8)], fill=(196, 198, 202, 255), outline=(96, 98, 102, 255))
    ty = -14 if up else 14
    dsw.line(pts([(x, y), (x - 9, y + ty)]), fill=(70, 72, 76, 255), width=PW(6))
    dsw.line(pts([(x, y), (x - 9, y + ty)]), fill=(222, 224, 228, 255), width=PW(4))
    dsw.ellipse([P(x - 13), P(y + ty - 4), P(x - 5), P(y + ty + 4)], fill=(236, 238, 242, 255))
    over(base, shadow_of(sw, 1.5, (1.5, 2), 0.5))
    over(base, sw)


def sticker(base, x, y, angle=-7):
    st = Image.new("RGBA", (P(108), P(46)), (0, 0, 0, 0))
    ds = ImageDraw.Draw(st)
    ds.rounded_rectangle([0, 0, P(107), P(45)], radius=P(5), fill=(244, 240, 228, 255))
    ds.rounded_rectangle([P(3), P(3), P(104), P(42)], radius=P(4), outline=RED + (255,), width=PW(2))
    f1, f2 = sys_font("ariblk.ttf", 13), sys_font("bahnschrift.ttf", 11)
    for txt, f, yy, col in (("WARRANTY", f2, 6, (40, 40, 40)), ("VOID IF BENT", f1, 18, RED)):
        tw = ds.textlength(txt, font=f)
        ds.text(((P(108) - tw) / 2, P(yy)), txt, font=f, fill=col + (255,))
    a = np.asarray(st, np.float32)
    wear = np.random.default_rng(9).random(a.shape[:2]) < 0.03
    a[..., 3] = np.where(wear & (a[..., 3] > 0), a[..., 3] * 0.3, a[..., 3])
    st = Image.fromarray(np.uint8(a), "RGBA")
    sh = Image.new("RGBA", st.size, (0, 0, 0, 0))
    sh.putalpha(st.getchannel("A").point(lambda v: int(v * 0.5)))
    rotated_paste(base, sh.filter(ImageFilter.GaussianBlur(P(2))), (x + 2, y + 3), angle)
    rotated_paste(base, st, (x, y), angle)


def screws(d):
    for sx, sy in [(22, 22), (W - 22, 22), (22, H - 22), (W - 22, H - 22)]:
        d.ellipse([P(sx - 15), P(sy - 15), P(sx + 15), P(sy + 15)], fill=GOLD, outline=GOLD_LO, width=PW(1))
        d.ellipse([P(sx - 11), P(sy - 11), P(sx + 11), P(sy + 11)], fill=(150, 150, 154), outline=(70, 70, 74), width=PW(1))
        d.ellipse([P(sx - 8), P(sy - 8), P(sx + 8), P(sy + 8)], fill=(176, 176, 180))
        d.line(pts([(sx - 6, sy - 3), (sx + 6, sy + 3)]), fill=(70, 70, 74), width=PW(2))
        d.line(pts([(sx - 3, sy + 6), (sx + 3, sy - 6)]), fill=(70, 70, 74), width=PW(2))


# ================================================================================================================
# Controls: panels, film strips, buttons
# ================================================================================================================
def slot_box(row, col):
    return SLOT_X[col], (TOP_Y if row == 0 else BOT_Y), SLOT_W, SLOT_H


def knob_strip(frames=127, size=KNOB, ring=RED):
    """Black knurled knob with a white pointer and the GreasyCratez ring (same knob as Rodent Drive's)."""
    SS = 4
    S = size * SS
    c = S / 2
    strip = Image.new("RGBA", (size, size * frames), (0, 0, 0, 0))
    sweep, start = 300.0, 120.0
    for f in range(frames):
        t = f / (frames - 1)
        im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        r_arc = c - 2 * SS
        box = [c - r_arc, c - r_arc, c + r_arc, c + r_arc]
        d.arc(box, start, start + sweep, fill=(52, 50, 50, 255), width=4 * SS)
        if t > 0.002:
            d.arc(box, start, start + sweep * t, fill=ring + (255,), width=4 * SS)
        r_sk = c - 8 * SS
        d.ellipse([c - r_sk, c - r_sk, c + r_sk, c + r_sk], fill=(14, 14, 14, 255))
        rot = math.radians(start + sweep * t)
        for k in range(36):
            a = rot + 2 * math.pi * k / 36
            d.line([c + (r_sk - 3 * SS) * math.cos(a), c + (r_sk - 3 * SS) * math.sin(a),
                    c + r_sk * math.cos(a), c + r_sk * math.sin(a)], fill=(46, 46, 46, 255), width=SS)
        r_cap = r_sk - 5 * SS
        d.ellipse([c - r_cap, c - r_cap, c + r_cap, c + r_cap], fill=(24, 24, 24, 255))
        hl = Image.new("L", (S, S), 0)
        ImageDraw.Draw(hl).ellipse([c - r_cap * 0.8, c - r_cap * 0.95, c + r_cap * 0.8, c + r_cap * 0.2], fill=34)
        hl = hl.filter(ImageFilter.GaussianBlur(4 * SS))
        im = Image.composite(Image.new("RGBA", (S, S), (255, 255, 255, 255)), im, ImageChops.multiply(hl, im.getchannel("A")))
        d = ImageDraw.Draw(im)
        ang = math.radians(start + sweep * t)
        d.line([(c + r_cap * 0.25 * math.cos(ang), c + r_cap * 0.25 * math.sin(ang)),
                (c + (r_sk - SS) * math.cos(ang), c + (r_sk - SS) * math.sin(ang))], fill=(238, 236, 230, 255), width=3 * SS)
        strip.paste(im.resize((size, size), Image.LANCZOS), (0, f * size))
    return strip


def seg_button(text, on, w, h, panel):
    """One segment of a segmented switch, as Rodent Drive's GUTS page draws them."""
    SS = 3
    im = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    fill = RED if on else (50, 50, 54)
    d.rounded_rectangle([0, 0, w * SS - 1, h * SS - 1], radius=5 * SS, fill=fill + (255,))
    f = ImageFont.truetype(os.path.join(SYS_FONTS, "bahnschrift.ttf"), int(19 * SS)) if len(text) < 8 else \
        ImageFont.truetype(os.path.join(SYS_FONTS, "bahnschrift.ttf"), int(15 * SS))
    d.text((w * SS / 2, h * SS / 2), text, font=f, fill=(250, 248, 244, 255) if on else (214, 214, 214, 255), anchor="mm")
    _ = panel
    return im.resize((w, h), Image.LANCZOS)


def bend_switch(on, size=96):
    """The BEND toggle: a chrome bat toggle on a red plate with an LED."""
    SS = 4
    S = size * SS
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    c = S / 2
    d.rounded_rectangle([S * 0.08, S * 0.06, S * 0.92, S * 0.94], radius=S * 0.12, fill=(38, 36, 38, 255),
                        outline=(90, 88, 92, 255), width=SS * 2)
    # LED
    lx, ly, lr = S * 0.76, S * 0.2, S * 0.07
    col = (255, 46, 40) if on else (90, 20, 20)
    if on:
        glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
        ImageDraw.Draw(glow).ellipse([lx - lr * 3, ly - lr * 3, lx + lr * 3, ly + lr * 3], fill=(255, 40, 30, 140))
        im.alpha_composite(glow.filter(ImageFilter.GaussianBlur(SS * 4)))
        d = ImageDraw.Draw(im)
    d.ellipse([lx - lr, ly - lr, lx + lr, ly + lr], fill=col + (255,), outline=(30, 8, 8, 255), width=SS)
    d.ellipse([lx - lr * 0.5, ly - lr * 0.6, lx, ly - lr * 0.1], fill=(255, 200, 200, 200 if on else 60))
    # hex nut and bat
    hexagon = [(c + math.cos(math.radians(30 + 60 * k)) * S * 0.16, c + S * 0.06 + math.sin(math.radians(30 + 60 * k)) * S * 0.16)
               for k in range(6)]
    d.polygon(hexagon, fill=(160, 162, 166, 255), outline=(80, 82, 86, 255))
    d.ellipse([c - S * 0.09, c + S * 0.06 - S * 0.09, c + S * 0.09, c + S * 0.06 + S * 0.09], fill=(206, 208, 212, 255),
              outline=(96, 98, 102, 255), width=SS)
    ty = -S * 0.34 if on else S * 0.34
    d.line([(c, c + S * 0.06), (c, c + S * 0.06 + ty)], fill=(60, 62, 66, 255), width=SS * 9)
    d.line([(c, c + S * 0.06), (c, c + S * 0.06 + ty)], fill=(226, 228, 232, 255), width=SS * 6)
    d.ellipse([c - S * 0.06, c + S * 0.06 + ty - S * 0.06, c + S * 0.06, c + S * 0.06 + ty + S * 0.06], fill=(244, 246, 250, 255))
    return im.resize((size, size), Image.LANCZOS)


def _panel(d, box, pal):
    x, y, w, h = box
    d.rounded_rectangle([P(x), P(y), P(x + w), P(y + h)], radius=P(10), fill=pal["panel"], outline=pal["line"], width=PW(1))


def control_layout(ctl, row, col):
    """Where a control's live parts go. Returns a list of widget dicts (page pixels)."""
    x, y, w, h = slot_box(row, col)
    kind = ctl["kind"]
    if kind == "knob":
        return [dict(kind="bknob", param=ctl["param"], x=x + 18, y=y + (h - KNOB) // 2, size=KNOB,
                     vx=x + 112, vy=y + 50, vw=w - 124, vh=36)]
    if kind == "seg":
        n = len(ctl["options"])
        gap = 4
        sw = (w - 28 - gap * (n - 1)) // n
        out = []
        for k, t in enumerate(ctl["options"]):
            out.append(dict(kind="bseg", param=ctl["param"], idx=k, n=n, x=x + 14 + k * (sw + gap), y=y + 58, w=sw, h=40,
                            text=t, img="bend_seg_%s_%d" % (ctl["param"].lower().replace(" ", "_"), k)))
        return out
    if kind == "toggle":
        return [dict(kind="btoggle", param=ctl["param"], x=x + w - 112, y=y + 8, size=96)]
    raise ValueError(kind)


def make_assets(spec):
    """Film strip and button images for the page. Returns {filename: PIL image}."""
    pal = MASKS[spec["mask"]]
    assets = {"knob_bend.png": knob_strip()}
    for row, ctls in ((0, spec["top"]), (1, spec["bottom"])):
        for col, ctl in enumerate(ctls):
            for wd in control_layout(ctl, row, col):
                if wd["kind"] == "bseg":
                    assets[wd["img"] + "_on.png"] = seg_button(wd["text"], True, wd["w"], wd["h"], pal)
                    assets[wd["img"] + "_off.png"] = seg_button(wd["text"], False, wd["w"], wd["h"], pal)
    assets["bend_sw_on.png"] = bend_switch(True)
    assets["bend_sw_off.png"] = bend_switch(False)
    return assets


def widgets(spec):
    out = []
    for row, ctls in ((0, spec["top"]), (1, spec["bottom"])):
        for col, ctl in enumerate(ctls):
            out += control_layout(ctl, row, col)
    return out


def qlink_rects():
    """One rectangle per Q-Link bank (each row of four panels)."""
    return ["%d %d %d %d" % (SLOT_X[0] - 6, y - 6, SLOT_X[3] + SLOT_W - SLOT_X[0] + 12, SLOT_H + 12) for y in (TOP_Y, BOT_Y)]


# ================================================================================================================
# The page
# ================================================================================================================
def render_page(spec):
    """Draws the BENT page background (1280 x 628 RGB). spec: see any plugin's tools/bent_spec.py."""
    pal = MASKS[spec["mask"]]
    bd = Board()
    # traces: every control's panel to its target in the parts area (exposed gold)
    for row, ctls in ((0, spec["top"]), (1, spec["bottom"])):
        for col, ctl in enumerate(ctls):
            x, y, w, h = slot_box(row, col)
            if "to" not in ctl:
                continue
            px = x + ctl.get("pad_dx", w // 2)
            py = y + h + 14 if row == 0 else y - 14
            path = ctl.get("path") or route((px, py), ctl["to"])
            bd.trace(path, 5, True)
            bd.pad(px, py, 7, True)
    for t in spec.get("traces", []):                       # signal path under the mask
        bd.trace(t, 3)
    for v in spec.get("vias", []):
        bd.via(*v)
    # via stitching along the edges, outside the panels
    for x in range(60, 1240, 26):
        if not any(sx - 8 < x < sx + SLOT_W + 8 for sx in SLOT_X):
            bd.via(x, 14)
            bd.via(x, H - 14)
    for y in range(170, 470, 26):
        bd.via(10, y)
        bd.via(W - 10, y)

    img = render_board(spec["mask"], bd, spec.get("mascot"), seed=spec.get("seed", 5))

    parts = layer()
    dparts = ImageDraw.Draw(parts)
    spec["parts"](dparts, parts)
    over(img, shadow_of(parts, 2.2, (2, 3), 0.55))
    over(img, parts)

    # the bend: tape, then wires, glue, sticker, notes
    for t in spec.get("tape", []):
        put_tape(img, *t)
    if spec.get("on_tape"):
        tp = layer()
        spec["on_tape"](ImageDraw.Draw(tp), tp)
        over(img, shadow_of(tp, 1.6, (1.5, 2), 0.6))
        over(img, tp)
    for wdef in spec.get("wires", []):
        bodge_wire(img, *wdef)
    for lead in spec.get("leads", []):
        jumper_lead(img, *lead)
    for g in spec.get("glue", []):
        hot_glue(img, *g)
    for tg in spec.get("toggles", []):
        mini_toggle(img, *tg)
    for k in spec.get("kapton", []):
        cx, cy, w, h, ang, seed = k
        rotated_paste(img, tape_piece(w, h, seed, col=(214, 140, 34), alpha=150), (cx, cy), ang)
    if spec.get("sticker"):
        sticker(img, *spec["sticker"])

    notes = layer()
    dn = ImageDraw.Draw(notes)
    for nt in spec.get("notes", []):
        x, y, text, size, ang = nt[:5]
        col = nt[5] if len(nt) > 5 else PAINT
        marker_text(notes, (x, y), text, size, col, angle=ang)
    for a in spec.get("arrows", []):
        arrow(dn, a, PAINT, seed=int(a[0][0]))
    for c in spec.get("circles", []):
        hand_circle(dn, *c, PAINT, 2.0, seed=int(c[0]))
    for s in spec.get("skulls", []):
        skull(dn, *s, PAINT, seed=int(s[0]))
    for s in spec.get("stars", [(128, 182), (1244, 440)]):
        star(dn, s[0], s[1], PAINT_RED, seed=int(s[0]))
    tx, ty = spec.get("tag", (1120, 420))
    marker_text(notes, (tx, ty), "bent", 40, PAINT_RED, angle=-8, tag=True)
    over(img, notes)

    # panels and their printed names
    d = ImageDraw.Draw(img)
    fname = sys_font("bahnschrift.ttf", 22)
    for row, ctls in ((0, spec["top"]), (1, spec["bottom"])):
        for col, ctl in enumerate(ctls):
            box = slot_box(row, col)
            _panel(d, box, pal)
            x, y, w, h = box
            if ctl["kind"] == "knob":
                d.text((P(x + 112), P(y + 16)), ctl["name"], font=fname, fill=NAME_COL)
            elif ctl["kind"] == "seg":
                d.text((P(x + 16), P(y + 14)), ctl["name"], font=fname, fill=NAME_COL)
            else:
                d.text((P(x + 18), P(y + 16)), ctl["name"], font=sys_font("bahnschrift.ttf", 30), fill=(244, 242, 238))
                d.text((P(x + 18), P(y + 58)), ctl.get("sub", "down = stock"), font=sys_font("bahnschrift.ttf", 15),
                       fill=NAME_COL)
                d.text((P(x + 18), P(y + 80)), ctl.get("sub2", "up = bent"), font=sys_font("bahnschrift.ttf", 15),
                       fill=NAME_COL)

    # the board's own legend
    lx, ly = spec.get("legend", (40, 404))
    mw = spec.get("mark_w", 100)                        # the Greasy.wtf mark, left of the two lines of text
    mx, my = spec.get("mark", (lx + 34 - mw, ly + 20 - mw / gc_mark.ASPECT / 2))
    gc_mark.stamp(img, P(mx), P(my), P(mw), SILK)
    d.text((P(lx + 44), P(ly)), "%s  %s" % (spec["title"], spec.get("rev", "REV GC-1")), font=sys_font("consolab.ttf", 20), fill=SILK)
    d.text((P(lx + 44), P(ly + 26)), "\u00a9 GreasyCratez  \u2022  HAND-WIRED IN THE CRATES", font=sys_font("consola.ttf", 14),
           fill=pal["dim"])
    tw = d.textlength("%s  %s" % (spec["title"], spec.get("rev", "REV GC-1")), font=sys_font("consolab.ttf", 20)) / K
    mods = layer()
    marker_text(mods, (lx + 56 + tw, ly - 6), "+ mods", 22, PAINT_RED, angle=-6)
    over(img, mods)
    screws(ImageDraw.Draw(img))
    if spec.get("after"):
        spec["after"](img)
    return img.convert("RGB").resize((W, H), Image.LANCZOS)


# ================================================================================================================
# Mock-up preview: the page as the MPC shows it (header, page, function keys)
# ================================================================================================================
def preview(bg, spec, assets, values, product, tabs, active):
    """values: {param: (normalised 0..1, text)}; returns an 1280 x 800 RGB mock-up."""
    im = Image.new("RGB", (1280, 800), (24, 24, 26))
    d = ImageDraw.Draw(im)
    d.text((24, 30), "GreasyCratez  " + product, font=ImageFont.truetype(os.path.join(SYS_FONTS, "bahnschrift.ttf"), 26),
           fill=(236, 236, 236), anchor="lm")
    im.paste(page_with_widgets(bg, spec, assets, values).convert("RGB"), (0, 60))
    fk = ImageFont.truetype(os.path.join(SYS_FONTS, "bahnschrift.ttf"), 24)
    for k, t in enumerate(tabs):
        x0 = 24 + k * 200
        d.rounded_rectangle([x0, 708, x0 + 180, 780], radius=4, fill=(70, 70, 74) if k == active else (52, 52, 56))
        d.text((x0 + 90, 744), t, font=fk, fill=(236, 236, 236), anchor="mm")
    return im


# ================================================================================================================
# TUI.json pieces (built with the SDK's tools/gen_ui.py helpers, which every make_skin.py already imports)
# ================================================================================================================
def tui_page(spec, H, overlay="knob overlay", font_name="Titillium Web"):
    """Returns (cell definitions {name: def}, page children, Q-Link rectangles) for the BENT tab.
    H(param name) -> "Parameter N"."""
    from gen_ui import Obj, obj, entry, component_definition, action, knob_filmstrip_data, button_data

    def value_label(h):
        return Obj([("version", 1),
                    ("textStyle", obj(("version", 1),
                                      ("font", obj(("version", 1), ("name", font_name), ("style", "SemiBold"), ("height", float(h)))),
                                      ("colour", "ff%02x%02x%02x" % VALUE_COL), ("justification", "left verticallyCentred"),
                                      ("case", "Original"))),
                    ("type", "Value"), ("handleName", "Data")])

    defs = {}
    children = []
    for wd in widgets(spec):
        p = wd["param"]
        remap = [("Data", H(p))]
        if wd["kind"] == "bknob":
            cw = wd["vx"] + wd["vw"] - wd["x"]
            ch = wd["size"]
            name = "bent_knob_%d_%d" % (cw, ch)
            if name not in defs:
                kids = [entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "18ffffff"), ("outlineColour", "ffffffff"),
                                                    ("backgroundInset", 2.0), ("outlineThickness", 1.0)),
                              "0 0 %d %d" % (cw, ch), "No", "Show", "WhenFocussed"),
                        entry("knob", "Knob", knob_filmstrip_data("knob_bend.png", 127), "0 0 %d %d" % (ch, ch), "No", "Show", "Always"),
                        entry("value", "Label", value_label(27), "%d %d %d %d" % (wd["vx"] - wd["x"], wd["vy"] - wd["y"], wd["vw"], wd["vh"]),
                              "No", "Show", "Always")]
                acts = [action("Mouse Down", "Q-Link", "Data", ""), action("Double Click", "Show Overlay", "Data", overlay),
                        action("Enter Pressed", "Show Overlay", "Data", overlay)]
                defs[name] = component_definition(acts, kids, "00000000")
            children.append(entry(p, name, obj(("version", 1), ("handleName", "Data")),
                                  "%d %d %d %d" % (wd["x"], wd["y"], cw, ch), "Yes", "Hide", "Always", remap=remap))
        elif wd["kind"] == "bseg":
            children.append(entry("%s %d" % (p, wd["idx"]), "Button", button_data(wd["img"] + "_on.png", wd["img"] + "_off.png", wd["idx"], wd["n"]),
                                  "%d %d %d %d" % (wd["x"], wd["y"], wd["w"], wd["h"]), "No", "Hide", "Always", remap=remap))
        elif wd["kind"] == "btoggle":
            s = wd["size"]
            children.append(entry(p, "Button", button_data("bend_sw_on.png", "bend_sw_off.png", 1, 1),
                                  "%d %d %d %d" % (wd["x"], wd["y"], s, s), "No", "Hide", "Always", remap=remap))
    return defs, children, qlink_rects()


def qlink_rows(spec):
    """The two Q-Link banks, top row then bottom row (parameter names)."""
    return [[c["param"] for c in spec["top"]], [c["param"] for c in spec["bottom"]]]


def page_with_widgets(bg, spec, assets, values):
    """The page as the MPC draws it (1280 x 628 RGBA). values: {param: (normalised 0..1 or choice index, text)}."""
    page = bg.convert("RGBA")
    fval = ImageFont.truetype(os.path.join(SYS_FONTS, "bahnschrift.ttf"), 27)
    knob = assets["knob_bend.png"]
    for wd in widgets(spec):
        v, text = values.get(wd["param"], (0.0, ""))
        if wd["kind"] == "bknob":
            f = int(round(v * 126))
            page.alpha_composite(knob.crop((0, f * KNOB, KNOB, (f + 1) * KNOB)), (wd["x"], wd["y"]))
            ImageDraw.Draw(page).text((wd["vx"], wd["vy"] + wd["vh"] // 2), text, font=fval, fill=VALUE_COL, anchor="lm")
        elif wd["kind"] == "bseg":
            on = int(round(v)) == wd["idx"]
            page.alpha_composite(assets[wd["img"] + ("_on.png" if on else "_off.png")], (wd["x"], wd["y"]))
        elif wd["kind"] == "btoggle":
            page.alpha_composite(assets["bend_sw_on.png" if v >= 0.5 else "bend_sw_off.png"], (wd["x"], wd["y"]))
    return page

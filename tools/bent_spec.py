"""bent_spec.py - Swayz's BENT page: what goes on the lime board (drawn by tools/bent_board.py).

The board is a stereo modulation pedal's: U1 makes the LFO and the bucket-brigade clock, U2 / U3 are the two
bucket-brigade delay chips (left and right), the phase-stage jumpers sit on masking tape. The bends:
  STARVE     a pot in series with the 9 V supply      -> the LFO sags with the signal, stalls and sputters
  DRUNK      a photocell in U1's LFO timing           -> the sine wobbles into a random walk
  JET LOCK   an alligator lead on the LFO cap         -> the sweep sticks, holds, then lets go with a swoosh
  CLK BLEED  a bodge wire from the clock to the output -> the clock whines and aliases with the sweep
  NEG FB     a flip toggle in the feedback loop       -> feedback through zero to inverted: hollow
  LEAK       a trimmer across the buckets             -> the buckets leak: dark, gritty, hiss
  STAGES     which phase-stage jumpers are bridged    -> 4 / 6 / 12 (and the bucket count in Flanger / Chorus)
  BEND       the toggle that switches all of it in (down = the stock pedal)

Swayz's mask colour (lime, Sway's own; teal is Twinz's) and mascot (a jellyfish: it sways). bent_board.py must stay a
byte-identical copy of MoodRing's master, so both are added here at import time: bent_board looks MASKS and
mascot_mask up when it renders. They could later be folded into the master copy.
"""

import math

from PIL import Image, ImageDraw

import bent_board as bb

# ---- the lime solder mask (same keys as bent_board.MASKS; white silkscreen stays readable) -------------------
bb.MASKS["lime"] = dict(sub=(24, 40, 6), pour=(88, 132, 18), hi=(104, 152, 26), hi2=(138, 186, 48),
                       hatch=(130, 178, 42), panel=(13, 20, 4), line=(232, 244, 208),
                       dim=(214, 234, 182), edge=(16, 26, 2), bevel=(116, 162, 36))

# ---- the jellyfish mascot ------------------------------------------------------------------------------------
_stock_mascot_mask = bb.mascot_mask


def _jellyfish(x, y, s):
    """A jellyfish drifting in the copper pour: domed bell with a scalloped rim and four rings showing through it,
    frilly oral arms (the hatched silhouette), long thin tentacles swaying (exposed gold), bubbles (vias).
    Same conventions as bent_board.mascot_mask: page coordinates, 2x canvas."""
    m = Image.new("L", (bb.W * bb.K, bb.H * bb.K), 0)
    d = ImageDraw.Draw(m)
    extras, dots = [], []

    def T(px, py):
        return (x + px * s, y + py * s)

    def ell(cx, cy, rx, ry, fill=255):
        (ax, ay) = T(cx, cy)
        bb._ell(d, ax, ay, rx * s, ry * s, fill)

    # bell: an ellipse cut flat, then a scalloped rim
    ell(110, 82, 90, 74)
    (ax, ay), (bx, by) = T(0, 92), T(220, 200)
    d.rectangle([bb.P(ax), bb.P(ay), bb.P(bx), bb.P(by)], fill=0)
    for k in range(9):
        ell(30 + k * 20, 92, 11, 7)
    # four rings seen through the bell
    for cx, cy in ((80, 56), (102, 40), (124, 40), (146, 56)):
        ell(cx, cy, 11, 10, 0)
        ell(cx, cy, 5, 4.5)
    # a band just above the rim
    for k in range(40):
        u = k / 39
        ell(34 + u * 152, 80 - math.sin(u * math.pi) * 6, 2.2, 2.2, 0)
    # oral arms: thick, frilly, swaying
    for k, sx in enumerate((92, 110, 128)):
        dx = (k - 1) * 8
        path = bb.bezier(T(sx, 96), T(sx + 24 + dx, 130), T(sx - 22 + dx, 168), T(sx + 6 + dx * 2, 206), 40)
        for i, (px_, py_) in enumerate(path):
            r = (8.0 - 4.6 * i / 40.0) * s * (1.0 + 0.22 * math.sin(i * 0.9))
            bb._ell(d, px_, py_, r, r)
    # tentacles: long, thin, gold
    for k, sx in enumerate((34, 58, 82, 138, 162, 186)):
        sgn = 1 if k % 2 else -1
        drop = 230 + (k % 3) * 14
        extras.append((bb.bezier(T(sx, 98), T(sx + 26 * sgn, 150), T(sx - 30 * sgn, 196), T(sx + 12 * sgn, drop), 36),
                       2.0))
    # bubbles rising off the bell
    for k, (bx_, by_, r) in enumerate(((214, 18, 4.0), (230, -6, 3.2), (220, -30, 2.6), (238, -50, 2.2))):
        px_, py_ = T(bx_, by_)
        dots.append((px_, py_, r))
    return m, extras, dots


def mascot_mask(kind, x, y, s=1.0):
    if kind == "jellyfish":
        return _jellyfish(x, y, s)
    return _stock_mascot_mask(kind, x, y, s)


bb.mascot_mask = mascot_mask

# ---- the board ------------------------------------------------------------------------------------------------
U1 = (400, 262)          # LFO + clock
U2 = (630, 392)          # BBD left
U3 = (880, 392)          # BBD right


def parts(d, lyr):
    _ = lyr
    # U1: the LFO and the bucket clock
    bb.dip(d, U1[0], U1[1], 16, 176, 54, ["SW-LFO", "LFO + CLOCK"], print_size=14)
    bb.silk_text(d, (U1[0] - 108, U1[1] - 56), "U1", 14)
    # U2 / U3: the two bucket brigades
    bb.dip(d, U2[0], U2[1], 16, 168, 50, ["BBD 1024", "LEFT"], print_size=14)
    bb.silk_text(d, (U2[0] + 70, U2[1] - 58), "U2", 14)
    bb.dip(d, U3[0], U3[1], 16, 168, 50, ["BBD 1024", "RIGHT"], print_size=14)
    bb.silk_text(d, (U3[0] + 70, U3[1] - 58), "U3", 14)
    # supply: STARVE pot, reservoir cap, the reverse-polarity diode
    bb.pot(d, 162, 218, 22, "")
    bb.electrolytic(d, 252, 262, 15, "C1 220u")
    bb.glass_diode(d, 140, 300, (200, 60, 40), (40, 30, 30))
    bb.silk_text(d, (112, 312), "D1", 12)
    # DRUNK: the photocell in the LFO's timing
    bb.ldr(d, 452, 192, 13)
    # JET LOCK: the LFO timing cap the clip bites on
    bb.film_box(d, 742, 210, 50, 22, "2u2")
    bb.silk_text(d, (774, 203), "C7 LFO", 12)
    # CLK BLEED: the clock-out resistor the bodge wire starts at
    bb.resistor(d, 930, 1010, 238)
    bb.silk_text(d, (944, 212), "R12 CLK", 12)
    # the output caps
    bb.ceramic(d, 1000, 330, 10, "47p")
    bb.ceramic(d, 540, 318, 10, "47p")
    # NEG FB: the feedback resistor the flip toggle sits on
    bb.resistor(d, 120, 200, 404)
    bb.silk_text(d, (126, 378), "R9 FB", 12)
    # LEAK: a trimmer across the buckets
    bb.trimpot(d, 482, 430, 26, 30)
    bb.silk_text(d, (500, 448), "VR2", 12)


def on_tape(d, lyr):
    _ = lyr
    # STAGES: three wire jumpers on a strip of tape: 4 / 6 / 12 phase stages (bucket count in Flanger / Chorus)
    for x in (742, 802, 862):
        bb.leads(d, (x - 14, 460), (x + 14, 460), 2.4)
        bb.solder_joint(d, x - 14, 460, 4)
        bb.solder_joint(d, x + 14, 460, 4)
    for x, t in ((742, "4"), (802, "6"), (862, "12")):
        bb.marker_text(lyr, (x, 441), t, 14, bb.INK, angle=-1, anchor="mt")


PRODUCT = "Swayz"
TABS = ["PEDAL", "BENT"]
ACTIVE = 1
DEMO = {"Starve": (0.35, "35 %"), "Drunk": (0.6, "60 %"), "Jet Lock": (0.0, "0 %"), "Clk Bleed": (0.25, "25 %"),
        "Neg FB": (1.0, "100 %"), "Leak": (0.4, "40 %"), "Stages": (2, ""), "Bend": (1, "")}

SPEC = dict(
    mask="lime",
    title="SWAYZ",
    rev="REV GC-30",
    mascot=("jellyfish", 1036, 214, 0.74),
    seed=11,
    top=[
        dict(kind="knob", param="Starve", name="Starve", to=(162, 196)),
        dict(kind="knob", param="Drunk", name="Drunk", to=(452, 179), pad_dx=109),
        dict(kind="knob", param="Jet Lock", name="Jet Lock", to=(742, 199), pad_dx=79),
        dict(kind="knob", param="Clk Bleed", name="Clk Bleed", to=(1010, 226), pad_dx=27),
    ],
    bottom=[
        dict(kind="knob", param="Neg FB", name="Neg FB", to=(162, 436)),
        dict(kind="knob", param="Leak", name="Leak", to=(482, 443)),
        dict(kind="seg", param="Stages", name="Stages", options=["4", "6", "12"]),
        dict(kind="toggle", param="Bend", name="BEND", sub="down = stock", sub2="up = bent"),
    ],
    traces=[
        [(162, 252), (162, 284), (148, 298)],                             # STARVE pot -> D1
        [(268, 262), (300, 262)],                                         # C1 -> U1 supply
        [(160, 300), (200, 300), (224, 276), (238, 262)],                 # D1 -> C1
        [(488, 262), (520, 262), (540, 282), (540, 306)],                 # U1 clock out
        [(540, 330), (540, 372), (546, 378)],                             # -> U2
        [(714, 392), (796, 392)],                                         # U2 -> U3 (shared clock)
        [(964, 392), (990, 392), (1000, 382), (1000, 342)],               # U3 -> out
        [(200, 404), (260, 404), (280, 384), (440, 384), (460, 392), (546, 392)],   # FB -> U2 in
        [(495, 430), (520, 430), (540, 410)],                             # VR2 -> U2
    ],
    parts=parts,
    tape=[(802, 460, 214, 32, -0.8, 23)],
    on_tape=on_tape,
    wires=[
        ((1012, 240), (1040, 290), (1036, 318), (1008, 330), (60, 160, 236)),       # CLK BLEED: clock -> output
        ((176, 218), (210, 190), (240, 220), (252, 244), (240, 200, 40)),           # STARVE pot in the supply
    ],
    leads=[((742, 222), (484, 238), 80, -40, (220, 40, 40), 50)],                    # JET LOCK clip on the LFO cap
    toggles=[(162, 436, True)],                                                       # NEG FB flip toggle
    glue=[(168, 438, 22, 14)],
    kapton=[(452, 210, 30, 14, 12, 41)],
    sticker=(1112, 172),
    notes=[
        (34, 150, "dying battery", 19, 4),
        (330, 150, "drunk eye", 19, -3),
        (790, 150, "sticky!", 20, 3),
        (846, 262, "hear the clock", 18, -4),
        (196, 424, "flip the loop", 19, -3),
        (300, 446, "leaky buckets", 18, 2),
        (1126, 452, "sway harder", 19, -4),
    ],
    arrows=[[(968, 282), (990, 292), (1012, 302)]],
    stars=[(262, 168), (1244, 440)],
    tag=(1000, 430),
    legend=(104, 330),
)

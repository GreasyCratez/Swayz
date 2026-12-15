"""gc_mark.py - the Greasy.wtf mark (the hand-lettered "Greasy" + the .wtf record crate), for skins drawn from code.

It replaces the old generic GreasyCratez logos (crate icon, crate line art, GREASYCRATEZ wordmark) since 2026-12-12.
tools/brand/greasy-wtf.svg is the master; greasy-wtf-mask.png is its alpha, cropped tight (white = ink). Colour it to
suit the skin, never redraw or stretch it. Under about 90 px wide the .wtf in the crate stops reading.
The maker's NAME stays GreasyCratez (plugin.json, vendor, licence and copyright lines).
"""
import os

from PIL import Image

_PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "brand", "greasy-wtf-mask.png")
_MASK = Image.open(_PATH).convert("L")
ASPECT = _MASK.width / _MASK.height


def mask(width):
    """The mark as an "L" mask, `width` pixels wide, true proportions."""
    return _MASK.resize((int(round(width)), int(round(width / ASPECT))), Image.LANCZOS)


def stamp(img, x, y, width, col):
    """Print the mark flat in one colour; x, y = top left, all in pixels of img."""
    m = mask(width)
    ink = Image.new("RGBA", m.size, tuple(col[:3]) + (255,))
    ink.putalpha(m if len(col) < 4 else m.point(lambda v: v * col[3] // 255))
    if img.mode == "RGBA":
        img.alpha_composite(ink, (int(x), int(y)))
    else:
        img.paste(ink, (int(x), int(y)), ink)


def greasy(height):
    """Only the hand-lettered "Greasy" (the mark without its .wtf crate) as an "L" mask, `height` pixels tall."""
    g = _MASK.crop((0, 0, 948, _MASK.height))          # column 948: the empty gap between the lettering and the crate
    g = g.crop(g.getbbox())
    return g.resize((int(round(height * g.width / g.height)), int(round(height))), Image.LANCZOS)

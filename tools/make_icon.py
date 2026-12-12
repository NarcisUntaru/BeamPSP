#!/usr/bin/env python3
"""Generate the XMB artwork: assets/ICON0.png (144x80) and assets/PIC1.png
(480x272 background shown while the game is selected).

Uses the logo mark from make_atlas.py and a macOS system font; the PNGs are
committed, so the build does not need this script.
"""

import math
import os
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_atlas  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SS = 4
ACCENT = (255, 138, 61)
BG_TOP = (26, 31, 46)      # theme.h C_BG_TOP
BG_BOTTOM = (14, 18, 26)   # theme.h C_BG_BOTTOM
FONT = "/System/Library/Fonts/Avenir Next.ttc"


def font(size, style="Bold"):
    for index in range(12):
        try:
            f = ImageFont.truetype(FONT, size, index=index)
        except OSError:
            break
        if f.getname()[1] == style:
            return f
    return ImageFont.truetype(FONT, size)


def gradient(w, h, top, bottom):
    img = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(img)
    for y in range(h):
        t = y / max(1, h - 1)
        d.line([(0, y), (w, y)], fill=tuple(int(a + (b - a) * t) for a, b in zip(top, bottom)))
    return img.convert("RGBA")


def glow(img, cx, cy, r, color, alpha):
    """Soft radial light added on top of img."""
    layer = Image.new("RGBA", img.size, (0, 0, 0, 0))
    ImageDraw.Draw(layer).ellipse((cx - r, cy - r, cx + r, cy + r), fill=color + (alpha,))
    layer = layer.filter(ImageFilter.GaussianBlur(r * 0.45))
    img.alpha_composite(layer)


class ScaledDraw:
    """ImageDraw proxy that scales the 128x128 icon coordinates by k."""

    def __init__(self, img, k):
        self.d, self.k = ImageDraw.Draw(img), k

    def _xy(self, xy):
        k = self.k
        if xy and isinstance(xy[0], (tuple, list)):
            return [(x * k, y * k) for x, y in xy]
        return [v * k for v in xy]

    def line(self, xy, fill=None, width=1, joint=None):
        self.d.line(self._xy(xy), fill=fill, width=int(width * self.k), joint=joint)

    def arc(self, xy, start, end, fill=None, width=1):
        self.d.arc(self._xy(xy), start, end, fill=fill, width=int(width * self.k))

    def ellipse(self, xy, fill=None, outline=None, width=1):
        self.d.ellipse(self._xy(xy), fill=fill, outline=outline, width=int(width * self.k))

    def rounded_rectangle(self, xy, radius=0, fill=None, outline=None, width=1):
        self.d.rounded_rectangle(self._xy(xy), radius=radius * self.k, fill=fill,
                                 outline=outline, width=int(width * self.k))

    def rectangle(self, xy, fill=None, outline=None, width=1):
        self.d.rectangle(self._xy(xy), fill=fill, outline=outline, width=int(width * self.k))

    def polygon(self, xy, fill=None):
        self.d.polygon(self._xy(xy), fill=fill)


def mark(size, body_only=False):
    """The logo mark as an alpha mask, drawn at full resolution."""
    k = max(1, size * 2 // 128)
    m = Image.new("L", (128 * k, 128 * k), 0)
    make_atlas.i_logo(ScaledDraw(m, k))
    if body_only:
        ImageDraw.Draw(m).rectangle((0, 0, 128 * k, 60 * k), fill=0)
    return m.resize((size, size), Image.LANCZOS)


def badge(img, x, y, size, shadow=True):
    d = ImageDraw.Draw(img)
    r = size * 0.28
    if shadow:
        sh = Image.new("RGBA", img.size, (0, 0, 0, 0))
        ImageDraw.Draw(sh).rounded_rectangle((x, y + size * 0.06, x + size, y + size * 1.06),
                                             radius=r, fill=(0, 0, 0, 110))
        img.alpha_composite(sh.filter(ImageFilter.GaussianBlur(size * 0.05)))
    d.rounded_rectangle((x, y, x + size, y + size), radius=r, fill=ACCENT + (255,))
    ms = int(size * 0.8)
    o = (size - ms) // 2
    img.paste((255, 255, 255, 255), (int(x + o), int(y + o)), mark(ms))


def icon0():
    W, H = 144 * SS, 80 * SS
    img = gradient(W, H, BG_TOP, BG_BOTTOM)
    glow(img, 36 * SS, 40 * SS, 40 * SS, ACCENT, 70)
    badge(img, 8 * SS, 11 * SS, 58 * SS)
    d = ImageDraw.Draw(img)
    f = font(19 * SS)
    d.text((74 * SS, 16 * SS), "Beam", font=f, fill=(255, 255, 255))
    d.text((74 * SS, 37 * SS), "PSP", font=f, fill=ACCENT)
    return img.resize((144, 80), Image.LANCZOS)


def pic1():
    W, H = 480 * SS, 272 * SS
    img = gradient(W, H, BG_TOP, BG_BOTTOM)
    glow(img, 355 * SS, 130 * SS, 140 * SS, ACCENT, 55)

    # A big faint PSP on the right, with accent waves rising from it.
    M = 250 * SS
    px, py = 355 * SS - M // 2, 268 * SS - M      # body bottom near the screen edge
    tint = Image.new("RGBA", img.size, (0, 0, 0, 0))
    tint.paste((255, 255, 255, 46), (px, py), mark(M, body_only=True))
    img.alpha_composite(tint)

    cx, cy = 355 * SS, py + M * 56 // 128       # the mark's wave centre
    waves = Image.new("RGBA", img.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(waves)
    for i, r in enumerate((34, 64, 96, 130)):
        R, w = r * SS, 8 * SS
        a = int(200 * (1 - i / 4.6))
        d.arc((cx - R, cy - R, cx + R, cy + R), 222, 318, fill=ACCENT + (a,), width=w)
    img.alpha_composite(waves)

    # Subtle dotted grid in the lower left.
    d = ImageDraw.Draw(img)
    for gx in range(0, 200, 16):
        for gy in range(180, 272, 16):
            fade = 1 - gx / 200
            c = tuple(int(v + 30 * fade) for v in BG_BOTTOM) + (255,)
            d.ellipse((gx * SS - SS, gy * SS - SS, gx * SS + SS, gy * SS + SS), fill=c)
    return img.resize((480, 272), Image.LANCZOS).convert("RGB")


def main():
    out = os.path.join(ROOT, "assets")
    os.makedirs(out, exist_ok=True)
    icon0().save(os.path.join(out, "ICON0.png"))
    pic1().save(os.path.join(out, "PIC1.png"))
    print("assets/ICON0.png, assets/PIC1.png")


if __name__ == "__main__":
    main()

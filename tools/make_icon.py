#!/usr/bin/env python3
"""Generate assets/ICON0.png (144x80, the XMB icon) with the app logo.

Uses the logo mark from make_atlas.py and a macOS system font; the PNG is
committed, so the build does not need this script.
"""

import os
import sys

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_atlas  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SS = 4
W, H = 144, 80
ACCENT = (255, 138, 61, 255)
FONT = "/System/Library/Fonts/Avenir Next.ttc"


def bold_font(size):
    for index in range(12):
        f = ImageFont.truetype(FONT, size, index=index)
        if f.getname()[1] == "Bold":
            return f
    return ImageFont.truetype(FONT, size)


def main():
    img = Image.new("RGBA", (W * SS, H * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)

    # Badge with a soft shadow, then the white mark.
    bx, by, bs = 6 * SS, 10 * SS, 60 * SS
    d.rounded_rectangle((bx, by + 3 * SS, bx + bs, by + bs + 3 * SS), radius=bs * 0.28, fill=(0, 0, 0, 90))
    d.rounded_rectangle((bx, by, bx + bs, by + bs), radius=bs * 0.28, fill=ACCENT)
    mark = Image.new("L", (128, 128), 0)
    make_atlas.i_logo(ImageDraw.Draw(mark))
    ms = int(bs * 0.8)
    mark = mark.resize((ms, ms), Image.LANCZOS)
    o = (bs - ms) // 2
    img.paste((255, 255, 255, 255), (bx + o, by + o), mark)

    # Word mark, two lines.
    f = bold_font(19 * SS)
    tx = 72 * SS
    d.text((tx + SS, 18 * SS + SS), "Beam", font=f, fill=(0, 0, 0, 120))
    d.text((tx, 18 * SS), "Beam", font=f, fill=(255, 255, 255, 255))
    d.text((tx + SS, 39 * SS + SS), "PSP", font=f, fill=(0, 0, 0, 120))
    d.text((tx, 39 * SS), "PSP", font=f, fill=ACCENT)

    out = os.path.join(ROOT, "assets", "ICON0.png")
    img.resize((W, H), Image.LANCZOS).save(out)
    print(out)


if __name__ == "__main__":
    main()

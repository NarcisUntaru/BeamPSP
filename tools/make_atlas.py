#!/usr/bin/env python3
"""Generate the UI texture atlas (src/gfx/atlas_data.h) with Pillow.

Every shape is drawn 4x larger and scaled down, which gives smooth
anti-aliased edges that the PSP GPU alone cannot draw. The atlas is an
alpha mask (256x256): the GPU tints it with the vertex color.

Usage: python3 tools/make_atlas.py [--preview build/atlas.png]
"""

import argparse
import math
import os

from PIL import Image, ImageDraw

SIZE = 256
CELL = 32          # icon cell in the atlas
SS = 4             # supersampling factor
BIG = CELL * SS    # icon drawing canvas (128)
W = 11             # default stroke width on the big canvas

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


# ---- drawing helpers (on a BIG x BIG "L" image, 255 = opaque) ------------

def line(d, pts, w=W, fill=255):
    d.line(pts, fill=fill, width=w, joint="curve")
    r = w / 2
    for x, y in (pts[0], pts[-1]):
        d.ellipse((x - r, y - r, x + r, y + r), fill=fill)


def arc(d, cx, cy, r, start, end, w=W, fill=255):
    """Arc with round caps; angles in degrees, clockwise from 3 o'clock."""
    d.arc((cx - r, cy - r, cx + r, cy + r), start, end, fill=fill, width=w)
    for a in (start, end):
        x = cx + (r - w / 2) * math.cos(math.radians(a))
        y = cy + (r - w / 2) * math.sin(math.radians(a))
        d.ellipse((x - w / 2, y - w / 2, x + w / 2, y + w / 2), fill=fill)


def circle(d, cx, cy, r, fill=255, outline=None, w=W):
    if outline is None:
        d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=fill)
    else:
        d.ellipse((cx - r, cy - r, cx + r, cy + r), outline=outline, width=w)


def rrect(d, box, r, fill=255, outline=None, w=W):
    if outline is None:
        d.rounded_rectangle(box, radius=r, fill=fill)
    else:
        d.rounded_rectangle(box, radius=r, outline=outline, width=w)


def poly(d, pts, fill=255):
    d.polygon(pts, fill=fill)


def speaker(d, x0=18):
    poly(d, [(x0, 50), (x0 + 18, 50), (x0 + 44, 26), (x0 + 44, 102), (x0 + 18, 78), (x0, 78)])


# ---- icons (128 x 128 canvas, centre 64, 64) -----------------------------

def i_power(d):
    arc(d, 64, 68, 42, 300, 240)
    line(d, [(64, 16), (64, 60)])


def i_mute(d):
    speaker(d, 14)
    line(d, [(78, 48), (108, 80)], 10)
    line(d, [(78, 80), (108, 48)], 10)


def i_volume(d):
    speaker(d, 12)
    arc(d, 58, 64, 26, -45, 45, 9)
    arc(d, 58, 64, 46, -45, 45, 9)


def i_plus(d):
    line(d, [(64, 28), (64, 100)], 13)
    line(d, [(28, 64), (100, 64)], 13)


def i_minus(d):
    line(d, [(28, 64), (100, 64)], 13)


def i_up(d):
    line(d, [(36, 78), (64, 50), (92, 78)], 13)


def i_down(d):
    line(d, [(36, 50), (64, 78), (92, 50)], 13)


def i_left(d):
    line(d, [(78, 36), (50, 64), (78, 92)], 13)


def i_right(d):
    line(d, [(50, 36), (78, 64), (50, 92)], 13)


def i_home(d):
    line(d, [(20, 62), (64, 24), (108, 62)])
    line(d, [(34, 56), (34, 104), (94, 104), (94, 56)])
    line(d, [(56, 104), (56, 80), (72, 80), (72, 104)], 9)


def i_back(d):
    arc(d, 68, 68, 32, 270, 90)
    line(d, [(68, 36), (36, 36)])
    line(d, [(68, 100), (40, 100)])
    poly(d, [(18, 36), (44, 14), (44, 58)])


def i_menu(d):
    for y in (38, 64, 90):
        line(d, [(28, y), (100, y)])


def i_info(d):
    circle(d, 64, 64, 50, outline=255, w=9)
    circle(d, 64, 40, 8)
    line(d, [(64, 58), (64, 92)], 12)


def i_input(d):
    line(d, [(56, 26), (100, 26), (100, 102), (56, 102)], 10)
    line(d, [(14, 64), (66, 64)])
    poly(d, [(86, 64), (58, 40), (58, 88)])


def i_guide(d):
    rrect(d, (18, 28, 110, 100), 10, outline=255, w=9)
    line(d, [(22, 52), (106, 52)], 8)
    line(d, [(22, 76), (106, 76)], 8)
    line(d, [(48, 32), (48, 96)], 8)


def i_settings(d):
    cx = cy = 64
    pts = []
    teeth = 8
    for i in range(teeth * 4):
        a = (i / (teeth * 4)) * 2 * math.pi
        r = 50 if (i % 4) in (1, 2) else 38
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    poly(d, pts)
    circle(d, cx, cy, 16, fill=0)


def i_exit(d):
    line(d, [(36, 36), (92, 92)], 13)
    line(d, [(36, 92), (92, 36)], 13)


def i_play(d):
    poly(d, [(40, 24), (40, 104), (104, 64)])


def i_pause(d):
    rrect(d, (32, 28, 56, 100), 5)
    rrect(d, (72, 28, 96, 100), 5)


def i_stop(d):
    rrect(d, (32, 32, 96, 96), 8)


def i_rewind(d):
    poly(d, [(62, 30), (62, 98), (14, 64)])
    poly(d, [(112, 30), (112, 98), (64, 64)])


def i_ffwd(d):
    poly(d, [(16, 30), (16, 98), (64, 64)])
    poly(d, [(66, 30), (66, 98), (114, 64)])


def i_prev(d):
    rrect(d, (22, 30, 34, 98), 3)
    poly(d, [(104, 30), (104, 98), (40, 64)])


def i_next(d):
    rrect(d, (94, 30, 106, 98), 3)
    poly(d, [(24, 30), (24, 98), (88, 64)])


def i_record(d):
    circle(d, 64, 64, 34)


def i_tv(d):
    rrect(d, (12, 22, 116, 92), 10, outline=255, w=9)
    line(d, [(44, 108), (84, 108)], 9)
    line(d, [(64, 92), (64, 106)], 8)


def i_speaker_dev(d):
    rrect(d, (32, 10, 96, 118), 12, outline=255, w=9)
    circle(d, 64, 80, 20, outline=255, w=8)
    circle(d, 64, 38, 9)


def i_remote(d):
    rrect(d, (40, 8, 88, 120), 14, outline=255, w=9)
    circle(d, 64, 32, 8)
    for y in (60, 80, 100):
        circle(d, 56, y, 4)
        circle(d, 72, y, 4)


def i_learn(d):
    circle(d, 34, 64, 11)
    arc(d, 34, 64, 40, -50, 50, 9)
    arc(d, 34, 64, 64, -45, 45, 9)
    arc(d, 34, 64, 88, -40, 40, 9)


def i_psp_cross(d):
    line(d, [(34, 34), (94, 94)], 12)
    line(d, [(34, 94), (94, 34)], 12)


def i_psp_circle(d):
    circle(d, 64, 64, 36, outline=255, w=12)


def i_psp_triangle(d):
    pts = [(64, 26), (24, 96), (104, 96), (64, 26)]
    d.line(pts, fill=255, width=12, joint="curve")


def i_psp_square(d):
    rrect(d, (30, 30, 98, 98), 4, outline=255, w=12)


def i_battery(d):
    rrect(d, (8, 36, 108, 92), 10, outline=255, w=8)
    rrect(d, (110, 52, 122, 76), 3)


def i_dpad(d):
    """PSP-style D-pad: a cross with an arrow cut into every arm."""
    rrect(d, (46, 8, 82, 120), 8)
    rrect(d, (8, 46, 120, 82), 8)
    poly(d, [(64, 18), (52, 36), (76, 36)], fill=0)
    poly(d, [(64, 110), (52, 92), (76, 92)], fill=0)
    poly(d, [(18, 64), (36, 52), (36, 76)], fill=0)
    poly(d, [(110, 64), (92, 52), (92, 76)], fill=0)


def i_check(d):
    line(d, [(26, 66), (52, 92), (102, 38)], 14)


def i_warning(d):
    d.polygon([(64, 14), (8, 110), (120, 110)], fill=255)
    line(d, [(64, 48), (64, 78)], 12, fill=0)
    circle(d, 64, 96, 7, fill=0)


def i_ac(d):
    for a in (90, 30, 150):
        dx = 50 * math.cos(math.radians(a))
        dy = 50 * math.sin(math.radians(a))
        line(d, [(64 - dx, 64 - dy), (64 + dx, 64 + dy)], 10)


def i_projector(d):
    rrect(d, (10, 40, 118, 96), 12, outline=255, w=9)
    circle(d, 84, 68, 15, outline=255, w=8)
    circle(d, 34, 68, 5)


def i_grid(d):
    for x in (24, 70):
        for y in (24, 70):
            rrect(d, (x, y, x + 34, y + 34), 7)


def i_bulb(d):
    circle(d, 64, 52, 32, outline=255, w=9)
    line(d, [(48, 98), (80, 98)], 9)
    line(d, [(54, 112), (74, 112)], 9)


def i_logo(d):
    """BeamPSP mark: a PSP sending waves upwards.
    Drawn white on top of the accent badge (see gfx_logo)."""
    rrect(d, (8, 64, 120, 112), 24)                 # body
    rrect(d, (36, 71, 92, 105), 4, fill=0)         # screen
    d.rectangle((17, 85, 31, 91), fill=0)          # d-pad
    d.rectangle((21, 81, 27, 95), fill=0)
    for x, y in ((104, 82), (104, 94), (98, 88), (110, 88)):
        circle(d, x, y, 3.2, fill=0)               # face buttons
    arc(d, 64, 56, 22, -140, -40, 11)
    arc(d, 64, 56, 46, -132, -48, 11)


def i_channel(d):
    rrect(d, (16, 34, 112, 104), 10, outline=255, w=9)
    line(d, [(44, 14), (64, 32), (84, 14)], 9)


ICONS = [
    ("POWER", i_power), ("MUTE", i_mute), ("VOLUME", i_volume), ("PLUS", i_plus),
    ("MINUS", i_minus), ("UP", i_up), ("DOWN", i_down), ("LEFT", i_left),
    ("RIGHT", i_right), ("HOME", i_home), ("BACK", i_back), ("MENU", i_menu),
    ("INFO", i_info), ("INPUT", i_input), ("GUIDE", i_guide), ("SETTINGS", i_settings),
    ("EXIT", i_exit), ("PLAY", i_play), ("PAUSE", i_pause), ("STOP", i_stop),
    ("REWIND", i_rewind), ("FFWD", i_ffwd), ("PREV", i_prev), ("NEXT", i_next),
    ("RECORD", i_record), ("TV", i_tv), ("SPEAKER", i_speaker_dev), ("REMOTE", i_remote),
    ("LEARN", i_learn), ("PSP_CROSS", i_psp_cross), ("PSP_CIRCLE", i_psp_circle),
    ("PSP_TRIANGLE", i_psp_triangle), ("PSP_SQUARE", i_psp_square), ("BATTERY", i_battery),
    ("DPAD", i_dpad), ("CHECK", i_check), ("WARNING", i_warning), ("AC", i_ac),
    ("PROJECTOR", i_projector), ("GRID", i_grid), ("BULB", i_bulb), ("LOGO", i_logo),
    ("CHANNEL", i_channel),
]

ICON_ROW0 = 64  # icons start below the 64 px shapes


def draw_icon(fn):
    img = Image.new("L", (BIG, BIG), 0)
    fn(ImageDraw.Draw(img))
    return img.resize((CELL, CELL), Image.LANCZOS)


def shape_circle(size):
    s = size * SS
    img = Image.new("L", (s, s), 0)
    ImageDraw.Draw(img).ellipse((0, 0, s - 1, s - 1), fill=255)
    return img.resize((size, size), Image.LANCZOS)


def shape_ring(size, thickness):
    s = size * SS
    img = Image.new("L", (s, s), 0)
    ImageDraw.Draw(img).ellipse((0, 0, s - 1, s - 1), outline=255, width=thickness * SS)
    return img.resize((size, size), Image.LANCZOS)


def shape_glow(size):
    img = Image.new("L", (size, size), 0)
    px = img.load()
    c = (size - 1) / 2
    for y in range(size):
        for x in range(size):
            dist = math.hypot(x - c, y - c) / (size / 2)
            px[x, y] = int(255 * max(0.0, 1.0 - dist) ** 1.5)
    return img


def build():
    atlas = Image.new("L", (SIZE, SIZE), 0)
    shapes = [("CIRCLE", shape_circle(64)), ("RING", shape_ring(64, 3)), ("GLOW", shape_glow(64))]
    regions = []
    for i, (name, img) in enumerate(shapes):
        atlas.paste(img, (i * 64, 0))
        regions.append(("SHAPE_" + name, i * 64, 0, 64, 64))
    per_row = SIZE // CELL
    for i, (name, fn) in enumerate(ICONS):
        x = (i % per_row) * CELL
        y = ICON_ROW0 + (i // per_row) * CELL
        if y + CELL > SIZE:
            raise SystemExit("atlas full")
        atlas.paste(draw_icon(fn), (x, y))
        regions.append(("ICON_" + name, x, y, CELL, CELL))
    return atlas, regions


def write_header(atlas, regions, path):
    data = atlas.tobytes()
    with open(path, "w") as f:
        f.write("/* Generated by tools/make_atlas.py - do not edit. */\n")
        f.write("#ifndef BEAMPSP_GFX_ATLAS_DATA_H\n#define BEAMPSP_GFX_ATLAS_DATA_H\n\n")
        f.write("#define ATLAS_SIZE %d\n\n" % SIZE)
        f.write("typedef enum {\n")
        for name, *_ in regions:
            f.write("    %s,\n" % name)
        f.write("    ATLAS_REGION_COUNT\n} AtlasRegion;\n\n")
        f.write("/* x, y, w, h in pixels */\n")
        f.write("static const unsigned char k_atlas_regions[ATLAS_REGION_COUNT][4] = {\n")
        for name, x, y, w, h in regions:
            f.write("    { %d, %d, %d, %d }, /* %s */\n" % (x, y, w, h, name))
        f.write("};\n\n")
        f.write("/* %dx%d alpha mask */\n" % (SIZE, SIZE))
        f.write("static const unsigned char k_atlas_alpha[%d] = {\n" % len(data))
        for i in range(0, len(data), 24):
            f.write("    " + ",".join(str(b) for b in data[i:i + 24]) + ",\n")
        f.write("};\n\n#endif\n")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--out", default=os.path.join(ROOT, "src", "gfx", "atlas_data.h"))
    ap.add_argument("--preview", help="also save the atlas as a PNG (white on dark)")
    args = ap.parse_args()
    atlas, regions = build()
    write_header(atlas, regions, args.out)
    if args.preview:
        bg = Image.new("RGB", (SIZE, SIZE), (32, 26, 23))
        bg.paste(Image.new("RGB", (SIZE, SIZE), (255, 255, 255)), (0, 0), atlas)
        bg.resize((SIZE * 2, SIZE * 2), Image.NEAREST).save(args.preview)
    print("%d regions -> %s" % (len(regions), args.out))


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Draws the big Hanukkah menorah of Oldale Square (64x64, two flame frames).

Uses the field ability palette (graphics/field_ability/field_ability.pal), so
the menorah needs no palette of its own. Writes graphics/menorah/menorah.png:
a 64x128 strip, frame 0 on top and frame 1 (flickered flames) below,
plus the October 7 memorial stone and yellow ribbon post next to it.
"""
import os
from PIL import Image

root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
PAL = os.path.join(root, "graphics", "field_ability", "field_ability.pal")
OUT = os.path.join(root, "graphics", "menorah", "menorah.png")

# Palette indices in field_ability.pal.
CLEAR, WHITE, RED, PALE, YELLOW, GOLD, OLIVE, DARK, OUTLINE = 0, 1, 5, 6, 7, 8, 13, 14, 15

W = H = 64
CX = 32            # stem column (the stem is CX-1..CX)
ARM_Y = 24         # where the side arms end at the top
SPACING = 6
SHAMASH_LIFT = 7   # how much higher the middle (shamash) candle stands


def palette():
    lines = open(PAL).read().split()
    vals = [int(v) for v in lines[3:3 + 48]]
    return vals + [0] * (768 - len(vals))


def body_mask():
    m = [[False] * W for _ in range(H)]

    def put(x, y):
        if 0 <= x < W and 0 <= y < H:
            m[y][x] = True

    # Four pairs of curved arms: half circles hanging from ARM_Y.
    for k in range(1, 5):
        r = k * SPACING
        for step in range(0, 1801):
            import math
            a = math.pi * step / 1800.0
            x = CX - 0.5 + r * math.cos(a)
            y = ARM_Y + r * math.sin(a) * 0.95
            for dx in (0, 1):
                put(int(round(x - 0.5)) + dx, int(round(y)))
                put(int(round(x - 0.5)) + dx, int(round(y)) + 1)
        # Cups on top of the arm ends.
        for side in (-1, 1):
            ex = CX - 1 + side * r if side > 0 else CX - r
            for x in range(ex - 1, ex + 3):
                put(x, ARM_Y - 1)
                put(x, ARM_Y)
    # The stem, from the shamash cup down to the base.
    top = ARM_Y - SHAMASH_LIFT
    for y in range(top, 57):
        put(CX - 1, y)
        put(CX, y)
    for x in range(CX - 3, CX + 3):
        put(x, top - 1)
        put(x, top)
    # A knot where the arms meet the stem, and a stepped base.
    for y in range(47, 50):
        for x in range(CX - 3, CX + 3):
            put(x, y)
    for y, half in ((57, 4), (58, 6), (59, 8), (60, 10), (61, 11)):
        for x in range(CX - half, CX + half):
            put(x, y)
    return m


def candle_xs():
    xs = []
    for k in range(-4, 5):
        if k == 0:
            xs.append((CX - 1, ARM_Y - SHAMASH_LIFT))
        else:
            r = abs(k) * SPACING
            ex = CX - 1 + r if k > 0 else CX - r
            xs.append((ex, ARM_Y))
    return xs


FLAMES = [
    # rows from the top of the flame down; '.' clear, r red, y yellow, w white
    [" .r. ", " ryr ", "rywyr", "rywyr", " ryr "],
    [" r.. ", " ryr ", " rywr", "rywyr", " ryr "],
]


def draw(frame):
    img = [[CLEAR] * W for _ in range(H)]
    m = body_mask()
    for y in range(H):
        for x in range(W):
            if not m[y][x]:
                continue
            left = x == 0 or not m[y][x - 1]
            right = x == W - 1 or not m[y][x + 1]
            up = y == 0 or not m[y - 1][x]
            down = y == H - 1 or not m[y + 1][x]
            if left or up:
                img[y][x] = PALE
            elif right or down:
                img[y][x] = DARK
            else:
                img[y][x] = GOLD
    # Outline around the body.
    out = [row[:] for row in img]
    for y in range(H):
        for x in range(W):
            if m[y][x]:
                continue
            if any(0 <= x + dx < W and 0 <= y + dy < H and m[y + dy][x + dx]
                   for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))):
                out[y][x] = OUTLINE
    img = out
    # Candles (white wax) and flames.
    for i, (x, cup) in enumerate(candle_xs()):
        for y in range(cup - 8, cup - 1):
            img[y][x] = WHITE
            img[y][x + 1] = WHITE if y < cup - 2 else PALE
            img[y][x - 1] = OUTLINE
            img[y][x + 2] = OUTLINE
        img[cup - 9][x] = DARK  # wick
        rows = FLAMES[(frame + i) % 2]
        fy = cup - 9 - len(rows)
        for dy, row in enumerate(rows):
            for dx, ch in enumerate(row):
                c = {"r": GOLD, "y": YELLOW, "w": WHITE}.get(ch)
                if c is not None:
                    img[fy + dy][x - 2 + dx] = c
    return img


def main():
    sheet = Image.new("P", (W, H * 2), 0)
    sheet.putpalette(palette())
    for f in range(2):
        img = draw(f)
        for y in range(H):
            for x in range(W):
                sheet.putpixel((x, y + f * H), img[y][x])
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    sheet.save(OUT)
    main_memorial()


# ---------------------------------------------------------------------------
# The October 7 memorial beside it: a stone (32x32) and a yellow ribbon post
# (16x32), in the same palette.
GREY_L, GREY, GREY_D = 9, 10, 11

RIBBON = [
    # 16 wide; o outline, y yellow, g gold shade, w white, p post, P post shade
    "................",
    "................",
    "....oo....oo....",
    "...oyyo..oyyo...",
    "..oyyyyooyyyyo..",
    "..oyyggyyggyyo..",
    "..oyyyyyyyyyyo..",
    "...oyyygyyyyo...",
    "....ooyyyyoo....",
    ".....oyggyo.....",
    "....oyyoyyyo....",
    "....oyyooyyo....",
    "...oyyo.ooyyo...",
    "...oyyoppoyyo...",
    "...oygopPoygo...",
    "...oyyopPooyo...",
    "....oyopPo.o....",
    ".....o.pPo......",
    ".......pPo......",
    "......opPo......",
    "......opPo......",
    "......opPo......",
    "......opPo......",
    "......opPo......",
    "......opPo......",
    "......opPo......",
    "......opPo......",
    "......opPo......",
    ".....oopPoo.....",
    "....oppppPPo....",
    "....oooooooo....",
    "................",
]


def ribbon_post():
    cmap = {"o": OUTLINE, "y": YELLOW, "g": GOLD, "w": WHITE, "p": OLIVE, "P": DARK}
    return [[cmap.get(ch, CLEAR) for ch in row] for row in RIBBON]


def memorial_stone():
    w, h = 32, 32
    img = [[CLEAR] * w for _ in range(h)]
    # A stone with a rounded top, on a low step.
    import math
    m = [[False] * w for _ in range(h)]
    for y in range(4, 27):
        for x in range(4, 28):
            if y < 12:
                cx, cy, r = 15.5, 12, 11.5
                if (x - cx) ** 2 + ((y - cy) * 1.25) ** 2 > r * r:
                    continue
            m[y][x] = True
    for y in range(h):
        for x in range(w):
            if m[y][x]:
                left = not m[y][x - 1]
                right = not m[y][x + 1]
                top = not m[y - 1][x]
                img[y][x] = GREY_L if (left or top) else GREY_D if (right or y == 26) else GREY
            elif any(0 <= x + dx < w and 0 <= y + dy < h and m[y + dy][x + dx]
                     for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))):
                img[y][x] = OUTLINE
    # The step under it.
    for y in range(27, 31):
        for x in range(2, 30):
            img[y][x] = OUTLINE if y in (27, 30) or x in (2, 29) else GREY_D if y == 29 else GREY
    # A yellow ribbon engraved on the face.
    face = [
        "...oooo...",
        "..oyyyyo..",
        ".oyo..oyo.",
        ".oyo..oyo.",
        ".oyo..oyo.",
        "..oyooyo..",
        "...oyyo...",
        "..oyyyyo..",
        ".oyyooyyo.",
        "oyyo..oyyo",
        "oyo....oyo",
        "oo......oo",
    ]
    for dy, row in enumerate(face):
        for dx, ch in enumerate(row):
            if ch == "y":
                img[5 + dy][11 + dx] = YELLOW
            elif ch == "o":
                img[5 + dy][11 + dx] = GOLD
    # Engraved lines for text.
    for y in (20, 23):
        for x in range(9, 23):
            img[y][x] = GREY_D
    # A small memorial candle on the step.
    for y in range(24, 27):
        img[y][24] = WHITE
        img[y][25] = WHITE
    img[23][24] = YELLOW
    img[22][24] = GOLD
    return img


def save(img, path):
    h, w = len(img), len(img[0])
    out = Image.new("P", (w, h), 0)
    out.putpalette(palette())
    for y in range(h):
        for x in range(w):
            out.putpixel((x, y), img[y][x])
    out.save(path)
    return out


def main_memorial():
    d = os.path.dirname(OUT)
    a = save(ribbon_post(), os.path.join(d, "ribbon_post.png"))
    b = save(memorial_stone(), os.path.join(d, "memorial_stone.png"))
    prev = Image.new("RGB", (64, 32), (115, 197, 164))
    prev.paste(b.convert("RGB"), (0, 0))
    prev.paste(a.convert("RGB"), (40, 0))
    prev.resize((64 * 8, 32 * 8), Image.NEAREST).save("/tmp/memorial_big.png")


if __name__ == "__main__":
    main()

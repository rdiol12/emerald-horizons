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
    main_nova()
    main_markers()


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


# ---------------------------------------------------------------------------
# The Nova festival memorial grove (tools/areas/nova.py): the concrete
# roadside shelter covered in posters, and the cloth of 40 butterflies, one
# for each person taken hostage from the festival.
SKY, BLUE, NAVY, STEEL = 2, 3, 4, 12


def grid_from(rows, cmap):
    w = max(len(r) for r in rows)
    return [[cmap.get(ch, CLEAR) for ch in row.ljust(w, ".")] for row in rows]


def anemone(img, x, y):
    """A red anemone with a dark heart, centred at x, y, on a short stem."""
    for dx, dy in ((0, -1), (-1, 0), (1, 0), (0, 1), (-1, -1), (1, -1), (-1, 1), (1, 1)):
        if 0 <= x + dx < len(img[0]) and 0 <= y + dy < len(img):
            img[y + dy][x + dx] = RED
    img[y][x] = OUTLINE
    for yy in range(y + 2, min(y + 4, len(img))):
        img[yy][x] = OLIVE


def shelter():
    w, h = 32, 32
    img = [[CLEAR] * w for _ in range(h)]
    for y in range(5, 30):
        for x in range(2, 30):
            edge = y in (5, 29) or x in (2, 29)
            img[y][x] = OUTLINE if edge else (GREY_L if y < 8 else GREY if x < 26 else GREY_D)
    for x in range(1, 31):          # the roof slab
        img[5][x] = OUTLINE
        img[6][x] = GREY_L
        img[7][x] = OUTLINE
    for y in range(17, 29):         # the doorway
        for x in range(12, 19):
            img[y][x] = OUTLINE if x in (12, 18) or y == 17 else NAVY
    posters = [(4, 10, WHITE), (9, 9, YELLOW), (20, 9, WHITE), (25, 10, RED), (4, 19, RED), (21, 19, YELLOW),
               (14, 10, SKY), (25, 20, WHITE)]
    for px, py, c in posters:
        for y in range(py, py + 6):
            for x in range(px, px + 4):
                if 2 < px and px + 3 < 29 and 7 < y < 29:
                    img[y][x] = OUTLINE if x in (px, px + 3) or y in (py, py + 5) else c
        if px + 3 < 29 and py + 2 < 29:
            img[py + 2][px + 1] = GREY_D  # a little picture on each poster
            img[py + 2][px + 2] = GREY_D
    return img


def butterfly_banner():
    """64x32: forty butterflies on a white cloth between two posts."""
    w, h = 64, 32
    img = [[CLEAR] * w for _ in range(h)]
    for y in range(1, 32):           # two posts
        for x in (0, 1, 62, 63):
            img[y][x] = OUTLINE if x in (0, 63) else OLIVE
    for y in range(3, 28):           # the cloth
        for x in range(2, 62):
            img[y][x] = OUTLINE if y in (3, 27) else WHITE
    colors = [RED, YELLOW, BLUE, GOLD, SKY, STEEL, RED, YELLOW, BLUE]
    shape = ["cc.cc", ".cdc.", "cc.cc"]
    for r in range(4):
        for c in range(10):
            bx, by = 3 + c * 6, 5 + r * 5 + (c % 2)
            col = colors[(r * 4 + c) % len(colors)]
            for dy, row in enumerate(shape):
                for dx, ch in enumerate(row):
                    if ch == "c":
                        img[by + dy][bx + dx] = col
                    elif ch == "d":
                        img[by + dy][bx + dx] = OUTLINE
    return img


def main_nova():
    d = os.path.dirname(OUT)
    parts = [save(shelter(), os.path.join(d, "nova_shelter.png")),
             save(butterfly_banner(), os.path.join(d, "nova_butterflies.png"))]
    prev = Image.new("RGB", (96, 32), (200, 170, 120))
    x = 0
    for im in parts:
        rgba = im.convert("RGBA")
        mask = Image.eval(im, lambda v: 255 if v else 0).convert("L")
        prev.paste(rgba.convert("RGB"), (x, 0), mask)
        x += im.size[0] + 8
    prev.resize((96 * 8, 32 * 8), Image.NEAREST).save("/tmp/nova_big.png")


# ---------------------------------------------------------------------------
# The grove's memorials, one per person (tools/areas/nova.py): a symbol of
# their faith on a small stone, with red anemones at its foot. A Star of
# David where the sources say the person was Jewish; a dove where no source
# says what their faith was.
def plinth(img):
    for y in range(24, 30):
        for x in range(9, 23):
            edge = y in (24, 29) or x in (9, 22)
            img[y][x] = OUTLINE if edge else (GREY_L if y == 25 else GREY if x < 20 else GREY_D)
    for x, y in ((6, 29), (10, 30), (21, 30), (25, 29)):
        anemone(img, x, y)


def star_marker():
    w = h = 32
    img = [[CLEAR] * w for _ in range(h)]
    import math
    cx, cy, r = 15.5, 12.5, 10.5
    def tri(rot):
        pts = [(cx + r * math.sin(rot + k * 2 * math.pi / 3), cy - r * math.cos(rot + k * 2 * math.pi / 3)) for k in range(3)]
        return pts
    def inside(px, py, pts):
        s = []
        for i in range(3):
            (x1, y1), (x2, y2) = pts[i], pts[(i + 1) % 3]
            s.append((x2 - x1) * (py - y1) - (y2 - y1) * (px - x1))
        return all(v >= 0 for v in s) or all(v <= 0 for v in s)
    up, down = tri(0), tri(math.pi)
    outer = [[False] * w for _ in range(h)]
    inner = [[False] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            px, py = x + .5, y + .5
            if inside(px, py, up) or inside(px, py, down):
                outer[y][x] = True
    # Two interlaced triangles: the band between each triangle and a
    # smaller one inside it.
    r2 = r - 3.4
    up2 = [(cx + r2 * math.sin(k * 2 * math.pi / 3), cy - r2 * math.cos(k * 2 * math.pi / 3)) for k in range(3)]
    dn2 = [(cx + r2 * math.sin(math.pi + k * 2 * math.pi / 3), cy - r2 * math.cos(math.pi + k * 2 * math.pi / 3)) for k in range(3)]
    for y in range(h):
        for x in range(w):
            px, py = x + .5, y + .5
            band = (inside(px, py, up) and not inside(px, py, up2)) or (inside(px, py, down) and not inside(px, py, dn2))
            outer[y][x] = band
    for y in range(h):
        for x in range(w):
            px, py = x + .5, y + .5
            hull = inside(px, py, up) or inside(px, py, down)
            middle = inside(px, py, up2) and inside(px, py, dn2)
            if outer[y][x]:
                img[y][x] = BLUE
            elif (not hull or middle) and any(0 <= x + dx < w and 0 <= y + dy < h and outer[y + dy][x + dx]
                                             for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))):
                img[y][x] = OUTLINE
    # light on the upper left edges
    for y in range(h):
        for x in range(w):
            if img[y][x] == BLUE and (img[y - 1][x] == OUTLINE or img[y][x - 1] == OUTLINE):
                img[y][x] = SKY
    for y in range(22, 24):
        for x in (15, 16):
            img[y][x] = GREY_D
    plinth(img)
    return img


DOVE = [
    "................................",
    "................................",
    "................................",
    "...................ooo..........",
    "..................owwwo.........",
    ".................owwwkwoo.......",
    ".................owwwwwwyol.l...",
    "...........oo....owwwwwoooll....",
    "..........owwo..owwwwwo.........",
    ".........owwwwoowwwwwwo.........",
    "........owwwwwwwwwwwwwo.........",
    ".......owwwwwwwwwwwwwwo.........",
    "......owwwwwwwwwwwwwwo..........",
    ".....owwwwwwwwwwwwwwo...........",
    "....owwwwwwwwwwwwwoo............",
    "...owwwwooowwwwwoo..............",
    "....ooo...owwwwo................",
    "...........oooo.................",
    "................................",
    "................................",
    "................................",
    "................................",
]


def dove_marker():
    img = grid_from(DOVE + ["." * 32] * 10, {"o": OUTLINE, "w": WHITE, "k": OUTLINE, "y": GOLD, "l": OLIVE})
    for y in range(20, 24):
        for x in (15, 16):
            img[y][x] = GREY_D
    plinth(img)
    return img


def main_markers():
    d = os.path.dirname(OUT)
    a = save(star_marker(), os.path.join(d, "nova_star.png"))
    b = save(dove_marker(), os.path.join(d, "nova_dove.png"))
    prev = Image.new("RGBA", (72, 32), (220, 200, 150, 255))
    for i, im in enumerate((a, b)):
        im.info["transparency"] = 0
        prev.alpha_composite(im.convert("RGBA"), (i * 40, 0))
    prev.resize((72 * 8, 32 * 8), Image.NEAREST).save("/tmp/markers.png")


if __name__ == "__main__":
    main()

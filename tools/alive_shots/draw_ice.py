#!/usr/bin/env python3
"""Paints the frozen-pond ice into free tiles of the General tileset and
adds two ice metatiles (behaviour MB_ICE) in free metatile slots.

Run from the repository root. Safe to run again: it rewrites the same slots.
Colours are palette 0 of the General tileset:
1 white, 2 (222,230,238), 3 (189,205,230), 4 (156,180,222), 9/10 sky blues.
"""
import struct
from PIL import Image

TILES = 'data/tilesets/primary/general/tiles.png'
METATILES = 'data/tilesets/primary/general/metatiles.bin'
ATTRS = 'data/tilesets/primary/general/metatile_attributes.bin'

# Blank tiles nothing in the General tileset (or the secondaries paired with
# it) uses, below the animated water tiles (416+).
ICE_TILES = [(1, 15, 26, 31), (42, 58, 167, 183)]
ICE_METATILES = [42, 92]  # empty, unused by any General map layout
MB_ICE = 0x20
PAL = 0

def base(x, y):
    # Blue-grey ice with a pale sheen running diagonally across it; the
    # bands wrap at 16 px so neighbouring blocks join up.
    d = (x + y) % 16
    if d in (3, 4, 5):
        return 2
    if d in (2, 6) and (x % 2 == 0):
        return 2
    if d in (11, 12) and (x + y // 2) % 3 == 0:
        return 4
    return 3

def shine(img, variant):
    # A short white glint, along the sheen.
    sx, sy = ((9, 1), (2, 9))[variant]
    for i in range(3):
        img[sy + i][sx - i] = 1
    img[sy + 1][sx - 2] = 2
    img[sy + 1][sx] = 2

def crack(img):
    # A thin crack, darker blue, lit along its lower edge.
    pts = [(0, 13), (4, 12), (7, 10), (8, 8), (11, 7), (15, 6)]
    for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
        steps = max(abs(x1 - x0), abs(y1 - y0))
        for t in range(steps + 1):
            x = x0 + (x1 - x0) * t // steps
            y = y0 + (y1 - y0) * t // steps
            img[y][x] = 4
            if y + 1 < 16 and img[y + 1][x] != 4:
                img[y + 1][x] = 1
    img[11][6] = 4; img[12][7] = 4  # a small branch

def metatile(variant):
    img = [[base(x, y) for x in range(16)] for y in range(16)]
    shine(img, variant)
    if variant == 1:
        crack(img)
    return img

def main():
    im = Image.open(TILES)
    px = im.load()
    for variant, tiles in enumerate(ICE_TILES):
        art = metatile(variant)
        for q, tile in enumerate(tiles):
            tx, ty = (tile % 16) * 8, (tile // 16) * 8
            ox, oy = (q % 2) * 8, (q // 2) * 8
            for y in range(8):
                for x in range(8):
                    px[tx + x, ty + y] = art[oy + y][ox + x]
    im.save(TILES)

    meta = bytearray(open(METATILES, 'rb').read())
    attrs = bytearray(open(ATTRS, 'rb').read())
    for variant, mt in enumerate(ICE_METATILES):
        entries = [t | (PAL << 12) for t in ICE_TILES[variant]] + [0, 0, 0, 0]
        struct.pack_into('<8H', meta, mt * 16, *entries)
        struct.pack_into('<H', attrs, mt * 2, MB_ICE)
    open(METATILES, 'wb').write(meta)
    open(ATTRS, 'wb').write(attrs)

if __name__ == '__main__':
    main()

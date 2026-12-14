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

# Smooth ice: the plain block is flat blue-grey with one sparkle; the
# cracked one adds a soft pale sheen and a hairline crack. Nothing crosses
# a block's edge, so blocks join without seams in any order.
PATCHES = (
    (),
    ((9.5, 4.0, 5.0, 1.6),),
)

def base(x, y, variant):
    for (cx, cy, rx, ry) in PATCHES[variant]:
        # Ellipses leaning down to the left, like light across a surface.
        u, v = (x - cx) + (y - cy) * 0.5, (y - cy)
        if (u / rx) ** 2 + (v / ry) ** 2 <= 1.0:
            return 2
    return 3

def shine(img, variant):
    if variant == 0:
        img[4][4] = 1  # a single sparkle; the rest is clear, flat ice
        return
    img[3][9] = 1
    img[3][10] = 1
    img[4][8] = 1

def crack(img):
    # A hairline, a little darker than the ice.
    for (x, y) in ((2, 13), (3, 13), (4, 12), (5, 12), (6, 11), (7, 10), (8, 10),
                   (9, 9), (10, 9), (11, 8), (12, 8), (7, 11), (6, 12)):
        img[y][x] = 4

def metatile(variant):
    img = [[base(x, y, variant) for x in range(16)] for y in range(16)]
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

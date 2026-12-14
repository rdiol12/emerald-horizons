#!/usr/bin/env python3
"""Draws graphics/alive/snow_cap.png: snow piling up on a head (src/alive_snowcap.c).

Five 16x8 frames, top to bottom: a dusting, a small pile, a big pile, a
snow bit for the burst when it is shaken off, and a raindrop. Sandstorm
dust uses the same frames with a sand palette (in alive_snowcap.c).
"""
import os
from PIL import Image

PAL = [(0, 197, 0), (82, 98, 131), (156, 180, 213), (213, 230, 246), (255, 255, 255)] + [(0, 0, 0)] * 11
_, O, S, L, W = range(5)

FRAMES = [
    # A dusting
    ["................",
     "................",
     "................",
     "................",
     "................",
     "......W..W......",
     "....W.LWWL.W....",
     "....LWLLWLWL....",],
    # A small pile
    ["................",
     "................",
     "................",
     "......OOOO......",
     ".....OWWWLO.....",
     "....OWWWWLLO....",
     "....OLWLLSLO....",
     ".....L.LS.L.....",],
    # A big pile
    ["................",
     "......OOOO......",
     "....OOWWWWOO....",
     "...OWWWWWWWLO...",
     "..OWWWWWWWLLLO..",
     "..OLWWWWWLLLSO..",
     "..OSLWLLLLSLSO..",
     "...S.L.SL.S.S...",],
    # A snow bit
    ["................",
     "................",
     ".......OO.......",
     "......OWLO......",
     ".....OWWWLO.....",
     "......OLSO......",
     ".......OO.......",
     "................",],
    # A raindrop
    ["................",
     "........O.......",
     ".......OLO......",
     ".......OWLO.....",
     "......OWLSO.....",
     "......OLSSO.....",
     ".......OOO......",
     "................",],
]

KEY = {".": 0, "O": O, "S": S, "L": L, "W": W}

img = Image.new("P", (16, 8 * len(FRAMES)))
img.putpalette([c for rgb in PAL for c in rgb])
for f, rows in enumerate(FRAMES):
    for y, row in enumerate(rows):
        assert len(row) == 16, (f, y)
        for x, ch in enumerate(row):
            img.putpixel((x, f * 8 + y), KEY[ch])
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
img.save(os.path.join(root, "graphics", "alive", "snow_cap.png"), transparency=0)

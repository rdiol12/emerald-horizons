#!/usr/bin/env python3
"""Turns photos of the people murdered at the Nova festival into the
portrait poles of the memorial grove (tools/areas/nova.py).

    python3 tools/menorah/nova_portraits.py [PHOTO_DIR]

PHOTO_DIR (default /mnt/project-files/nova_photos) holds the photos and a
credits.csv (name, age, file or saved_file, source or commons_file_url,
author, license). For each person it
draws a 32x32 pole: a small flag, a gold frame with their portrait (18x18)
and red anemones at the foot, all in one shared palette made for faces
(graphics/menorah/nova/nova_pole.pal).

Writes graphics/menorah/nova/pole_NN.png, tools/menorah/nova_people.json
(read by tools/areas/nova.py), docs/nova_credits.md, and the generated
headers that add one object graphic per person: the ids between the
NOVA_POLES markers in include/constants/event_objects.h, and
src/data/object_events/nova_poles_*.h.
"""
import csv, json, os, sys
import numpy as np
from PIL import Image, ImageEnhance, ImageOps

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SRC = sys.argv[1] if len(sys.argv) > 1 else "/mnt/project-files/nova_photos"
OUT = os.path.join(ROOT, "graphics", "menorah", "nova")

# The fixed colours; 9-15 are learned from the photos.
FIXED = [
    (115, 197, 164),  # 0 transparent
    (40, 36, 30),     # 1 outline
    (255, 255, 255),  # 2 white
    (56, 104, 190),   # 3 flag blue
    (232, 200, 120),  # 4 frame gold
    (200, 200, 205),  # 5 pole light
    (90, 90, 100),    # 6 pole dark
    (214, 40, 48),    # 7 anemone red
    (104, 128, 56),   # 8 leaf
]
N_LEARNED = 7
P = 18  # portrait size


def load_people():
    rows = list(csv.DictReader(open(os.path.join(SRC, "credits.csv"), encoding="utf-8")))
    people = []
    for r in rows:
        r = {k.strip().lower(): (v or "").strip() for k, v in r.items()}
        f = r.get("file") or r.get("saved_file") or ""
        path = os.path.join(SRC, f)
        if not f or not os.path.exists(path):
            print("skip (no photo):", r.get("name"))
            continue
        people.append({"name": r["name"], "age": r.get("age", ""), "file": f,
                       "source": r.get("source") or r.get("commons_file_url") or r.get("url", ""), "author": r.get("author", ""),
                       "license": r.get("license", "")})
    return people


# Hand-picked square crops (left, top, size in the original photo) around
# the face and shoulders, by name; other photos use the upper middle.
CROPS = {
    "Shani Louk": (140, 90, 460),
}


def crop(path, name=""):
    """A square portrait crop around the face and shoulders, made a little
    brighter and crisper for 18 pixels."""
    im = ImageOps.exif_transpose(Image.open(path)).convert("RGB")
    w, h = im.size
    if name in CROPS:
        x0, y0, s = CROPS[name]
    else:
        s = min(w, int(h * 0.8)) if h > w else min(w, h)
        x0 = (w - s) // 2
        y0 = int((h - s) * 0.15) if h > s else 0
    im = im.crop((x0, y0, x0 + s, y0 + s)).resize((P * 4, P * 4), Image.LANCZOS)
    im = ImageEnhance.Contrast(im).enhance(1.15)
    im = ImageEnhance.Sharpness(im).enhance(1.6)
    return im.resize((P, P), Image.LANCZOS)


def learn_palette(crops):
    px = np.concatenate([np.asarray(c, dtype=float).reshape(-1, 3) for c in crops])
    rng = np.random.default_rng(1)
    cent = px[rng.choice(len(px), N_LEARNED, replace=False)]
    for _ in range(40):
        d = ((px[:, None, :] - cent[None]) ** 2).sum(-1)
        lab = d.argmin(1)
        for k in range(N_LEARNED):
            if (lab == k).any():
                cent[k] = px[lab == k].mean(0)
    cent = sorted([tuple(int(round(v)) & ~7 for v in c) for c in cent], key=sum)
    return FIXED + cent


def quantize(im, pal):
    p = np.array(pal[1:], dtype=float)  # never the transparent colour
    a = np.asarray(im, dtype=float).reshape(-1, 3)
    # Floyd-Steinberg dithering, gently (half strength): faces stay soft.
    a = a.reshape(P, P, 3).copy()
    out = np.zeros((P, P), dtype=int)
    for y in range(P):
        for x in range(P):
            c = a[y, x]
            i = ((p - c) ** 2).sum(1).argmin()
            out[y, x] = i + 1
            err = (c - p[i]) * 0.5
            if x + 1 < P: a[y, x + 1] += err * 7 / 16
            if y + 1 < P:
                if x > 0: a[y + 1, x - 1] += err * 3 / 16
                a[y + 1, x] += err * 5 / 16
                if x + 1 < P: a[y + 1, x + 1] += err * 1 / 16
    return out


FLAG = [
    "ooooooooooooo",
    "oBBBBBBBBBBBo",
    "owwwwwBwwwwwo",
    "owwwBBwBBwwwo",
    "owwwwwBwwwwwo",
    "oBBBBBBBBBBBo",
    "ooooooooooooo",
]


def pole(portrait):
    img = np.zeros((32, 32), dtype=int)
    img[0:31, 15] = 5
    img[0:31, 16] = 6
    cm = {"o": 1, "w": 2, "B": 3}
    for dy, row in enumerate(FLAG):           # the flag, beside the top of the post
        for dx, ch in enumerate(row):
            img[dy, 17 + dx] = cm[ch]
    img[7:30, 4:28] = 1                       # the frame: outline, gold, photo
    img[8:29, 5:27] = 4
    img[10:10 + P, 7:7 + P] = portrait        # rows 10..27, cols 7..24
    img[9, 6:26] = 1; img[28, 6:26] = 1; img[9:29, 6] = 1; img[9:29, 25] = 1
    img[30:32, 14:18] = 1                     # the foot
    for x, y in ((9, 31), (12, 31), (20, 31), (23, 31)):  # anemones
        for dx, dy in ((0, -1), (-1, 0), (1, 0), (0, 1)):
            if 0 <= y + dy < 32:
                img[y + dy, x + dx] = 7
        img[y, x] = 1
    return img


def save_png(arr, pal, path):
    im = Image.fromarray(arr.astype(np.uint8), "P")
    flat = [v for c in pal for v in c]
    im.putpalette(flat + [0] * (768 - len(flat)))
    im.save(path)


def main():
    people = load_people()
    if not people:
        sys.exit("no photos found in " + SRC)
    os.makedirs(OUT, exist_ok=True)
    for f in os.listdir(OUT):            # poles of people no longer listed
        if f.startswith("pole_") and f.endswith(".png"):
            os.remove(os.path.join(OUT, f))
    crops = [crop(os.path.join(SRC, p["file"]), p["name"]) for p in people]
    pal = learn_palette(crops)
    with open(os.path.join(OUT, "nova_pole.pal"), "w") as f:
        f.write("JASC-PAL\r\n0100\r\n16\r\n" + "".join(f"{r} {g} {b}\r\n" for r, g, b in pal))
    sheet = Image.new("RGB", (36 * len(people), 32), FIXED[0])
    for i, (p, c) in enumerate(zip(people, crops)):
        p["id"] = f"{i + 1:02d}"
        arr = pole(quantize(c, pal))
        save_png(arr, pal, os.path.join(OUT, f"pole_{p['id']}.png"))
        sheet.paste(Image.open(os.path.join(OUT, f"pole_{p['id']}.png")).convert("RGB"), (i * 36, 0))
    sheet.resize((sheet.width * 4, 128), Image.NEAREST).save("/tmp/nova_portraits.png")
    json.dump([{k: p[k] for k in ("id", "name", "age")} for p in people],
              open(os.path.join(ROOT, "tools", "menorah", "nova_people.json"), "w"), indent=1, ensure_ascii=False)
    with open(os.path.join(ROOT, "docs", "nova_credits.md"), "w") as f:
        f.write("# Nova memorial grove: photo credits\n\nThe portraits on the memorial poles "
                "(tools/menorah/nova_portraits.py) are drawn from these photos.\n\n"
                "| Name | Photo | Author | License |\n|---|---|---|---|\n")
        for p in people:
            f.write(f"| {p['name']} | {p['source']} | {p['author']} | {p['license']} |\n")
    write_headers(people)
    print(len(people), "portraits")


def write_headers(people):
    gen = "// Generated by tools/menorah/nova_portraits.py; do not edit.\n"
    ids = [p["id"] for p in people]
    # The ids go straight into the enum (the assembler's enum reader can't
    # follow an #include), between the NOVA_POLES markers.
    h = os.path.join(ROOT, "include/constants/event_objects.h")
    s = open(h).read()
    a = s.index("    // NOVA_POLES_BEGIN\n") + len("    // NOVA_POLES_BEGIN\n")
    b = s.index("    // NOVA_POLES_END\n")
    s = s[:a] + "".join(f"    OBJ_EVENT_GFX_NOVA_POLE_{i},\n" for i in ids) + s[b:]
    open(h, "w").write(s)
    d = os.path.join(ROOT, "src/data/object_events")
    open(os.path.join(d, "nova_poles_gfx.h"), "w").write(
        gen + 'const u16 gObjectEventPal_NovaPole[] = INCGFX_U16("graphics/menorah/nova/nova_pole.pal", ".gbapal");\n'
        + "".join(f'const u32 gObjectEventPic_NovaPole{i}[] = INCGFX_U32("graphics/menorah/nova/pole_{i}.png", ".4bpp", "-mwidth 4 -mheight 4");\n' for i in ids))
    info = gen
    for i in ids:
        info += f'''
static const struct SpriteFrameImage sPicTable_NovaPole{i}[] = {{
    obj_frame_tiles(gObjectEventPic_NovaPole{i}),
}};

const struct ObjectEventGraphicsInfo gObjectEventGraphicsInfo_NovaPole{i} = {{
    .tileTag = TAG_NONE,
    .paletteTag = OBJ_EVENT_PAL_TAG_NOVA_POLE,
    .reflectionPaletteTag = OBJ_EVENT_PAL_TAG_NONE,
    .size = 512,
    .width = 32,
    .height = 32,
    .paletteSlot = PALSLOT_NPC_1,
    .shadowSize = SHADOW_SIZE_M,
    .inanimate = TRUE,
    .compressed = FALSE,
    .tracks = TRACKS_NONE,
    .oam = &gObjectEventBaseOam_32x32,
    .subspriteTables = sOamTables_32x32,
    .anims = sAnimTable_Inanimate,
    .images = sPicTable_NovaPole{i},
}};
'''
    open(os.path.join(d, "nova_poles_info.h"), "w").write(info)
    open(os.path.join(d, "nova_poles_extern.h"), "w").write(
        gen + "".join(f"extern const struct ObjectEventGraphicsInfo gObjectEventGraphicsInfo_NovaPole{i};\n" for i in ids))
    open(os.path.join(d, "nova_poles_pointers.h"), "w").write(
        gen + "".join(f"    [OBJ_EVENT_GFX_NOVA_POLE_{i}] = &gObjectEventGraphicsInfo_NovaPole{i},\n" for i in ids))


if __name__ == "__main__":
    main()

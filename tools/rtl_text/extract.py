#!/usr/bin/env python3
"""Writes translations/en/<group>.json: every English string the built ROM shows,
grouped by the source file it comes from, with a length limit where the game
stores the text in a fixed-size buffer.

Run after `make` (it keeps only text that is really in pokeemerald.gba):
    python3 tools/rtl_text/extract.py
"""
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(__file__))
import gametext as G  # noqa: E402

# (group prefix, field before the string, limit in letters)
LIMITS = [
    ('srcdata/pokemon/', 'speciesName', 10),
    ('srcdata/pokemon/', 'categoryName', 12),
    ('srcdata/moves_info', 'name', 16),
    ('srcdata/items', 'name', 18),
    ('srcdata/items', 'pluralName', 20),
    ('srcdata/abilities', 'name', 16),
    ('srcdata/trainers', 'trainerName', 10),
    ('srcdata/types_info', 'name', 8),
    ('srcdata/region_map/region_map_entries', 'name', 16),
    ('src/pokemon', 'name', 7),
    ('srcdata/decoration/header', 'name', 16),
]


def field_of(text, pos):
    m = re.search(r'\.(\w+)\s*=\s*$', text[max(0, pos - 60):pos])
    return m.group(1) if m else None


def main():
    groups = G.collect()
    groups = G.in_rom_filter(groups)
    # find the field each C string is assigned to
    fields = {}
    for f in G.iter_source_files():
        if not f.endswith(('.c', '.h')):
            continue
        text = open(f, encoding='utf-8', errors='replace').read()
        for m in G.RE_C.finditer(text):
            s = ''.join(re.findall(r'"((?:[^"\\\n]|\\.)*)"', m.group(1)))
            fld = field_of(text, m.start())
            if fld and s not in fields:
                fields[s] = fld
    outdir = os.path.join(G.ROOT, 'translations', 'en')
    os.makedirs(outdir, exist_ok=True)
    total = 0
    sizes = {}
    for g, strs in sorted(groups.items()):
        entries = []
        for s in strs:
            e = {'en': s}
            fld = fields.get(s)
            for prefix, want, lim in LIMITS:
                if g.startswith(prefix) and fld == want:
                    e['max'] = lim
            entries.append(e)
            total += len(s)
        path = os.path.join(outdir, g + '.json')
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w', encoding='utf-8') as fp:
            json.dump(entries, fp, ensure_ascii=False, indent=0)
            fp.write('\n')
        sizes[g] = sum(len(s) for s in strs)
    print('%d groups, %d strings, %d characters' % (len(groups), sum(len(v) for v in groups.values()), total))
    return sizes


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Builds the translation tables the game reads at run time (src/rtl_text.c).

    python3 tools/rtl_text/build_tables.py build/rtl_text/rtl_tables.h

For every English string that has a Hebrew or Arabic translation it stores the
FNV-1a hash of the English bytes (sorted, shared by both languages) and, per
language, where the translation is. Short translations are stored as plain
text, so a pointer to them stays valid (names). Longer ones are Huffman coded
per language and decoded into a small ring of buffers when looked up.

Translations whose English has line breaks are re-wrapped here to the width of
the English text, so translators only mark new text boxes with \\p.
It also writes the Arabic shaping tables (glyph of each letter form)."""
import glob
import heapq
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(__file__))
import gametext as G  # noqa: E402
import rtl_letters as R  # noqa: E402

LANGS = ['he', 'ar']
PLAIN_MAX = 24          # bytes (without EOS) kept uncompressed
MAX_TEXT = 900          # gStringVar4 is 1000 bytes
EOS = 0xFF
NEWLINE, SCROLL, CLEAR = 0xFE, 0xFA, 0xFB

# Estimated pixel widths of placeholders, for wrapping
PLACEHOLDER_WIDTH = {
    0x01: 42,  # PLAYER
    0x02: 60, 0x03: 60, 0x04: 60,  # STR_VAR_1..3
    0x06: 42,  # RIVAL
}


def latin_widths():
    src = open(os.path.join(G.ROOT, 'src', 'fonts.c')).read()
    m = re.search(r'gFontNormalLatinGlyphWidths\[\]\s*=\s*\{([^}]*)\}', src)
    return [int(x) for x in re.findall(r'\d+', m.group(1))]


def rtl_widths():
    src = open(os.path.join(G.ROOT, 'src', 'data', 'text', 'rtl_glyph_widths.h')).read()
    body = src[src.index('{') + 1:src.index('};')]
    return [int(line.split(',')[0]) for line in body.splitlines() if line.strip() and line.strip()[0].isdigit()]


class Shaper:
    """Same Arabic shaping as src/rtl_text.c, used here only to measure text."""

    def __init__(self):
        self.glyphs = R.glyph_list()
        self.index = {k: i for i, (k, _) in enumerate(self.glyphs)}
        self.byte_letter = {}
        for c, b in zip(R.HEBREW, R.HEBREW_BYTES):
            self.byte_letter[b] = ('he', c)
        for c, b in zip(R.ARABIC, R.ARABIC_BYTES):
            self.byte_letter[b] = ('ar', c)
        forms, _ = R.arabic_forms()
        self.forms = forms

    def joins_left(self, b):
        k = self.byte_letter.get(b)
        return k is not None and k[0] == 'ar' and 'initial' in self.forms.get(k[1], {})

    def joins_right(self, b):
        k = self.byte_letter.get(b)
        return k is not None and k[0] == 'ar' and 'final' in self.forms.get(k[1], {})

    def form_index(self, letter, form):
        f = self.forms.get(letter, {})
        if form not in f:
            form = {'medial': 'final', 'initial': 'isolated'}.get(form, 'isolated')
        if form not in f:
            form = 'isolated'
        return self.index[('ar', letter, form)]

    def glyph_ids(self, data):
        """Glyph sheet indices for a run of letter bytes (None for non-RTL bytes)."""
        out = []
        i = 0
        while i < len(data):
            b = data[i]
            k = self.byte_letter.get(b)
            if k is None:
                out.append(None)
                i += 1
                continue
            if k[0] == 'he':
                out.append(self.index[('he', k[1])])
                i += 1
                continue
            prev_joins = i > 0 and self.joins_left(data[i - 1]) and self.joins_right(b)
            nxt = data[i + 1] if i + 1 < len(data) else None
            if k[1] == 'ل' and nxt is not None and self.byte_letter.get(nxt, ('', '-'))[1] in ('آ', 'أ', 'إ', 'ا'):
                alef = self.byte_letter[nxt][1]
                out.append(self.index[('lamalef', alef, 'final' if prev_joins else 'isolated')])
                out.append('skip')
                i += 2
                continue
            next_joins = nxt is not None and self.joins_left(b) and self.joins_right(nxt)
            form = 'medial' if prev_joins and next_joins else 'final' if prev_joins else 'initial' if next_joins else 'isolated'
            out.append(self.form_index(k[1], form))
            i += 1
        return out


class Measure:
    def __init__(self):
        self.latin = latin_widths()
        self.rtl = rtl_widths()
        self.shaper = Shaper()

    def tokens(self, b):
        """Split encoded bytes into (bytes, kind) tokens; kind: 'char', 'space', 'break', 'ctrl', 'ph'."""
        i = 0
        out = []
        while i < len(b):
            c = b[i]
            if c in (NEWLINE, SCROLL, CLEAR):
                out.append((b[i:i + 1], 'break'))
                i += 1
            elif c == 0xFD:
                out.append((b[i:i + 2], 'ph'))
                i += 2
            elif c in (0xF7, 0xF8, 0xF9):
                out.append((b[i:i + 2], 'char'))
                i += 2
            elif c == 0xFC:
                n = ext_ctrl_len(b[i + 1])
                out.append((b[i:i + 2 + n], 'ctrl'))
                i += 2 + n
            elif c == 0x00:
                out.append((b[i:i + 1], 'space'))
                i += 1
            else:
                out.append((b[i:i + 1], 'char'))
                i += 1
        return out

    def width(self, toks):
        w = 0
        letters = bytes(t[0][0] for t in toks if t[1] == 'char' and len(t[0]) == 1)
        ids = iter(self.shaper.glyph_ids(letters))
        for t, kind in toks:
            if kind == 'ph':
                w += PLACEHOLDER_WIDTH.get(t[1], 50)
            elif kind == 'space':
                w += self.latin[0]
            elif kind == 'char':
                if len(t) == 1:
                    g = next(ids)
                    if g is None:
                        w += self.latin[t[0]]
                    elif g != 'skip':
                        w += self.rtl[g]
                else:
                    w += 8
        return w

    def line_widths(self, b):
        lines, cur = [], []
        for t in self.tokens(b):
            if t[1] == 'break':
                lines.append(cur)
                cur = []
            else:
                cur.append(t)
        lines.append(cur)
        return [self.width(l) for l in lines]


def ext_ctrl_len(code):
    """Argument bytes after FC <code> (see GetStringWidth / StringExpandPlaceholders)."""
    if code in (0x07, 0x09, 0x0A, 0x0F, 0x15, 0x16, 0x17, 0x18):
        return 0
    if code in (0x04, 0x1C):
        return 3
    if code in (0x0B, 0x10):
        return 2
    return 1


def rewrap(m, en_b, tr_b):
    """Re-break tr_b to the English text's width. Keeps the translator's \\p."""
    if not any(x in en_b for x in (NEWLINE, SCROLL, CLEAR)):
        return tr_b, 0
    width = max(m.line_widths(en_b))
    width = max(width, 100)
    message = SCROLL in en_b or CLEAR in en_b
    en_lines = en_b.count(NEWLINE) + 1
    boxes = tr_b.split(bytes([CLEAR]))
    out_boxes = []
    total_lines = 0
    for box in boxes:
        toks = [t for t in m.tokens(box)]
        # line breaks inside a box become spaces
        words, cur = [], []
        for t in toks:
            if t[1] in ('space', 'break'):
                if cur:
                    words.append(cur)
                cur = []
            else:
                cur.append(t)
        if cur:
            words.append(cur)
        space_w = m.latin[0]
        lines, line, lw = [], [], 0
        for wd in words:
            ww = m.width(wd)
            if line and lw + space_w + ww > width:
                lines.append(line)
                line, lw = [wd], ww
            else:
                lw = lw + (space_w if line else 0) + ww
                line.append(wd)
        if line or not lines:
            lines.append(line)
        enc_lines = [b'\x00'.join(b''.join(t[0] for t in wd) for wd in ln) for ln in lines]
        total_lines += len(enc_lines)
        res = enc_lines[0]
        for i, l in enumerate(enc_lines[1:]):
            res += bytes([NEWLINE if (i == 0 or not message) else SCROLL]) + l
        out_boxes.append(res)
    over = 0 if message else max(0, total_lines - en_lines)
    return bytes([CLEAR]).join(out_boxes), over


def huffman_code(freq):
    """Canonical Huffman code lengths (max 16) for symbols with freq > 0."""
    heap = [(f, i, [s]) for i, (s, f) in enumerate(sorted(freq.items())) if f > 0]
    heapq.heapify(heap)
    depth = {s: 0 for _, _, (s,) in heap}
    if len(heap) == 1:
        return {heap[0][2][0]: 1}
    n = len(heap)
    while len(heap) > 1:
        f1, _, s1 = heapq.heappop(heap)
        f2, _, s2 = heapq.heappop(heap)
        for s in s1 + s2:
            depth[s] += 1
        n += 1
        heapq.heappush(heap, (f1 + f2, n, s1 + s2))
    if max(depth.values()) > 16:
        # flatten rare symbols: crude but fine for our alphabet
        return huffman_code({s: max(f, sum(freq.values()) // 30000 + 1) for s, f in freq.items()})
    return depth


def canonical(lengths):
    syms = sorted(lengths, key=lambda s: (lengths[s], s))
    codes = {}
    code = 0
    prev = 0
    for s in syms:
        code <<= lengths[s] - prev
        prev = lengths[s]
        codes[s] = (code, lengths[s])
        code += 1
    counts = [0] * 17
    for s in syms:
        counts[lengths[s]] += 1
    return codes, counts, syms


def load_lang(lang):
    out = {}
    base = os.path.join(G.ROOT, 'translations', lang)
    for p in sorted(glob.glob(os.path.join(base, '**', '*.json'), recursive=True)):
        try:
            d = json.load(open(p, encoding='utf-8'))
        except ValueError as e:
            print('warning: skipping %s: %s' % (p, e), file=sys.stderr)
            continue
        if isinstance(d, dict):
            for k, v in d.items():
                if isinstance(v, str) and v.strip():
                    out[k] = v
    return out


def c_array(name, ctype, values, per_line=24):
    lines = ['static const %s %s[] = {' % (ctype, name)]
    vals = list(values)
    if not vals:
        vals = [0]
    for i in range(0, len(vals), per_line):
        lines.append(','.join(str(v) for v in vals[i:i + per_line]) + ',')
    lines.append('};')
    return '\n'.join(lines)


def main():
    out_path = sys.argv[1]
    cm = G.Charmap()
    m = Measure()
    by_hash = {}       # hash -> english bytes
    per_lang = {}      # lang -> {hash: encoded translation}
    warnings = 0
    for lang in LANGS:
        tr = load_lang(lang)
        enc = {}
        for en, t in tr.items():
            try:
                en_b = cm.encode(en)
                t_b = cm.encode(t)
            except (KeyError, ValueError, IndexError) as e:
                warnings += 1
                if warnings < 40:
                    print('warning: %s: cannot encode %r: %s' % (lang, t[:50], e), file=sys.stderr)
                continue
            h = G.text_hash(en_b)
            if h in by_hash and by_hash[h] != en_b:
                sys.exit('error: hash collision between %r and another English string' % en)
            by_hash[h] = en_b
            t_b, over = rewrap(m, en_b, t_b)
            if len(t_b) > MAX_TEXT:
                warnings += 1
                print('warning: %s: translation too long (%d bytes): %r' % (lang, len(t_b), t[:50]), file=sys.stderr)
                continue
            enc[h] = t_b
        per_lang[lang] = enc
    hashes = sorted(by_hash)
    parts = ['// Generated by tools/rtl_text/build_tables.py. Do not edit.',
             '#define RTL_NUM_KEYS %d' % len(hashes),
             c_array('sRtlKeyHashes', 'u32', hashes, 8)]
    sizes = {}
    for lang in LANGS:
        enc = per_lang[lang]
        freq = {}
        for h, b in enc.items():
            if len(b) > PLAIN_MAX:
                for x in b + bytes([EOS]):
                    freq[x] = freq.get(x, 0) + 1
        if not freq:
            freq = {EOS: 1}
        codes, counts, syms = canonical(huffman_code(freq))
        plain = bytearray()
        bits = bytearray()
        offsets = []
        for h in hashes:
            b = enc.get(h)
            if b is None:
                offsets.append(0xFFFFFFFF)
            elif len(b) <= PLAIN_MAX:
                offsets.append(len(plain))
                plain += b + bytes([EOS])
            else:
                offsets.append(0x80000000 | len(bits))
                acc, n = 0, 0
                for x in b + bytes([EOS]):
                    code, ln = codes[x]
                    acc = (acc << ln) | code
                    n += ln
                    while n >= 8:
                        n -= 8
                        bits.append((acc >> n) & 0xFF)
                    acc &= (1 << n) - 1
                if n:
                    bits.append((acc << (8 - n)) & 0xFF)
        L = lang.capitalize()
        parts.append(c_array('sRtlOffsets%s' % L, 'u32', offsets, 8))
        parts.append(c_array('sRtlPlain%s' % L, 'u8', plain))
        parts.append(c_array('sRtlBits%s' % L, 'u8', bits))
        parts.append(c_array('sRtlHuffCounts%s' % L, 'u16', counts))
        parts.append(c_array('sRtlHuffSymbols%s' % L, 'u8', syms))
        sizes[lang] = (len(enc), len(plain) + len(bits) + 4 * len(hashes))
    # Arabic shaping: per charmap byte, glyph index of each form (0xFF = none)
    sh = Shaper()
    forms, lig = R.arabic_forms()
    glyph_of_byte = [0xFF] * 256
    shape = []
    for c, b in zip(R.HEBREW, R.HEBREW_BYTES):
        glyph_of_byte[b] = sh.index[('he', c)]
    joinflags = [0] * 256
    for c, b in zip(R.ARABIC, R.ARABIC_BYTES):
        f = forms.get(c, {})
        glyph_of_byte[b] = sh.index[('ar', c, 'isolated')]
        joinflags[b] = (1 if 'final' in f else 0) | (2 if 'initial' in f else 0) | 4
    for b in range(256):
        if joinflags[b] & 4:
            letter = R.ARABIC[R.ARABIC_BYTES.index(b)]
            shape += [sh.form_index(letter, fm) for fm in R.FORMS]
        else:
            shape += [0xFF] * 4
    lam = R.ARABIC_BYTES[R.ARABIC.index('ل')]
    lamalef = [0xFF] * 512
    for alef in 'آأإا':
        ab = R.ARABIC_BYTES[R.ARABIC.index(alef)]
        lamalef[ab * 2] = sh.index[('lamalef', alef, 'isolated')]
        lamalef[ab * 2 + 1] = sh.index[('lamalef', alef, 'final')]
    parts.append('#define RTL_CHAR_LAM 0x%02X' % lam)
    parts.append(c_array('sRtlGlyphOfByte', 'u8', glyph_of_byte, 16))
    parts.append('// flags: 1 joins the letter before, 2 joins the letter after, 4 Arabic')
    parts.append(c_array('sRtlJoinFlags', 'u8', joinflags, 16))
    parts.append('// glyph per byte * 4 + form (isolated, final, initial, medial)')
    parts.append(c_array('sRtlShapeForms', 'u8', shape, 16))
    parts.append(c_array('sRtlLamAlef', 'u8', lamalef, 16))
    os.makedirs(os.path.dirname(out_path) or '.', exist_ok=True)
    tmp = out_path + '.tmp'
    with open(tmp, 'w') as f:
        f.write('\n'.join(parts) + '\n')
    os.replace(tmp, out_path)
    for lang in LANGS:
        print('rtl_text: %s %d strings, %d KB' % (lang, sizes[lang][0], sizes[lang][1] // 1024))


if __name__ == '__main__':
    main()

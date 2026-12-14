"""Finds the game's English text in the source and encodes it the way
tools/preproc does, so a translation can be keyed by a hash of the English bytes."""
import glob
import os
import re

ROOT = os.path.normpath(os.path.join(os.path.dirname(__file__), '..', '..'))

# Files whose text never reaches a player
SKIP_FILES = {
    'src/debug.c', 'src/battle_debug.c', 'src/pokemon_sprite_visualizer.c',
}
SKIP_DIRS = ('test/', 'src/data/battle_frontier/battle_tent', )


class Charmap:
    def __init__(self, path=os.path.join(ROOT, 'charmap.txt')):
        self.chars = {}
        self.escapes = {}
        self.consts = {}
        for line in open(path, encoding='utf-8'):
            line = line.split('@')[0].rstrip() if not line.lstrip().startswith("'@'") else line.rstrip()
            if '=' not in line:
                continue
            lhs, rhs = line.rsplit('=', 1)
            lhs = lhs.strip()
            try:
                val = bytes(int(x, 16) for x in rhs.split())
            except ValueError:
                continue
            if lhs.startswith("'") and lhs.endswith("'"):
                body = lhs[1:-1]
                if body.startswith('\\') and len(body) == 2:
                    if body[1] in "'\"\\":
                        self.chars[body[1]] = val
                    else:
                        self.escapes[body[1]] = val
                else:
                    self.chars[body] = val
            else:
                self.consts[lhs] = val

    def encode(self, s):
        """Bytes for the inside of a string literal, without the terminator."""
        out = bytearray()
        i = 0
        while i < len(s):
            c = s[i]
            if c == '{':
                j = s.index('}', i)
                for tok in s[i + 1:j].split():
                    if re.match(r'^(0x[0-9A-Fa-f]+|\d+)$', tok):
                        v = int(tok, 0)
                        out += bytes([v & 0xFF]) if v < 0x100 else bytes([v & 0xFF, v >> 8])
                    else:
                        out += self.consts[tok]
                i = j + 1
            elif c == '\\':
                e = s[i + 1]
                if e in '"\\':
                    out += self.chars[e]
                else:
                    out += self.escapes[e]
                i += 2
            else:
                out += self.chars[c]
                i += 1
        return bytes(out)


def text_hash(b):
    """FNV-1a over the bytes up to (not including) EOS. Must match src/rtl_text.c."""
    h = 0x811C9DC5
    for x in b:
        h ^= x
        h = (h * 0x01000193) & 0xFFFFFFFF
    return h


STR_C = r'"(?:[^"\\\n]|\\.)*"'
RE_C = re.compile(r'(?<![A-Za-z0-9_])(?:_|COMPOUND_STRING)\(\s*((?:' + STR_C + r'\s*)+)\)')
RE_ASM = re.compile(r'^\s*\.string\s+"((?:[^"\\]|\\.)*)"', re.M)


def has_words(s):
    t = re.sub(r'\{[^}]*\}', '', s)
    t = re.sub(r'\\.', '', t)
    return re.search(r'[A-Za-z]{2,}', t) is not None


def group_for(path):
    rel = os.path.relpath(path, ROOT).replace(os.sep, '/')
    if rel.startswith('data/maps/'):
        return 'maps/' + rel.split('/')[2]
    if rel.startswith('data/'):
        return 'data/' + os.path.splitext(rel[5:])[0]
    if rel.startswith('src/data/'):
        parts = rel[9:].split('/')
        if parts[0] == 'pokemon' and len(parts) > 2 and parts[1] == 'species_info':
            return 'srcdata/pokemon/' + os.path.splitext(parts[2])[0]
        if parts[0] == 'pokemon' and len(parts) > 2:
            return 'srcdata/pokemon/' + parts[1]
        return 'srcdata/' + os.path.splitext('/'.join(parts))[0]
    return os.path.splitext(rel)[0]


def iter_source_files():
    pats = ['data/**/*.inc', 'data/**/*.s', 'src/**/*.c', 'src/**/*.h', 'include/**/*.h']
    seen = set()
    for p in pats:
        for f in sorted(glob.glob(os.path.join(ROOT, p), recursive=True)):
            rel = os.path.relpath(f, ROOT).replace(os.sep, '/')
            if rel in seen or rel in SKIP_FILES or rel.startswith(SKIP_DIRS):
                continue
            seen.add(rel)
            yield f


def strings_in_file(path):
    """English strings as written in the source (escapes kept, no terminator)."""
    text = open(path, encoding='utf-8', errors='replace').read()
    out = []
    if path.endswith(('.c', '.h')):
        # drop // and /* */ comments that are not inside strings, roughly
        for m in RE_C.finditer(text):
            parts = re.findall(r'"((?:[^"\\\n]|\\.)*)"', m.group(1))
            out.append(''.join(parts))
    else:
        cur = None
        for m in RE_ASM.finditer(text):
            body = m.group(1)
            cur = body if cur is None else cur + body
            if cur.endswith('$'):
                out.append(cur[:-1])
                cur = None
        if cur:
            out.append(cur)
    return out


def collect():
    """{group: [english strings, unique, in source order]}"""
    groups = {}
    seen_global = set()
    for f in iter_source_files():
        g = group_for(f)
        for s in strings_in_file(f):
            if not has_words(s) or s in seen_global:
                continue
            seen_global.add(s)
            groups.setdefault(g, []).append(s)
    return groups


def in_rom_filter(groups, rom_path=os.path.join(ROOT, 'pokeemerald.gba'), charmap=None):
    """Keeps only strings that are really in the built ROM (drops FRLG-only and
    unused text). An English string is in the ROM if its bytes plus EOS are."""
    cm = charmap or Charmap()
    rom = open(rom_path, 'rb').read()
    index = {}
    pos = rom.find(b'\xff')
    while pos != -1:
        if pos >= 6:
            index.setdefault(rom[pos - 6:pos], []).append(pos)
        pos = rom.find(b'\xff', pos + 1)
    out = {}
    for g, strs in groups.items():
        keep = []
        for s in strs:
            b = cm.encode(s)
            if len(b) < 6:
                if rom.find(b + b'\xff') != -1:
                    keep.append(s)
                continue
            for p in index.get(b[-6:], ()):
                if rom[p - len(b):p] == b:
                    keep.append(s)
                    break
        if keep:
            out[g] = keep
    return out

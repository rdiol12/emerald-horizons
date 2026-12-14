"""Shared tables for Hebrew and Arabic text: the charmap byte of every letter,
and the order of glyphs in graphics/fonts/rtl_*.png.

Each Hebrew letter and each Arabic base letter has one byte in charmap.txt, so a
name typed or translated in either script costs one byte a letter, like Latin.
The Arabic contextual forms (initial, medial, final) exist only in the glyph
sheet: the text printer picks them while it draws (src/rtl_text.c)."""
import unicodedata

# Hebrew: U+05D0..U+05EA (27 letters, finals included), bytes 0x87..0x9F then 0x7D, 0x7E
HEBREW = [chr(c) for c in range(0x5D0, 0x5EB)]
HEBREW_BYTES = list(range(0x87, 0xA0)) + [0x7D, 0x7E]

# Arabic base letters (logical), then punctuation
ARABIC = list('ءآأؤإئابةتثجحخدذرزسشصضطظعغفقكلمنهوىي') + ['،', '؟', '؛']
ARABIC_BYTES = list(range(0x3B, 0x51)) + list(range(0x5E, 0x68)) + list(range(0x69, 0x6F)) + [0x70]
assert len(HEBREW) == len(HEBREW_BYTES) == 27
assert len(ARABIC) == len(ARABIC_BYTES) == 39

FORMS = ('isolated', 'final', 'initial', 'medial')


def arabic_forms():
    """{base letter: {form: presentation codepoint}} and lam-alef ligatures."""
    forms = {}
    ligatures = {}
    for cp in range(0xFE70, 0xFEFD):
        d = unicodedata.decomposition(chr(cp))
        if not d.startswith('<'):
            continue
        tag, *rest = d.split()
        tag = tag.strip('<>')
        chars = ''.join(chr(int(x, 16)) for x in rest)
        if tag not in FORMS:
            continue
        if len(chars) == 1:
            forms.setdefault(chars, {})[tag] = cp
        elif len(chars) == 2 and chars[0] == 'ل':
            ligatures.setdefault(chars[1], {})[tag] = cp
    return forms, ligatures


def glyph_list():
    """Every glyph in sheet order: (key, codepoint). Keys are what the C tables use."""
    forms, ligatures = arabic_forms()
    out = []
    for h in HEBREW:
        out.append((('he', h), ord(h)))
    for a in ARABIC:
        f = forms.get(a, {})
        if not f:
            out.append((('ar', a, 'isolated'), ord(a)))
            continue
        for form in FORMS:
            if form in f:
                out.append((('ar', a, form), f[form]))
    for alef in 'آأإا':
        for form in ('isolated', 'final'):
            out.append((('lamalef', alef, form), ligatures[alef][form]))
    return out


def joins_left(letter):
    """Dual-joining letters connect to the letter after them (an initial form exists)."""
    forms, _ = arabic_forms()
    return 'initial' in forms.get(letter, {})


def joins_right(letter):
    forms, _ = arabic_forms()
    return 'final' in forms.get(letter, {})

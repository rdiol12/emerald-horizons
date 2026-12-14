#!/usr/bin/env python3
"""Checks translation files against the English ones.

    python3 tools/rtl_text/check.py he maps/LittlerootTown srcdata/items ...
    python3 tools/rtl_text/check.py he --all

For each group it reports: strings not translated yet, keys that are not in the
English file, characters the game cannot show, {PLACEHOLDERS} that went
missing or appeared, and names longer than their limit. Exit code 1 on errors."""
import collections
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(__file__))
import gametext as G  # noqa: E402

LANG_LETTERS = {'he': re.compile('[א-ת]'), 'ar': re.compile('[ء-ي]')}


def braces(s):
    return collections.Counter(re.findall(r'\{[^}]*\}', s))


def load_translations(lang, group):
    """The group's translations, merged from <group>.json and <group>@N.json parts."""
    import glob
    base = os.path.join(G.ROOT, 'translations', lang, group)
    tr = {}
    found = False
    for p in [base + '.json'] + sorted(glob.glob(glob.escape(base) + '@*.json')):
        if os.path.exists(p):
            found = True
            tr.update(json.load(open(p, encoding='utf-8')))
    return tr if found else None


def check_entry(cm, lang, group, e, t):
    s = e['en']
    errors = []
    try:
        b = cm.encode(t)
    except KeyError as ex:
        return ['%s: character the game cannot show %s in %r' % (group, ex, t[:70])]
    except ValueError:
        return ['%s: unclosed {brace} in %r' % (group, t[:70])]
    skip = ('{COLOR', '{SHADOW', '{HIGHLIGHT', '{PAUSE', '{FONT')
    need = {k: v for k, v in braces(s).items() if not k.startswith(skip)}
    have = {k: v for k, v in braces(t).items() if not k.startswith(skip)}
    if need != have:
        errors.append('%s: placeholders differ: %r -> %r' % (group, s[:60], t[:60]))
    if 'max' in e and len(b) > e['max']:
        errors.append('%s: %r is %d letters, the limit is %d' % (group, t, len(b), e['max']))
    if not LANG_LETTERS[lang].search(t) and re.search('[a-z]{3}', re.sub(r'\{[^}]*\}', '', s)):
        errors.append('%s: no %s letters in %r (left in English?)' % (group, lang, t[:60]))
    return errors


def check_file(cm, lang, group, file, keys):
    """Checks the given keys of one translation file."""
    en = {e['en']: e for e in json.load(open(os.path.join(G.ROOT, 'translations', 'en', group + '.json'), encoding='utf-8'))}
    tr = json.load(open(os.path.join(G.ROOT, 'translations', lang, file + '.json'), encoding='utf-8'))
    errors = []
    for k in keys:
        if k in en and tr.get(k):
            errors += check_entry(cm, lang, group, en[k], tr[k])
    return errors


def check_group(cm, lang, group, verbose=True):
    en = json.load(open(os.path.join(G.ROOT, 'translations', 'en', group + '.json'), encoding='utf-8'))
    try:
        tr = load_translations(lang, group)
    except ValueError as e:
        return len(en), 0, ['%s: bad JSON: %s' % (group, e)]
    if tr is None:
        return len(en), 0, ['%s: no file yet' % group]
    errors = []
    by_en = {e['en']: e for e in en}
    for k in tr:
        if k not in by_en:
            errors.append('%s: key is not an English string of this group: %r' % (group, k[:70]))
    missing = 0
    for e in en:
        t = tr.get(e['en'])
        if not t:
            missing += 1
            continue
        errors += check_entry(cm, lang, group, e, t)
    return len(en), len(en) - missing, errors


def main():
    lang = sys.argv[1]
    groups = sys.argv[2:]
    if groups == ['--all']:
        base = os.path.join(G.ROOT, 'translations', 'en')
        groups = sorted(os.path.relpath(os.path.join(d, f), base)[:-5]
                        for d, _, fs in os.walk(base) for f in fs if f.endswith('.json'))
    cm = G.Charmap()
    tot = done = 0
    bad = False
    for g in groups:
        n, ok, errs = check_group(cm, lang, g)
        tot += n
        done += ok
        for e in errs:
            print(e)
            if 'no file yet' not in e and 'left in English' not in e:
                bad = True
        if 0 < ok < n:
            print('%s: %d of %d strings still untranslated' % (g, n - ok, n))
    print('%s: %d of %d strings translated' % (lang, done, tot))
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()

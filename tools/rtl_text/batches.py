#!/usr/bin/env python3
"""Work tools for translating in batches (several translators side by side).

  python3 tools/rtl_text/batches.py plan [chars]   split translations/en into batches.json
  python3 tools/rtl_text/batches.py todo he 7 [n]  print up to n untranslated strings of batch 7
  python3 tools/rtl_text/batches.py save he file.json
        merge {english: translation} from file.json into the right he/ files
  python3 tools/rtl_text/batches.py status he      how much of each batch is done

A group too big for one batch is split; its parts are stored as
<group>@<first index>.json next to each other. The build reads all of them."""
import glob
import json
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
import gametext as G  # noqa: E402

TR = os.path.join(G.ROOT, 'translations')
PLAN = os.path.join(TR, 'batches.json')


def en_groups():
    base = os.path.join(TR, 'en')
    out = {}
    for d, _, fs in os.walk(base):
        for f in fs:
            if f.endswith('.json'):
                g = os.path.relpath(os.path.join(d, f), base)[:-5].replace(os.sep, '/')
                out[g] = json.load(open(os.path.join(d, f), encoding='utf-8'))
    return dict(sorted(out.items()))


def plan(size):
    groups = en_groups()
    batches, cur, cur_n = [], [], 0
    for g, entries in groups.items():
        n = sum(len(e['en']) for e in entries)
        if n > size:
            # split big groups into parts of about size/2
            start, acc = 0, 0
            for i, e in enumerate(entries):
                acc += len(e['en'])
                if acc >= size // 2 or i == len(entries) - 1:
                    batches.append([[g, start, i + 1]])
                    start, acc = i + 1, 0
            continue
        if cur_n + n > size and cur:
            batches.append(cur)
            cur, cur_n = [], 0
        cur.append([g, 0, len(entries)])
        cur_n += n
    if cur:
        batches.append(cur)
    # merge small part-batches back up to size
    merged = []
    for b in batches:
        bn = sum(sum(len(e['en']) for e in groups[g][s:t]) for g, s, t in b)
        if merged:
            mn = sum(sum(len(e['en']) for e in groups[g][s:t]) for g, s, t in merged[-1])
            if mn + bn <= size:
                merged[-1].extend(b)
                continue
        merged.append(b)
    split = {g for b in merged for g, s, t in b if not (s == 0 and t == len(groups[g]))}
    out = []
    for i, b in enumerate(merged):
        items = [{'group': g, 'start': s, 'end': t, 'file': (g + '@%d' % s) if g in split else g} for g, s, t in b]
        chars = sum(sum(len(e['en']) for e in groups[it['group']][it['start']:it['end']]) for it in items)
        out.append({'id': i, 'chars': chars, 'items': items})
    json.dump(out, open(PLAN, 'w'), indent=1)
    print('%d batches' % len(out))


def load_tr(lang, file):
    p = os.path.join(TR, lang, file + '.json')
    if os.path.exists(p):
        return json.load(open(p, encoding='utf-8'))
    return {}


def todo(lang, bid, limit):
    groups = en_groups()
    b = json.load(open(PLAN))[bid]
    out = []
    for it in b['items']:
        tr = load_tr(lang, it['file'])
        for e in groups[it['group']][it['start']:it['end']]:
            if not tr.get(e['en']):
                out.append(e)
                if len(out) >= limit:
                    break
        if len(out) >= limit:
            break
    left = 0
    for it in b['items']:
        tr = load_tr(lang, it['file'])
        left += sum(1 for e in groups[it['group']][it['start']:it['end']] if not tr.get(e['en']))
    print(json.dumps(out, ensure_ascii=False, indent=0))
    print('# %d strings left in batch %d' % (left, bid), file=sys.stderr)


def save(lang, path):
    groups = en_groups()
    plan_ = json.load(open(PLAN))
    where = {}
    for b in plan_:
        for it in b['items']:
            for e in groups[it['group']][it['start']:it['end']]:
                where.setdefault(e['en'], it['file'])
    new = json.load(open(path, encoding='utf-8'))
    by_file = {}
    unknown = []
    for k, v in new.items():
        f = where.get(k)
        if f is None:
            unknown.append(k)
            continue
        by_file.setdefault(f, {})[k] = v
    for f, d in by_file.items():
        p = os.path.join(TR, lang, f + '.json')
        os.makedirs(os.path.dirname(p), exist_ok=True)
        cur = load_tr(lang, f)
        cur.update(d)
        tmp = p + '.tmp'
        with open(tmp, 'w', encoding='utf-8') as fp:
            json.dump(cur, fp, ensure_ascii=False, indent=0)
            fp.write('\n')
        os.replace(tmp, p)
    print('saved %d strings into %d files' % (len(new) - len(unknown), len(by_file)))
    for k in unknown[:20]:
        print('NOT AN ENGLISH KEY (check backslashes and spacing): %r' % k[:80])
    # check what was saved
    import check
    cm = G.Charmap()
    bad = 0
    for f in by_file:
        g = f.split('@')[0]
        errs = check.check_file(cm, lang, g, f, set(by_file[f]))
        for e in errs:
            print(e)
            bad += 1
    if bad:
        print('%d problems: fix those strings and save them again' % bad)


def status(lang):
    groups = en_groups()
    for b in json.load(open(PLAN)):
        n = done = 0
        for it in b['items']:
            tr = load_tr(lang, it['file'])
            for e in groups[it['group']][it['start']:it['end']]:
                n += 1
                done += bool(tr.get(e['en']))
        print('batch %2d: %5d / %5d' % (b['id'], done, n))


if __name__ == '__main__':
    cmd = sys.argv[1]
    if cmd == 'plan':
        plan(int(sys.argv[2]) if len(sys.argv) > 2 else 60000)
    elif cmd == 'todo':
        todo(sys.argv[2], int(sys.argv[3]), int(sys.argv[4]) if len(sys.argv) > 4 else 60)
    elif cmd == 'save':
        save(sys.argv[2], sys.argv[3])
    elif cmd == 'status':
        status(sys.argv[2])

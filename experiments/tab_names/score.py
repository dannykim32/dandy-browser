# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
"""Score local-only artifacts. Never include scraped content in the report."""
import collections
import hashlib
import json
from pathlib import Path
import random
import re
import subprocess
import sys
import unicodedata

from compare_ai import PROMPT

root = Path(sys.argv[1]).resolve()


def norm(text):
    return ' '.join(unicodedata.normalize('NFKC', text).casefold().split())


def hit(cue, visible):
    alternatives = [norm(c) for c in cue.split('/')]
    if cue == '9112/http/1.1':
        alternatives = ['9112', 'http/1.1']
    for term in alternatives:
        if term in ('go', 'mot', 'air', 'pro', 'rio', 'auto', 'car'):
            if re.search(r'\b' + re.escape(term) + r'\b', norm(visible)):
                return True
        elif term in norm(visible):
            return True
    return False


def read(directory, stress=False, filename='local.json'):
    rows = json.loads((directory / filename).read_text())
    rows = [r for r in rows if bool(r.get('synthetic')) == stress
            and r['title'] not in ('', 'Client Challenge')]
    ai = json.loads((directory / ('stress-ai.json' if stress else 'public-ai.json')).read_text())
    if {r['id'] for r in rows} != set(ai['names']):
        raise ValueError('Missing or unexpected model output')
    # Check that the cached model inputs are exactly this replay, in order.
    shuffled = list(rows)
    random.Random(730).shuffle(shuffled)
    for start, call in zip(range(0, len(rows), 30), ai['calls'], strict=True):
        inputs = [[r['host'], r['title'][:512], r['heading'][:150]]
                  for r in shuffled[start:start + 30]]
        payload = json.dumps(inputs, ensure_ascii=False)
        model = ai.get('requested_model', 'haiku')
        if hashlib.sha256((model + PROMPT + payload).encode()).hexdigest() != call['key']:
            raise ValueError('Model inputs and replay differ')
    for r in rows:
        r['labels'] = dict(original=r['title'], local=r['suggestion'] or r['title'],
                           ai=ai['names'][r['id']])
    return rows, ai['calls']


def score(rows, calls):
    result = dict(pages=len(rows), hosts=len({r['host'] for r in rows}),
                  models=sorted({model for c in calls for model in c['models']}),
                  batches=len(calls),
                  estimated_usd=round(sum(c['estimated_usd'] for c in calls), 6),
                  capture_digest=hashlib.sha256(''.join(sorted(
                      r['sha256'] for r in rows if 'sha256' in r)).encode()).hexdigest())
    if not any('sha256' in r for r in rows):
        del result['capture_digest']
    for key in ('original', 'local', 'ai'):
        labels = [r['labels'][key] for r in rows]
        visible = json.loads(subprocess.check_output([root / 'measure'],
                             input=json.dumps(labels).encode()))
        prefixes = [(r['host'], norm(v)) for r, v in zip(rows, visible, strict=True)]
        counts = collections.Counter(prefixes)
        matches = [hit(r['cue'], v) for r, v in zip(rows, visible)]
        result[key] = dict(fit=sum(v == label for v, label in zip(visible, labels)),
                           visible_cue=sum(matches),
                           visible_cue_24_chars=sum(hit(r['cue'], text[:24])
                                                    for r, text in zip(rows, labels)),
                           shared_prefix=sum(counts[p] > 1 for p in prefixes),
                           changed=sum(r['title'] != s for r, s in zip(rows, labels)))
        for r, match in zip(rows, matches):
            r[key] = match
    for first, second in [('local','original'), ('ai','original'), ('ai','local')]:
        result[first + '_over_' + second] = dict(
            gained=sum(r[first] and not r[second] for r in rows),
            lost=sum(not r[first] and r[second] for r in rows))
    return result


dev, calls = read(root)
held, other = read(root / 'holdout')
stress, artificial = read(root, True)
report = dict(development=score(dev, calls), validation=score(held, other),
              public=score(dev + held, calls + other), synthetic=score(stress, artificial))
for directory, name in [(root, 'development'), (root / 'holdout', 'validation')]:
    manifest = json.loads((directory / 'html/manifest.json').read_text())
    report[name]['attempted'] = len(manifest)
    report[name]['retrieved'] = sum('sha256' in r for r in manifest)
(root / 'results.json').write_text(json.dumps(report, indent=2) + '\n')
for key, result in report.items():
    print(key, result['pages'], result['hosts'], result['estimated_usd'])
    for method in ('original', 'local', 'ai'):
        print(method, result[method])
    print(result['local_over_original'], result['ai_over_local'])
if '--inspect' in sys.argv:
    for r in dev + held:
        if len({r['local'], r['original'], r['ai']}) > 1:
            print(r['cue'], r['labels'])

# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
"""Download the pinned anonymous public pages, with no browser profile."""
import concurrent.futures
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import time
from urllib.parse import quote, urljoin, urlsplit

def fetch(batch):
    result = []
    base, *pages = batch.split('|')
    for pair in pages:
        path, cue = pair.rsplit('=', 1)
        url = urljoin(base, quote(path))
        key = hashlib.sha256(url.encode()).hexdigest()[:16]
        target = dest / (key + '.html')
        row = dict(id=key, url=url, cue=cue, host=urlsplit(url).hostname)
        if not target.exists():
            p = subprocess.run(['curl', '-q', '-sL', '--max-redirs', '3',
                                '--proto', '=https', '--max-time', '15',
                                '--max-filesize', '4000000', '--compressed',
                                '-o', str(target), '-w', '%{http_code} %{content_type}', url],
                               capture_output=True)
            row['status'] = p.stdout.decode('ascii', 'replace')[:70]
            if p.returncode or not row['status'].startswith('200 text/html'):
                target.unlink(missing_ok=True)
            time.sleep(0.6)
        if target.exists():
            row['sha256'] = hashlib.sha256(target.read_bytes()).hexdigest()
        result.append(row)
    return result

if __name__ == '__main__':
    dest = Path(sys.argv[1])
    dest.mkdir(parents=True, exist_ok=True)
    batches = Path(__file__).with_name('holdout.txt' if '--holdout' in sys.argv else 'sites.txt').read_text().splitlines()
    with concurrent.futures.ThreadPoolExecutor(max_workers=7) as pool:
        rows = [row for group in pool.map(fetch, [s for s in batches if s and not s.startswith('#')])
                for row in group]
    (dest / 'manifest.json').write_text(json.dumps(rows, ensure_ascii=False))
    print(sum('sha256' in row for row in rows), 'of', len(rows), 'pages retrieved')

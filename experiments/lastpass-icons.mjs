// SPDX-License-Identifier: MPL-2.0
// Diagnostic only. Pass an unpacked extension directory, never a profile.
import assert from 'node:assert/strict';
import {once} from 'node:events';
import {mkdtemp, readFile, rm} from 'node:fs/promises';
import {createServer} from 'node:http';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {setTimeout as delay} from 'node:timers/promises';
import {launch} from './browser-probes.mjs';

const [src, binary, extension] = process.argv.slice(2);
if (!extension) throw Error('Usage: node experiments/lastpass-icons.mjs CHROMIUM_SRC BINARY UNPACKED_LASTPASS');
const manifest = JSON.parse(await readFile(join(extension, 'manifest.json'), 'utf8'));
const html = await readFile(new URL('./lastpass-icons.html', import.meta.url), 'utf8');
const variants = new Map([
  ['/overlay', html],
  ['/collapsed', html],
  ['/usernameOnly', html.replace(/<input type="password"[^>]*>/, '')],
  ['/bothVisible', html.replace(' inert>', '>')],
]);
const server = createServer((req, res) => {
  res.setHeader('Content-Type', 'text/html');
  res.end(variants.get(req.url) ?? '');
});

// The extension creates zero-sized hosts with clickable shadow children.
// Count distinct hit targets. Counting hosts also counts invisible icons.
function countIcons() {
  const box = document.querySelector('label').getBoundingClientRect();
  const hits = new Set();
  for (let x = box.left - 40; x < box.right + 40; x += 3) {
    for (let y = box.top; y < box.bottom; y += 3) {
      const el = document.elementFromPoint(x, y);
      if (el?.hasAttribute('data-lastpass-icon-root')) hits.add(el);
    }
  }
  return hits.size;
}

const home = await mkdtemp(join(tmpdir(), 'dandy-icons-'));
let browser;
try {
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  browser = await launch(src, binary, home, {}, {enableExtensions: true, unpackedExtension: extension});
  const page = await browser.newPage();
  const url = 'http://127.0.0.1:' + server.address().port;
  const counts = {};
  for (const path of variants.keys()) {
    // Force a new document so a previous scan cannot leave stale controls.
    await page.goto(url + path + (path === '/collapsed' ? '#collapsed' : ''));
    await page.focus('input[type=text]');
    await page.waitForSelector('[data-lastpass-icon-root]', {timeout: 10000});
    await delay(2000);
    counts[path.slice(1)] = await page.evaluate(countIcons);
  }
  console.log(JSON.stringify({engine: await browser.version(), extension: manifest.version, counts}));
  assert.equal(counts.usernameOnly, 1, 'Invalid single-field control');
  assert.equal(counts.collapsed, 1, 'Layout workaround failed');
  assert.equal(counts.bothVisible, 2, 'Invalid two-field control');
  if (counts.overlay === 2) {
    console.error('Reproduced the extra LastPass icon on the inert field.');
    process.exitCode = 2;
  } else {
    assert.equal(counts.overlay, 1, 'Unexpected overlay result');
  }
} finally {
  await browser?.close();
  server.close();
  await rm(home, {recursive: true, force: true});
}

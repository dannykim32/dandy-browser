// SPDX-License-Identifier: MPL-2.0
// Run on macOS with a built Dandy.app and the pinned Chromium tools.
import {execFile} from 'node:child_process';
import {once} from 'node:events';
import {mkdir, mkdtemp, rm, writeFile} from 'node:fs/promises';
import {createServer} from 'node:http';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {setTimeout as delay} from 'node:timers/promises';
import {fileURLToPath} from 'node:url';
import {promisify} from 'node:util';
import {launch} from './browser-probes.mjs';

const [src, app, output, countArg = '20', option, ...extra] = process.argv.slice(2);
const count = Number(countArg);
if (!src || !app || !output || !Number.isInteger(count) || count < 2 || count > 100 ||
    (option !== undefined && option !== '--idle') || extra.length) {
  throw new Error('Usage: node experiments/tab-footprint.mjs CHROMIUM_SRC APP_EXECUTABLE NEW_OUTPUT_DIR [2-100] [--idle]');
}
const measure = fileURLToPath(new URL('../scripts/measure_process_tree.py', import.meta.url));
await mkdir(output);
const home = await mkdtemp(join(tmpdir(), 'dandy-footprint-'));
const server = createServer((req, res) => {
  res.setHeader('Content-Type', 'text/html');
  const index = Number(req.url.slice(1)) || 0;
  res.end(`<title>Test ${index}</title><main><h1>Work</h1>` +
      '<p>Example report and table</p>'.repeat(100) + '</main>');
});
let browser;
try {
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  const origin = `http://127.0.0.1:${server.address().port}`;
  const start = performance.now();
  browser = await launch(src, app, home);
  const launchMs = performance.now() - start;
  console.log(await browser.version());
  async function sample(label) {
    await delay(2400);
    await promisify(execFile)('python3', [measure, '--pid', String(browser.process().pid),
      '--label', label, '--samples', '7', '--interval', '0.6',
      '--report', join(output, label + '.json')]);
  }
  const pages = await browser.pages();
  if (pages.length !== 1) throw new Error('Expected one initial tab');
  await pages[0].goto(origin + '/');
  await sample('one');
  const openMs = [];
  for (let i = 1; i < count; i++) {
    const before = performance.now();
    const page = await browser.newPage();
    pages.push(page);
    await page.goto(origin + '/' + i);
    openMs.push(performance.now() - before);
  }
  if ((await browser.pages()).length !== count ||
      !(await Promise.all(pages.map((p, i) => p.evaluate(index =>
        document.title === 'Test ' + index && document.querySelectorAll('p').length === 100, i)))).every(Boolean)) {
    throw new Error('Browser did not load the complete fixture');
  }
  await sample('tabs-' + count);
  if (option === '--idle') {
    // Leave the renderer alone between samples. Polling every page would
    // itself schedule work during the window we are trying to measure.
    await delay(20000);
    await sample('idle-' + count);
    if ((await browser.pages()).length !== count) throw new Error('Tab count changed while idle');
  }
  for (const page of pages.slice(1)) await page.close();
  if ((await browser.pages()).length !== 1) throw new Error('Extra tabs after closing');
  await sample('closed');
  // Cold process launch to protocol readiness. Each subsequent sample
  // includes newPage and navigation through load on the local server.
  await writeFile(join(output, 'timings.json'), JSON.stringify({launchMs, openMs}));
} finally {
  server.close();
  try {
    await browser?.close();
  } finally {
    await rm(home, {recursive: true, force: true, maxRetries: 5});
  }
}

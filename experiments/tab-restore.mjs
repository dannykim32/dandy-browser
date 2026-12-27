// SPDX-License-Identifier: MPL-2.0
// Two clean relaunches, no forced restore switch, and one disposable profile.
import assert from 'node:assert/strict';
import {once} from 'node:events';
import {mkdtemp, readFile, rm} from 'node:fs/promises';
import {createServer} from 'node:http';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {setTimeout as delay} from 'node:timers/promises';
import {launch} from './browser-probes.mjs';

const [src, app, size = '50', flag, previous, ...extra] = process.argv.slice(2);
const count = Number(size);
if (!src || !app || !Number.isInteger(count) || count < 2 || count > 100 ||
    (flag !== undefined && (flag !== '--upgrade-from' || !previous)) || extra.length) {
  throw new Error('Usage: node experiments/tab-restore.mjs CHROMIUM_SRC DANDY_APP [2-100] [--upgrade-from PREVIOUS_APP]');
}

const home = await mkdtemp(join(tmpdir(), 'dandy-tab-restore-'));
const server = createServer((_request, response) => {
  response.writeHead(200, {'Content-Type': 'text/html', 'Cache-Control': 'no-store'});
  response.end('<title>Reference</title><main>Offline reference</main>');
});
try {
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  const origin = 'http://127.0.0.1:' + server.address().port;
  const urls = Array.from({length: count}, (_, i) => origin + '/reference/' + i);
  let space;
  for (let round = 0; round < 3; ++round) {
    // Attach only to the foreground tab on relaunch. Waiting for a renderer
    // on every discarded tab can hang Puppeteer before launch() resolves.
    const binary = round === 0 && previous ? previous : app;
    const browser = await launch(src, binary, home, {}, {
      restoreSession: true,
      targetFilter: round === 0 ? undefined :
          target => target.type() !== 'tab' || target.url() === urls[0],
    });
    try {
      console.log('Engine', await browser.version());
      if (round === 0) {
        const first = (await browser.pages())[0] || await browser.newPage();
        for (const [i, url] of urls.entries()) {
          const page = i ? await browser.newPage() : first;
          await page.goto(url, {waitUntil: 'domcontentloaded'});
        }
        await first.evaluate(() => {
          localStorage.setItem('fixture', 'ok');
          document.cookie = 'probe=sample; Max-Age=1200; Path=/';
        });
        await first.bringToFront();
      }
      // Enumerate all pages, including targets excluded from auto-attachment.
      const session = await browser.target().createCDPSession();
      const pageUrls = async () => {
        const {targetInfos} = await session.send('Target.getTargets');
        return targetInfos.filter(t => t.type === 'page').map(t => t.url);
      };
      const deadline = Date.now() + 30000;
      while (Date.now() < deadline) {
        const actual = await pageUrls();
        if (urls.every(url => actual.includes(url))) break;
        await delay(200);
      }
      await delay(1500);
      assert.deepEqual((await pageUrls()).sort(), [...urls].sort(), 'missing or extra tab');
      await session.detach();
      const target = await browser.waitForTarget(t => t.url() === urls[0]);
      const first = await target.page();
      await first.waitForSelector('main', {timeout: 10000});
      assert.ok(await first.evaluate(() => localStorage.getItem('fixture') === 'ok' &&
          document.cookie.includes('probe=sample')), 'lost first-party state');
    } finally {
      await browser.close();
    }
    const state = JSON.parse(await readFile(join(home, 'profile', 'Local State'), 'utf8'));
    const spaces = Object.keys(state.personal.spaces);
    assert.equal(spaces.length, 1, 'unexpected Space count');
    space ??= spaces[0];
    assert.equal(spaces[0], space, 'Space changed');
    console.log('Launch', round + 1, 'passed with', count, 'tabs, one Space and first-party state');
  }
} finally {
  server.close();
  // A Mac helper can still create Library directories after browser.close().
  await rm(home, {recursive: true, force: true, maxRetries: 5, retryDelay: 250});
}

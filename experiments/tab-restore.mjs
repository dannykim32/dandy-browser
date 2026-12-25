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

const [src, app, size = '50', ...extra] = process.argv.slice(2);
const count = Number(size);
if (!src || !app || !Number.isInteger(count) || count < 2 || count > 100 || extra.length) {
  throw new Error('Usage: node experiments/tab-restore.mjs CHROMIUM_SRC DANDY_APP [2-100]');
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
    const browser = await launch(src, app, home, {}, {restoreSession: true});
    try {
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
      // Observe the tab list without opening or reloading every restored page.
      await browser.waitForTarget(() => {
        return browser.targets().filter(t => urls.includes(t.url())).length >= count;
      }, {timeout: 30000});
      await delay(1500);
      const tabs = browser.targets().filter(t => t.type() === 'page');
      assert.deepEqual(tabs.map(t => t.url()).sort(), [...urls].sort(), 'missing or extra tab');
      const first = await tabs.find(t => t.url() === urls[0]).page();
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
  await rm(home, {recursive: true, force: true});
}

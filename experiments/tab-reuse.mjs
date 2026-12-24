// SPDX-License-Identifier: MPL-2.0
// Run with the pinned Chromium checkout and a built Dandy.app. Exercises
// renderer-created tabs, which do not all go through OpenURLFromTab.
import assert from 'node:assert/strict';
import {once} from 'node:events';
import {mkdtemp, rm} from 'node:fs/promises';
import {createServer} from 'node:http';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {setTimeout as delay} from 'node:timers/promises';
import {launch} from './browser-probes.mjs';

const [src, app] = process.argv.slice(2);
const home = await mkdtemp(join(tmpdir(), 'dandy-reuse-'));
const requests = [];
const server = createServer((req, res) => {
  if (req.url !== '/favicon.ico') requests.push([req.method, req.url]);
  req.resume();
  res.setHeader('Content-Type', 'text/html');
  res.end(`<textarea></textarea>
    <a id="fresh" href="/other">New address</a>
    <a id="cmd" href="/draft">Open</a>
    <a id="blank" target="_blank" href="/draft">Blank</a>
    <a id="opener" target="_blank" rel="opener" href="/draft">Opener</a>
    <a id="query" target="_blank" href="/draft?q=1">Different query</a>
    <button id="popup" onclick="window.open('/draft','help','width=400,height=300')">Help</button>
    <form method="post" target="_blank" action="/draft"><button id="post">Post</button></form>`);
});
let browser;
try {
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  const origin = 'http://127.0.0.1:' + server.address().port;
  browser = await launch(src, app, home);
  const [draft] = await browser.pages();
  await draft.goto(origin + '/draft');
  await draft.type('textarea', 'unsaved');
  const from = await browser.newPage();
  await from.goto(origin + '/home');
  for (const [id, request] of [
    ['fresh', ['GET', '/other']], ['cmd', null], ['blank', null],
    ['query', ['GET', '/draft?q=1']], ['post', ['POST', '/draft']],
    ['opener', ['GET', '/draft']], ['popup', ['GET', '/draft']],
  ]) {
    await from.bringToFront();
    const start = requests.length;
    const modified = id === 'fresh' || id === 'cmd';
    if (modified) await from.keyboard.down('Meta');
    await from.click('#' + id);
    if (modified) await from.keyboard.up('Meta');
    for (let i = 0; i < 60; ++i) {
      if (request ? requests.length > start :
          await draft.evaluate(() => document.visibilityState === 'visible')) break;
      await delay(50);
    }
    await delay(100);
    const pages = await browser.pages();
    assert.deepEqual(requests.slice(start), request ? [request] : [], id);
    assert.equal(pages.length, request ? 3 : 2, id);
    if (!request) assert.equal(await draft.evaluate(() => document.visibilityState), 'visible', id);
    assert.equal(from.url(), origin + '/home');
    assert.equal(await draft.$eval('textarea', t => t.value), 'unsaved');
    for (const page of pages) if (page !== from && page !== draft) await page.close();
    console.log('PASS', id);
  }
} finally {
  server.close();
  try {
    await browser?.close();
  } finally {
    await rm(home, {recursive: true, force: true, maxRetries: 4});
  }
}

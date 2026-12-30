// SPDX-License-Identifier: MPL-2.0
// Use an unpacked Web Store package, never a browser profile or vault.
// Exercises worker activation, popup readiness diagnostics and a local form.
// This is not a toolbar-click, authenticated fill or sync test.
import assert from 'node:assert/strict';
import {once} from 'node:events';
import {mkdtemp, readFile, rm} from 'node:fs/promises';
import {createServer} from 'node:http';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {launch} from './browser-probes.mjs';

const [src, app, extension] = process.argv.slice(2);
assert.ok(extension, 'Supply CHROMIUM_SRC Dandy.app UNPACKED_EXTENSION');
const manifest = JSON.parse(await readFile(join(extension, 'manifest.json'), 'utf8'));
const home = await mkdtemp(join(tmpdir(), 'dandy-extension-'));
const server = createServer((req, res) => {
  res.setHeader('Content-Type', 'text/html');
  res.end('<label>Event name<input type=text></label><button type=button>Cancel</button>');
});
let browser;
try {
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  browser = await launch(src, app, home, {}, {enableExtensions: true, unpackedExtension: extension});
  const worker = await browser.waitForTarget(t => t.type() === 'service_worker' &&
    t.url().startsWith('chrome-extension://') &&
    new URL(t.url()).pathname === '/' + manifest.background.service_worker, {timeout: 15000});
  const popup = await browser.newPage();
  await popup.goto(new URL('/' + manifest.action.default_popup, worker.url()).href);
  // An extension may wait for an active toolbar context, a desktop app or
  // network access. Report that separately from worker and form behavior.
  const ready = await popup.waitForFunction(() => {
    const text = document.body?.innerText.trim();
    return Boolean(text && !/^loading[. …]*$/i.test(text));
  }, {timeout: 15000, polling: 250}).then(() => true, error => {
    if (error.name !== 'TimeoutError') throw error;
    return false;
  });
  await popup.close();
  const page = await browser.newPage();
  await page.goto('http://127.0.0.1:' + server.address().port);
  await page.type('input', 'Sample event');
  await page.click('button');
  await page.focus('input');
  await new Promise(resolve => setTimeout(resolve, 2000));
  assert.equal(await page.$eval('input', field => field.value), 'Sample event');
  console.log(JSON.stringify({version: manifest.version, worker: true, localField: true, popupText: ready}));
  if (!ready) process.exitCode = 2;
} finally {
  server.close();
  await browser?.close();
  await rm(home, {recursive: true, force: true, maxRetries: 5});
}

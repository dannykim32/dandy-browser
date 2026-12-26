// SPDX-License-Identifier: MPL-2.0
// Kill only the child browser created with this fixture's disposable profile.
// Check the explicit restore path, then a normal clean restart.
import assert from 'node:assert/strict';
import {once} from 'node:events';
import {mkdtemp, readFile, rm} from 'node:fs/promises';
import {createServer} from 'node:http';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {setTimeout as delay} from 'node:timers/promises';
import {launch} from './browser-probes.mjs';

const [src, binary] = process.argv.slice(2);
if (!src || !binary) throw Error('Provide the Chromium checkout and candidate app');
const home = await mkdtemp(join(tmpdir(), 'dandy-recover-'));
const server = createServer((req, res) => {
  res.writeHead(200, {'Content-Type': 'text/html', 'Cache-Control': 'no-store'});
  res.end('<title>Local fixture</title><main>Tab</main>');
});
let browser;
try {
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  const origin = 'http://127.0.0.1:' + server.address().port;
  const urls = Array.from({length: 12}, (_, i) => origin + '/' + i);
  const catalog = async () => Object.keys(JSON.parse(await readFile(
      join(home, 'profile', 'Local State'), 'utf8')).personal.spaces).sort();
  const verify = async stage => {
    console.log('Checking', stage);
    const tabUrls = () => browser.targets().filter(t => t.type() === 'page').map(t => t.url());
    const expected = [...urls, origin + '/extra'].sort();
    // Restored but discarded tabs need not produce a new target event.
    const deadline = Date.now() + 20000;
    while (Date.now() < deadline && !expected.every(url => tabUrls().includes(url))) {
      await delay(200);
    }
    assert.deepEqual(tabUrls().sort(), expected, stage + ' lost or duplicated tabs');
    const target = browser.targets().find(t => t.type() === 'page' && t.url() === urls[0]);
    const page = await target.page();
    await page.bringToFront();
    await page.waitForSelector('main', {timeout: 8000});
    assert.equal(await page.evaluate(() => localStorage.getItem('sentinel')), 'preserved');
    const windowIds = new Set();
    for (const url of [urls[0], origin + '/extra']) {
      const session = await browser.targets().find(t => t.url() === url).createCDPSession();
      windowIds.add((await session.send('Browser.getWindowForTarget')).windowId);
      await session.detach();
    }
    assert.equal(windowIds.size, 2, stage + ' lost the independent window');
  };
  browser = await launch(src, binary, home, {}, {restoreSession: true});
  const [first] = await browser.pages();
  await first.goto(urls[0]);
  await first.evaluate(() => localStorage.setItem('sentinel', 'preserved'));
  for (const url of urls.slice(1)) {
    const page = await browser.newPage();
    await page.goto(url);
  }
  const active = (await browser.pages()).at(-1);
  const session = await active.createCDPSession();
  const {windowId} = await session.send('Browser.getWindowForTarget');
  const {targetId} = await session.send('Target.createTarget', {
    url: origin + '/extra', newWindow: true,
  });
  const second = await session.send('Browser.getWindowForTarget', {targetId});
  assert.notEqual(second.windowId, windowId);
  await browser.waitForTarget(t => t.url() === origin + '/extra');
  // Record stable IDs only after a clean close flushes Local State.
  await browser.close();
  const original = await catalog();
  assert.ok(original.length);
  browser = await launch(src, binary, home, {}, {restoreSession: true});
  await verify('clean baseline');
  const latest = await browser.newPage();
  urls.push(origin + '/latest');
  await latest.goto(urls.at(-1));
  await delay(6000); // Allow Chromium's delayed session write to reach disk.
  // Preferences are written asynchronously. Killing too early can leave a
  // clean exit marker and accidentally test an ordinary restart twice.
  const exitType = async () => JSON.parse(await readFile(
      join(home, 'profile', 'Default', 'Preferences'), 'utf8')).profile.exit_type;
  const deadline = Date.now() + 30000;
  while (await exitType() !== 'Crashed' && Date.now() < deadline) {
    await delay(200);
  }
  assert.equal(await exitType(), 'Crashed', 'missing crash marker before kill');
  const child = browser.process();
  assert.ok(child.spawnargs.includes('--user-data-dir=' + join(home, 'profile')));
  const exited = once(child, 'exit');
  assert.ok(child.kill('SIGKILL'));
  const [, signal] = await exited;
  assert.equal(signal, 'SIGKILL');
  browser = null;
  await delay(1000);
  assert.equal(await exitType(), 'Crashed', 'unexpected clean shutdown');
  for (const forced of [true, false]) {
    browser = await launch(src, binary, home, {}, {restoreSession: true, recoverCrash: forced});
    await verify(forced ? 'crash restore' : 'clean restart');
    await browser.close();
    browser = null;
    assert.deepEqual(await catalog(), original);
    console.log(forced ? 'Crash restore' : 'Clean restart', 'passed', urls.length + 1, 'tabs in two windows');
  }
} finally {
  await browser?.close();
  server.close();
  await rm(home, {recursive: true, force: true, maxRetries: 5, retryDelay: 250});
}

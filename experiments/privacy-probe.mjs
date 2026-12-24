// SPDX-License-Identifier: MPL-2.0
// Local HTTP, secure-context loopback names, an unpartitioned cookie and
// an ordinary iframe. No external site or existing cookie jar is involved.
import assert from 'node:assert/strict';
import {once} from 'node:events';
import {mkdtemp, rm} from 'node:fs/promises';
import {createServer} from 'node:http';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {launch} from './browser-probes.mjs';

const [src, binary, mode] = process.argv.slice(2);
if (!src || !binary || (mode && mode !== '--settings')) {
  throw new Error('Usage: node experiments/privacy-probe.mjs CHROMIUM_SRC APP_EXECUTABLE [--settings]');
}
const home = await mkdtemp(join(tmpdir(), 'cookie-probe-'));
let browser;
let origin;
const received = new Map();
const server = createServer((request, response) => {
  response.setHeader('Content-Type', 'text/html');
  response.setHeader('Cache-Control', 'no-store');
  if (request.url === '/seed') {
    response.setHeader('Set-Cookie', 'probe=yes; Secure; Max-Age=600; SameSite=None; Path=/');
  }
  received.set(request.url, request.headers.cookie === 'probe=yes');
  response.end(request.url === '/embed' ?
      `<iframe src="${origin}/third"></iframe>` : 'ok');
});
async function probe(page) {
  received.clear();
  await page.goto(origin + '/first');
  await page.goto(origin.replace('127.0.0.1', 'localhost') + '/embed');
  assert.equal(received.get('/first'), true, 'First-party control failed');
  assert(received.has('/third'), 'Iframe did not reach the server');
  return {firstParty: true, thirdParty: received.get('/third')};
}

const keys = ['profile.cookie_controls_mode', 'search.suggest_enabled',
              'net.network_prediction_options', 'performance_tuning.high_efficiency_mode.state'];
async function prefs(page) {
  return page.evaluate(names => Promise.all(names.map(async name =>
    (await chrome.settingsPrivate.getPref(name)).value)), keys);
}
async function settings(page) {
  await page.goto('chrome://settings/efficiency');
  await page.waitForSelector('pierce/dandy-efficiency-page');
  return prefs(page);
}
async function toggle(page, goal) {
  for (const [i, id] of ['cookies', 'suggestions', 'preload', 'memory'].entries()) {
    const current = await prefs(page);
    const expected = [...current];
    expected[i] = goal[i];
    const element = await page.waitForSelector('pierce/settings-toggle-button#' + id);
    await element.click();
    await page.waitForFunction(async (key, value) =>
      (await chrome.settingsPrivate.getPref(key)).value === value, {timeout: 5000}, keys[i], goal[i]);
    assert.deepEqual(await prefs(page), expected);
  }
}

try {
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  origin = 'http://127.0.0.1:' + server.address().port;
  browser = await launch(src, binary, home);
  const [page] = await browser.pages();
  await page.goto(origin + '/seed');
  const initial = await probe(page);
  console.log(await browser.version(), initial);
  if (mode) {
    assert.equal(initial.thirdParty, true, 'Need a positive cross-site control before blocking');
    await page.goto('chrome://settings/privacy');
    const baseline = await prefs(page);
    assert.deepEqual(await settings(page), baseline, 'Opening Settings changed preferences');
    assert.deepEqual(baseline, [2, true, 1, 0]);
    const changed = [1, false, 2, 2];
    await toggle(page, changed);
    assert.deepEqual(await probe(page), {firstParty: true, thirdParty: false});
    await browser.close();
    browser = await launch(src, binary, home);
    // The restored startup tab can still be navigating during launch.
    const restarted = await browser.newPage();
    assert.deepEqual(await settings(restarted), changed);
    assert.deepEqual(await probe(restarted), {firstParty: true, thirdParty: false});
    await settings(restarted);
    // Re-enabling preloading writes Standard (0), equivalent to legacy 1.
    await toggle(restarted, [2, true, 0, 0]);
    assert.deepEqual(await probe(restarted), initial);
    console.log('PASS settings, restart and reversal');
  }
} finally {
  server.close();
  try {
    await browser?.close();
  } finally {
    await rm(home, {recursive: true, force: true});
  }
}

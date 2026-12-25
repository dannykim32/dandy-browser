// SPDX-License-Identifier: MPL-2.0
// Local HTTP, secure-context loopback names, an unpartitioned cookie and
// an ordinary iframe. No external site or existing cookie jar is involved.
import assert from 'node:assert/strict';
import {once} from 'node:events';
import {mkdtemp, rm} from 'node:fs/promises';
import {createServer} from 'node:http';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {launch, warmComponents} from './browser-probes.mjs';

const [src, binary, mode, previous] = process.argv.slice(2);
if (!src || !binary || (mode && mode !== '--settings' && mode !== '--warm-components')) {
  throw new Error('Usage: node experiments/privacy-probe.mjs CHROMIUM_SRC APP_EXECUTABLE [--settings [BETA_11_APP] | --warm-components]');
}
const home = await mkdtemp(join(tmpdir(), 'cookie-probe-'));
let browser;
let origin;
const received = new Map();
let thirdPartyHeaders;
const server = createServer((request, response) => {
  response.setHeader('Content-Type', 'text/html');
  response.setHeader('Cache-Control', 'no-store');
  if (request.url === '/seed') {
    response.setHeader('Set-Cookie', 'probe=yes; Secure; Max-Age=600; SameSite=None; Path=/');
  }
  if (request.url === '/link') {
    response.end(`<a href="/destination" ping="${origin}/ping">Continue</a>`);
    return;
  }
  if (request.url === '/third') thirdPartyHeaders = request.headers;
  received.set(request.url, request.headers.cookie === 'probe=yes');
  response.end(request.url === '/embed' ?
      `<iframe src="${origin}/third"></iframe>` : 'ok');
});
async function isolation(page) {
  await page.goto(origin + '/first');
  assert.equal(await page.evaluate(() => {
    localStorage.setItem('firstPartyMarker', 'present');
    return localStorage.getItem('firstPartyMarker');
  }), 'present', 'First-party storage control failed');
  const other = origin.replace('127.0.0.1', 'localhost');
  thirdPartyHeaders = undefined;
  await page.goto(other + '/embed');
  const frame = page.frames().find(f => f.url() === origin + '/third');
  assert(frame && thirdPartyHeaders, 'Missing third-party frame');
  const storage = await frame.evaluate(() => {
    try {
      const value = localStorage.getItem('firstPartyMarker');
      return value === null ? 'isolated' : 'shared';
    } catch (error) {
      if (error.name === 'SecurityError') return 'blocked';
      throw error;
    }
  });
  const referer = thirdPartyHeaders.referer;
  return {
    storage,
    referrer: !referer ? 'none' : referer === other + '/' ? 'origin' : 'other',
    gpcHeader: thirdPartyHeaders['sec-gpc'] === '1',
    gpcProperty: await frame.evaluate(() => navigator.globalPrivacyControl === true),
  };
}
async function probe(page) {
  received.clear();
  await page.goto(origin + '/first');
  await page.goto(origin.replace('127.0.0.1', 'localhost') + '/embed');
  assert.equal(received.get('/first'), true, 'First-party control failed');
  assert(received.has('/third'), 'Iframe did not reach the server');
  // Cross-site anchor auditing is a separate request from the navigation.
  await page.goto(origin.replace('127.0.0.1', 'localhost') + '/link');
  await page.bringToFront();
  await Promise.all([page.waitForNavigation(), page.locator('a').click()]);
  assert(received.has('/destination'), 'Normal link navigation failed');
  await new Promise(resolve => setTimeout(resolve, 500));
  return {firstParty: true, thirdParty: received.get('/third'), ping: received.has('/ping')};
}

// Simulate an embedded sign-in that needs third-party cookies. Add an
// exception through Settings and ensure the global choice remains intact.
async function checkSiteException(page) {
  await page.goto('chrome://settings/cookies');
  const list = await page.waitForSelector('pierce/#allow3pcExceptionsList', {timeout: 5000});
  await (await list.waitForSelector('pierce/#addSite', {timeout: 5000})).click();
  const dialog = await page.waitForSelector('pierce/add-site-dialog', {timeout: 5000});
  const field = await dialog.waitForSelector('pierce/#site', {timeout: 5000});
  await (await field.waitForSelector('pierce/input', {timeout: 5000})).type(
      origin.replace('127.0.0.1', 'localhost'));
  const add = await dialog.waitForSelector('pierce/#add:not([disabled])', {timeout: 5000});
  await add.click();
  await page.waitForSelector('pierce/add-site-dialog', {hidden: true, timeout: 5000});
  assert.equal((await prefs(page))[0], 1, 'Global cookie block changed');
  assert.deepEqual(await probe(page), {firstParty: true, thirdParty: true, ping: false});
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
  const warm = mode === '--warm-components';
  if (warm) await warmComponents(src, binary, home);
  browser = await launch(src, binary, home, {}, {enableExtensions: true});
  // A resumed browser can still be restoring its startup tab.
  const page = await browser.newPage();
  await page.goto(origin + '/seed');
  console.log(JSON.stringify(await isolation(page)));
  const initial = await probe(page);
  console.log(await browser.version(), initial);
  if (mode === '--settings') {
    assert.deepEqual(initial, {firstParty: true, thirdParty: false, ping: false});
    await page.goto('chrome://settings/privacy');
    const baseline = await prefs(page);
    assert.deepEqual(await settings(page), baseline, 'Opening Settings changed preferences');
    assert.deepEqual(baseline, [1, false, 2, 0]);
    const changed = [2, true, 0, 2];
    await toggle(page, changed);
    assert.deepEqual(await probe(page), {firstParty: true, thirdParty: true, ping: false});
    await browser.close();
    browser = await launch(src, binary, home);
    // The restored startup tab can still be navigating during launch.
    const restarted = await browser.newPage();
    assert.deepEqual(await settings(restarted), changed);
    assert.deepEqual(await probe(restarted), {firstParty: true, thirdParty: true, ping: false});
    await settings(restarted);
    await toggle(restarted, baseline);
    assert.deepEqual(await probe(restarted), initial);
    console.log('PASS settings, restart and reversal');
    await checkSiteException(restarted);
    console.log('PASS site exception with global block enabled');
    if (previous) {
      for (const explicit of [false, true]) {
        await browser.close();
        const upgrade = await mkdtemp(join(home, 'upgrade-'));
        browser = await launch(src, previous, upgrade);
        const oldPage = await browser.newPage();
        assert.deepEqual(await settings(oldPage), [2, true, 1, 0]);
        if (explicit) {
          // Turn protections on then off so the legacy defaults are now
          // deliberate choices.
          await toggle(oldPage, [1, false, 2, 2]);
          await toggle(oldPage, [2, true, 0, 0]);
        }
        await oldPage.goto(origin + '/seed');
        await browser.close();
        browser = await launch(src, binary, upgrade);
        const upgraded = await browser.newPage();
        assert.deepEqual(await settings(upgraded), explicit ? [2, true, 0, 0] : baseline);
        assert.deepEqual(await probe(upgraded),
            {firstParty: true, thirdParty: explicit, ping: false});
      }
      console.log('PASS inherited defaults and explicit choices on upgrade');
    }
  }
} finally {
  server.close();
  try {
    await browser?.close();
  } finally {
    await rm(home, {recursive: true, force: true, maxRetries: 5});
  }
}

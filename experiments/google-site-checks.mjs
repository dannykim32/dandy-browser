// SPDX-License-Identifier: MPL-2.0
// Only a disposable profile. With an explicit HTTPS origin this contacts the
// pinned relay and Google's harmless public test pages. No real account or key.
import assert from 'node:assert/strict';
import {mkdir, mkdtemp, readFile, rm, writeFile} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {join, resolve} from 'node:path';
import {setTimeout as delay} from 'node:timers/promises';
import {pathToFileURL} from 'node:url';

const [src, binary, origin] = process.argv.slice(2);
if (!origin) throw Error('Usage: node experiments/google-site-checks.mjs SRC BINARY --unpinned|HTTPS_ORIGIN');
const live = origin !== '--unpinned';
if (live) assert.equal(new URL(origin).origin, origin);
if (live) assert.match(origin, /^https:\/\//);
const {default: puppeteer} = await import(pathToFileURL(resolve(src,
    'third_party/devtools-frontend/src/node_modules/puppeteer-core/lib/puppeteer/puppeteer-core.js')));
const home = await mkdtemp(join(tmpdir(), 'dandy-google-'));
const log = join(home, 'requests.json');
let browser;
async function boot({blockRelay = false, refresh = false} = {}) {
  const rules = ['MAP * ~NOTFOUND'];
  if (live) rules.push('EXCLUDE testsafebrowsing.appspot.com');
  if (live && !blockRelay) rules.push('EXCLUDE ' + new URL(origin).hostname);
  browser = await puppeteer.launch({
    executablePath: binary.endsWith('.app') ? resolve(binary,'Contents/MacOS/Dandy') : resolve(binary),
    userDataDir: join(home, 'data'), headless: true, pipe: true,
    env: {HOME: home, CFFIXED_USER_HOME: home, PATH: '/usr/bin:/bin', LANG: 'en_US.UTF-8'},
    ignoreDefaultArgs: ['--disable-background-networking'],
    args: ['--no-first-run', '--no-default-browser-check', '--use-mock-keychain',
           '--host-resolver-rules=' + rules.join(', '), '--log-net-log=' + log,
           ...(refresh ? ['--safebrowsing-fast-initial-lists-update'] : [])],
  });
}

// Browser-process requests are invisible to a page's network observer. Read
// only request starts from this disposable profile, then discard the log.
async function finish(label) {
  await browser.close();
  browser = undefined;
  const {constants, events} = JSON.parse(await readFile(log, 'utf8'));
  await rm(log);
  const starts = events.filter(e => e.type === constants.logEventTypes.URL_REQUEST_START_JOB &&
      e.phase === constants.logEventPhase.PHASE_BEGIN);
  assert.ok(starts.length, 'no request events recorded');
  assert.ok(!starts.some(e => e.params?.url?.startsWith('https://safebrowsing.googleapis.com/')),
      'Unexpected direct Safe Browsing request in a keyless build');
  const calls = starts.filter(e => e.params?.url?.startsWith(origin + '/'));
  const counts = {lists: 0, matches: 0};
  for (const {params} of calls) {
    assert.equal(params.method, 'POST');
    assert.ok([origin + '/v5/lists', origin + '/v5/matches'].includes(params.url));
    counts[params.url.split('/').pop()]++;
  }
  console.log(label, counts);
  return counts;
}

// On warm startup, exercise Chromium's own refresh with the stored versions.
// Only use the test timing switch on this launch. Never log payloads.
async function checkRefresh() {
  const session = await browser.target().createCDPSession();
  const query = 'SafeBrowsing.V5Update.';
  for (let i = 0; i < 45; ++i) {
    const {histograms} = await session.send('Browser.getHistograms', {query});
    const sample = name => histograms.find(h => h.name === query + name);
    if (sample('Result')?.count) {
      assert.equal(sample('Network.Result')?.sum, 200);
      assert.equal(sample('Result').sum, 0);
      console.log('Refresh response (KiB, rounded down)', sample('ResponseSizeKB')?.sum);
      return;
    }
    await delay(1000);
  }
  assert.fail('No warm v5 update completed');
}

async function settings(action) {
  const page = await browser.newPage();
  await page.goto('chrome://settings/efficiency');
  const local = await page.waitForSelector('pierce/#protectionStatus');
  await page.waitForFunction(el => /Active|Outdated|Unavailable/.test(el.innerText),
      {timeout: 8000}, local);
  if (!live) {
    assert.equal(await page.$('pierce/#googleToggle'), null);
    return;
  }
  const toggle = await page.waitForSelector('pierce/#googleToggle', {timeout: 6000});
  if (action === 'off') {
    for (const width of [460, 1060]) {
      await page.setViewport({width, height: 800});
      const bounds = await toggle.evaluate(el => {
        const row = el.parentElement;
        return [row.clientWidth, row.scrollWidth, el.getBoundingClientRect().right];
      });
      assert.equal(bounds[0], bounds[1], 'Google setting overflows its row');
      assert.ok(bounds[2] > 0 && bounds[2] <= width, 'Google toggle outside viewport');
    }
  }
  const details = await page.waitForSelector('pierce/#googleDetails');
  assert.ok((await details.evaluate(el => el.innerText)).includes(origin + ' '));
  const state = await page.waitForSelector('pierce/#googleStatus');
  if (action === 'activate' || action === 'withdraw') {
    assert.equal(await toggle.evaluate(el => el.checked), action === 'withdraw');
    await toggle.click();
  }
  if (action === 'off') assert.equal(await toggle.evaluate(el => el.checked), false);
  const expected = {
    disabled: 'Safe Browsing is off in this profile.',
    failed: 'A Google check failed.', activate: 'Restart Dandy',
    withdraw: 'Off.', ready: 'Lists loaded.', off: 'Off.',
  };
  await page.waitForFunction((el, text) => el.innerText.trim().startsWith(text),
      {timeout: 12000}, state, expected[action]);
  await page.close();
}

const malware = 'https://testsafebrowsing.appspot.com/apiv4/OSX/MALWARE/URL/';
const phishing = 'https://testsafebrowsing.appspot.com/s/phishing.html';
async function seedProfile(enabled) {
  const data = join(home, 'data');
  await rm(data, {recursive: true});
  await mkdir(join(data, 'Default'), {recursive: true});
  await writeFile(join(data, 'Local State'),
      JSON.stringify({personal: {google_site_checks: {origin}}}));
  await writeFile(join(data, 'Default', 'Preferences'),
      JSON.stringify({safebrowsing: {enabled, enhanced: false}}));
}

async function ordinary(url) {
  const page = await browser.newPage();
  assert.equal((await page.goto(url, {timeout: 15000})).status(), 200);
  await page.close();
}

async function warning(url, incognito = false) {
  const context = incognito ? await browser.createBrowserContext() : browser.defaultBrowserContext();
  const page = await context.newPage();
  await page.goto(url, {timeout: 15000}).catch(() => {});
  const link = await page.waitForSelector('#main-message a[href="https://developers.google.com/safe-browsing/v4/advisory"]',
      {visible: true, timeout: 4000});
  assert.equal(await link.evaluate(el => el.textContent), 'Advisory provided by Google');
  assert.equal(await page.$eval('h1', el => el.innerText), 'Potentially dangerous site');
  await page.close();
  if (incognito) await context.close();
}

try {
  await boot();
  if (live) {
    await settings('off');
    await ordinary(phishing);
    assert.deepEqual(await finish('before consent'), {lists: 0, matches: 0});
    const file = join(home, 'data', 'Local State');
    const state = JSON.parse(await readFile(file, 'utf8'));
    state.personal ??= {};
    state.personal.google_site_checks = {origin: 'https://previous.invalid'};
    await writeFile(file, JSON.stringify(state));
    await boot();
    await settings('off');
    await ordinary(phishing);
    assert.deepEqual(await finish('different saved origin'), {lists: 0, matches: 0});
    await boot();
    await settings('activate');
    await browser.close();
    await boot();
    await warning(phishing);
    await warning(malware);
    await warning(phishing, true);
    await settings('ready');
    const page = await browser.newPage();
    assert.equal((await page.goto('https://testsafebrowsing.appspot.com/')).status(), 200);
    await page.goto('https://site-warning.dandy.test/').catch(() => {});
    await page.waitForFunction(() => document.title === 'Possible phishing site');
    assert.equal(await page.evaluate(() => document.body.innerText.includes('Advisory provided by Google')), false);
    const cold = await finish('opted in');
    assert.ok(cold.lists >= 1 && cold.matches >= 2);
    await boot({refresh: true});
    await warning(phishing);
    await checkRefresh();
    await settings('ready');
    const warm = await finish('warm start');
    assert.ok(warm.matches >= 1 && warm.lists >= 1);
    // Isolate withdrawal from any in-flight checks for earlier pages.
    await boot();
    await settings('ready');
    await settings('withdraw');
    await ordinary(malware);
    assert.deepEqual(await finish('immediately off'), {lists: 0, matches: 0});
    await boot();
    await settings('off');
    await ordinary(phishing);
    assert.deepEqual(await finish('off after restart'), {lists: 0, matches: 0});
    // Installation-wide consent must not override a profile's own choice.
    await seedProfile(false);
    await boot();
    await settings('disabled');
    await ordinary(phishing);
    assert.deepEqual(await finish('disabled profile'), {lists: 0, matches: 0});
    await seedProfile(true);
    await boot({blockRelay: true});
    await settings('failed');
    await ordinary('https://testsafebrowsing.appspot.com/');
    assert.ok((await finish('simulated DNS outage')).lists >= 1);
  } else {
    await settings('off');
  }
  console.log(live ? 'PASS Google warnings, clean page, local warning, restart and withdrawal' :
                     'PASS no Google toggle without a pinned relay');
} finally {
  await browser?.close();
  await rm(home, {recursive: true, force: true, maxRetries: 4});
}

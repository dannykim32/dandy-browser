// SPDX-License-Identifier: MPL-2.0
// Only a disposable profile. With an explicit HTTPS origin this contacts the
// pinned relay and Google's harmless public test pages. No real account or key.
import assert from 'node:assert/strict';
import {mkdtemp, rm} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {join, resolve} from 'node:path';
import {pathToFileURL} from 'node:url';

const [src, binary, origin] = process.argv.slice(2);
if (!origin) throw Error('Usage: node experiments/google-site-checks.mjs SRC BINARY --unpinned|HTTPS_ORIGIN');
const live = origin !== '--unpinned';
if (live) assert.equal(new URL(origin).origin, origin);
if (live) assert.match(origin, /^https:\/\//);
const {default: puppeteer} = await import(pathToFileURL(resolve(src,
    'third_party/devtools-frontend/src/node_modules/puppeteer-core/lib/puppeteer/puppeteer-core.js')));
const home = await mkdtemp(join(tmpdir(), 'dandy-google-'));
let browser;
async function boot() {
  const rules = ['MAP * ~NOTFOUND'];
  if (live) rules.push('EXCLUDE testsafebrowsing.appspot.com', 'EXCLUDE ' + new URL(origin).hostname);
  browser = await puppeteer.launch({
    executablePath: binary.endsWith('.app') ? resolve(binary,'Contents/MacOS/Dandy') : resolve(binary),
    userDataDir: join(home, 'data'), headless: true, pipe: true,
    env: {HOME: home, CFFIXED_USER_HOME: home, PATH: '/usr/bin:/bin', LANG: 'en_US.UTF-8'},
    ignoreDefaultArgs: ['--disable-background-networking'],
    args: ['--no-first-run', '--no-default-browser-check', '--use-mock-keychain',
           '--host-resolver-rules=' + rules.join(', ')],
  });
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
  const toggle = await page.waitForSelector('pierce/#googleToggle');
  const details = await page.waitForSelector('pierce/#googleDetails');
  assert.ok((await details.evaluate(el => el.innerText)).includes(origin + ' '));
  const state = await page.waitForSelector('pierce/#googleStatus');
  if (action === 'activate' || action === 'withdraw') {
    assert.equal(await toggle.evaluate(el => el.checked), action === 'withdraw');
    await toggle.click();
  }
  const expected = {activate: 'Restart Dandy', withdraw: 'Off.', ready: 'Lists loaded.', off: 'Off.'};
  await page.waitForFunction((el, text) => el.innerText.trim().startsWith(text),
      {timeout: 12000}, state, expected[action]);
  await page.close();
}

const phishing = 'https://testsafebrowsing.appspot.com/s/phishing.html';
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
  await settings('activate');
  if (live) {
    await browser.close();
    await boot();
    await warning(phishing);
    await warning('https://testsafebrowsing.appspot.com/apiv4/OSX/MALWARE/URL/');
    await warning(phishing, true);
    await settings('ready');
    const page = await browser.newPage();
    assert.equal((await page.goto('https://testsafebrowsing.appspot.com/')).status(), 200);
    await page.goto('https://site-warning.dandy.test/').catch(() => {});
    await page.waitForFunction(() => document.title === 'Possible phishing site');
    assert.equal(await page.evaluate(() => document.body.innerText.includes('Advisory provided by Google')), false);
    await browser.close();
    await boot();
    await warning(phishing);
    await settings('withdraw');
    await browser.close();
    await boot();
    await settings('off');
  }
  console.log(live ? 'PASS Google warnings, clean page, local warning, restart and withdrawal' :
                     'PASS no Google toggle without a pinned relay');
} finally {
  await browser?.close();
  await rm(home, {recursive: true, force: true, maxRetries: 4});
}

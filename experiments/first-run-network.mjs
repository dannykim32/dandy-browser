// SPDX-License-Identifier: MPL-2.0
// Run only against an empty, isolated macOS profile. Allow Chromium's default
// background services. NetLog cannot observe processes outside Chromium.
import assert from 'node:assert/strict';
import {mkdtemp, readFile, rm} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {join, resolve} from 'node:path';
import {setTimeout as delay} from 'node:timers/promises';
import {pathToFileURL} from 'node:url';

const [src, app, duration = '370'] = process.argv.slice(2);
const seconds = Number(duration);
assert.ok(src && app && Number.isInteger(seconds) && seconds >= 10 && seconds <= 900,
    'Usage: node experiments/first-run-network.mjs CHROMIUM_SRC Dandy.app [10-900 seconds]');
const {default: puppeteer} = await import(pathToFileURL(resolve(src,
    'third_party/devtools-frontend/src/node_modules/puppeteer-core/lib/puppeteer/puppeteer-core.js')));
const home = await mkdtemp(join(tmpdir(), 'dandy-empty-'));
const log = join(home, 'requests.json');
let browser;
try {
  browser = await puppeteer.launch({
    executablePath: resolve(app, 'Contents/MacOS/Dandy'),
    pipe: true, ignoreDefaultArgs: true,
    args: ['--user-data-dir=' + join(home, 'data'), '--headless', '--use-mock-keychain', '--log-net-log=' + log],
    env: {HOME: home, CFFIXED_USER_HOME: home, PATH: '/usr/bin:/bin', LANG: 'en_US.UTF-8'},
  });
  const engine = await browser.version();
  const args = browser.process().spawnargs;
  assert.ok(args.includes('--user-data-dir=' + join(home, 'data')));
  assert.ok(!args.includes('--disable-background-networking'));
  await delay(seconds * 1000);
  await browser.close();
  browser = null;
  const {constants, events} = JSON.parse(await readFile(log, 'utf8'));
  assert.ok(events.length && Number.isInteger(constants.logEventTypes.URL_REQUEST_START_JOB));
  assert.ok(Number.isInteger(constants.logEventPhase.PHASE_BEGIN));
  const hosts = new Map();
  for (const e of events) {
    if (e.type !== constants.logEventTypes.URL_REQUEST_START_JOB ||
        e.phase !== constants.logEventPhase.PHASE_BEGIN ||
        !/^https?:/.test(e.params?.url)) continue;
    const {hostname} = new URL(e.params.url);
    hosts.set(hostname, (hosts.get(hostname) || 0) + 1);
  }
  console.log(JSON.stringify({engine, seconds, requestStarts: Object.fromEntries([...hosts].sort())}));
  for (const host of ['dandy-site-checks.dannykim32.workers.dev', 'dannykim32.github.io',
    'haveibeenpwned.com', 'api.github.com', 'github.com']) {
    assert.ok(!hosts.has(host), 'Unexpected request to ' + host);
  }
} finally {
  await browser?.close();
  await rm(home, {recursive: true, force: true, maxRetries: 5});
}

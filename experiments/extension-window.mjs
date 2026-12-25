// SPDX-License-Identifier: MPL-2.0
// A regular extension window must not silently create a persistent Space.
// Compare against a one-window launch. All pages and form text are fictional.
import assert from 'node:assert/strict';
import {once} from 'node:events';
import {mkdir, mkdtemp, readFile, rm, writeFile} from 'node:fs/promises';
import {createServer} from 'node:http';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {launch} from './browser-probes.mjs';

const [src, binary] = process.argv.slice(2);
if (!src || !binary) throw new Error('Usage: node experiments/extension-window.mjs CHROMIUM_SRC Dandy.app');

async function run(extra) {
  const home = await mkdtemp(join(tmpdir(), 'dandy-window-'));
  const ext = join(home, 'fixture');
  let browser, loads = 0;
  const server = createServer((req, res) => {
    if (req.url === '/draft') loads++;
    res.setHeader('Content-Type', 'text/html');
    res.end('<title>Local document</title><textarea></textarea><script>window.stamp = crypto.randomUUID()</script>');
  });
  try {
    server.listen(0, '127.0.0.1');
    await once(server, 'listening');
    const origin = `http://127.0.0.1:${server.address().port}`;
    await mkdir(ext);
    await writeFile(join(ext, 'manifest.json'), JSON.stringify({
      name: 'Window fixture', version: '1', manifest_version: 3,
      background: {service_worker: 'worker.js'},
    }));
    await writeFile(join(ext, 'worker.js'), 'chrome.runtime.onInstalled.addListener(() => {});');
    browser = await launch(src, binary, home, {}, {enableExtensions: [ext]});
    const target = await browser.waitForTarget(t =>
      t.type() === 'service_worker' && t.url().endsWith('/worker.js'), {timeout: 15000});
    const worker = await target.worker();
    const [draft] = await browser.pages();
    await draft.goto(origin + '/draft');
    await draft.type('textarea', 'Unsent draft');
    const documentState = () => draft.evaluate(() => [window.stamp, document.querySelector('textarea').value]);
    const initial = await documentState();
    const calendar = await browser.newPage();
    await calendar.goto(origin + '/calendar');
    if (extra) {
      const {left, right, id} = await worker.evaluate(async origin => {
        const [first] = await chrome.tabs.query({currentWindow: true, index: 0});
        const other = await chrome.windows.create({url: origin + '/second', type: 'normal'});
        return {left: first.windowId, right: other.id, id: first.id};
      }, origin);
      assert.notEqual(left, right);
      for (const destination of [right, left, right, left]) {
        const actual = await worker.evaluate(async (id, windowId) => {
          await chrome.tabs.move(id, {windowId, index: -1});
          const tab = await chrome.tabs.update(id, {active: true});
          return [tab.id, tab.windowId, tab.active];
        }, id, destination);
        assert.deepEqual(actual, [id, destination, true]);
        assert.deepEqual(await documentState(), initial);
      }
      await worker.evaluate(win => chrome.windows.remove(win), right);
      assert.equal(await worker.evaluate(async () => (await chrome.windows.getAll()).length), 1);
      assert.deepEqual(await documentState(), initial);
      assert.equal(loads, 1);
    }
    await browser.close();
    browser = null;
    const state = JSON.parse(await readFile(join(home, 'profile/Local State'), 'utf8'));
    return Object.values(state.personal.spaces).map(space => [space.name, space.profile]).sort();
  } finally {
    await browser?.close();
    server.close();
    await rm(home, {recursive: true, force: true, maxRetries: 5, retryDelay: 250});
  }
}
const baseline = await run(false);
assert.equal(baseline.length, 1);
assert.deepEqual(await run(true), baseline);
console.log('PASS four transfers with unsaved edits, one load, one Space after quit');

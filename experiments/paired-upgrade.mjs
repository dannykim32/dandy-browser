// SPDX-License-Identifier: MPL-2.0
// Run both hosts through Settings in a disposable home. No page content is
// requested. Compare scopes locally without printing a grant or profile path.
import assert from 'node:assert/strict';
import {appendFile, mkdir, mkdtemp, readFile, rm, writeFile} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {setTimeout as delay} from 'node:timers/promises';
import {launch} from './browser-probes.mjs';

const [src, previous, candidate] = process.argv.slice(2);
assert.ok(candidate, 'Supply CHROMIUM_SRC PREVIOUS_APP CANDIDATE_APP');
const home = await mkdtemp(join(tmpdir(), 'dandy-paired-'));
const codex = join(home, '.codex');
const claude = join(home, '.claude');
const env = {CODEX_HOME: codex, CLAUDE_CONFIG_DIR: claude, CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC: '1'};
const grants = new Map();
const configs = [join(codex, 'config.toml'), join(claude, 'settings.json')];
let bytes;

async function checkHost(page, client, host, initial) {
  const button = await page.waitForSelector('pierce/#' + host + ':not([disabled])', {timeout: 12000});
  if (initial) {
    assert.equal(await button.evaluate(e => e.textContent.trim()), 'Connect');
    await button.click();
  }
  await page.waitForFunction(e => e.textContent.trim() === 'Revoke', {timeout: 25000}, button);
  const info = await button.evaluate(e => e.closest('.cr-row').querySelector('.secondary').textContent.trim());
  assert.ok(info.includes('Until') && info.includes('Read current page'));
  const dir = join(home, 'Library/Application Support/Dandy Connectors', host);
  const binding = await readFile(join(dir, 'binding'), 'utf8');
  const adapter = join(dir, 'browser_mcp.py');
  for (let i = 0; i < 120 && !(await readFile(adapter)).equals(client); i++) await delay(100);
  assert.ok((await readFile(adapter)).equals(client), host + ' adapter did not refresh');
  if (initial) grants.set(host, {binding, info});
  const original = grants.get(host);
  assert.ok(original.binding === binding && original.info === info, host + ' grant changed');
}

try {
  for (const dir of [codex, claude]) await mkdir(dir, {mode: 0o700});
  for (const [index, app] of [previous, candidate, candidate].entries()) {
    const browser = await launch(src, app, home, env, {restoreSession: true});
    try {
      const page = await browser.newPage();
      await page.goto('chrome://settings/modelAccess');
      const client = await readFile(join(app, 'Contents/Resources/personal_model_bridge_mcp.py'));
      for (const host of ['codex', 'claude']) await checkHost(page, client, host, index === 0);
      // Do not restore a Settings WebUI while attaching on the next launch.
      await page.close();
    } finally {
      await browser.close();
    }
    if (index === 0) {
      await appendFile(configs[0], '\ndisabled_tools = ["open_page"]\n');
      await writeFile(configs[1], JSON.stringify({permissions: {deny: ['mcp__dandy__open_page']}}));
      bytes = await Promise.all(configs.map(f => readFile(f)));
    } else {
      for (const [i, file] of configs.entries()) {
        assert.ok(bytes[i].equals(await readFile(file)), 'Host restrictions changed');
      }
      console.log('PASS restart', index, 'both adapters, bindings, displayed scopes, expiry and host rules');
    }
  }
} finally {
  await rm(home, {recursive: true, force: true, maxRetries: 5});
}

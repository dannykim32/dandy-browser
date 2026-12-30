// SPDX-License-Identifier: MPL-2.0
// Run with the pinned Chromium source directory and a local Dandy.app.
// Never attach to an existing profile, import data or trigger an update.
import assert from 'node:assert/strict';
import {mkdtemp, rm} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {launch} from './browser-probes.mjs';

const [src, app] = process.argv.slice(2);
assert(src && app, 'Usage: node experiments/settings-navigation.mjs <src> <Dandy.app>');

const routes = new Map([
  ['dandyAppearance', '/appearance'],
  ['dandyAccess', '/modelAccess'],
  ['dandyResources', '/efficiency'],
  ['dandyAbout', '/help'],
]);

async function checkControl(page, id) {
  const element = await page.waitForSelector('pierce/#' + id, {
    visible: true, timeout: 8000,
  });
  const fits = await element.evaluate(el => {
    const bounds = el.getBoundingClientRect();
    return bounds.width > 0 && bounds.left >= 0 && bounds.right <= innerWidth + 1;
  });
  assert(fits, id + ' extends beyond the Settings viewport at ' + page.viewport().width);
  return element;
}

async function checkSettings(browser, width) {
  const page = await browser.newPage();
  const errors = [];
  page.on('pageerror', error => errors.push(error.message));
  await page.setViewport({width, height: 720});
  for (const [id, path] of routes) {
    await page.goto('chrome://settings/');
    await checkControl(page, 'dandyImport');
    const row = await checkControl(page, id);
    await row.click();
    await page.waitForFunction(target => location.pathname === target,
                               {timeout: 8000}, path);
    if (path === '/appearance') {
      for (const control of ['spaceColor', 'spaceIcon', 'smartNames']) {
        await checkControl(page, control);
      }
    }
    if (path === '/modelAccess') {
      const requirements = await checkControl(page, 'setupRequirements');
      const summary = await requirements.$('summary');
      await summary.click();
      assert(await requirements.evaluate(el => {
        const link = el.querySelector('a');
        return el.open && el.textContent.includes('Python 3.9') &&
          link.href === 'https://www.python.org/downloads/macos/' &&
          link.relList.contains('noreferrer') && link.getBoundingClientRect().right <= innerWidth;
      }));
      for (const id of ['codex', 'claude']) await checkControl(page, id);
    }
    if (path === '/help') {
      await checkControl(page, 'dandyBuild');
      await checkControl(page, 'reportDandy');
    }
  }
  assert.deepEqual(errors, []);
  await page.close();
  console.log('Settings routes and controls passed at ' + width + 'px');
}

const home = await mkdtemp(join(tmpdir(), 'dandy-navigation-'));
try {
  const browser = await launch(src, app, home);
  try {
    for (const width of [460, 1060]) await checkSettings(browser, width);
  } finally {
    await browser.close();
  }
} finally {
  await rm(home, {recursive: true, force: true});
}

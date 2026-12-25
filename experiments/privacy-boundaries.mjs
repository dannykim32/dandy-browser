// SPDX-License-Identifier: MPL-2.0
// Serve every test resource from an isolated HTTP proxy. There is no upstream.
// Record only comparisons, never the pixels or a persistent fingerprint.
import assert from 'node:assert/strict';
import {once} from 'node:events';
import {mkdtemp, rm} from 'node:fs/promises';
import {createServer} from 'node:http';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {launch, warmComponents} from './browser-probes.mjs';

const [src, binary, mode] = process.argv.slice(2);
if (!src || !binary || (mode && mode !== '--warm-components')) {
  throw Error('Expected Chromium source, executable or Dandy.app, and optional --warm-components');
}
const sites = ['garden.test', 'orchard.test', 'meadow.test'];
// Only count attempted HTTPS tunnels. No DNS lookup, TLS handshake or
// third-party script is needed. A denied tunnel is a positive network attempt.
const scripts = {
  control: 'https://static.control.test/control.js',
  analytics: 'https://www.google-analytics.com/analytics.js',
  pixel: 'https://connect.facebook.net/en_US/fbevents.js',
};
const tunnels = new Set();
const proxy = createServer((req, res) => {
  const url = new URL(req.url, 'http://invalid.test');
  if (!sites.includes(url.hostname) || url.pathname !== '/') return res.writeHead(404).end();
  res.writeHead(200, {'Cache-Control': 'no-store', 'Content-Type': 'text/html'});
  res.end('<!doctype html><title>Local fixture</title><body>Local fixture</body>');
});
proxy.on('connect', (req, socket) => {
  tunnels.add(req.url);
  // Chromium may abandon a speculative connection before receiving a reply.
  socket.on('error', () => socket.destroy());
  socket.end('HTTP/1.1 403 Forbidden\r\nConnection: close\r\nContent-Length: 0\r\n\r\n');
});

const home = await mkdtemp(join(tmpdir(), 'dandy-boundaries-'));
async function run() {
  const browser = await launch(src, binary, home, {}, {
    enableExtensions: true, localProxyPort: proxy.address().port,
  });
  try {
    const page = await browser.newPage();
    const drawings = [];
    for (const site of [...sites, sites[0]]) {
      await page.goto('http://' + site + '/');
      assert.equal(await page.title(), 'Local fixture');
      const draw = () => page.evaluate(() => {
        const canvas = document.createElement('canvas');
        canvas.width = 300;
        canvas.height = 80;
        const ctx = canvas.getContext('2d');
        ctx.fillStyle = '#008a6a';
        ctx.fillRect(16, 10, 220, 50);
        ctx.font = '24px sans-serif';
        ctx.fillStyle = '#fbd14f';
        ctx.fillText('Dandy • 123', 24.5, 42.5);
        return canvas.toDataURL();
      });
      const first = await draw();
      assert(first.startsWith('data:image/png;base64,') && first.length > 500);
      assert.equal(first === await draw(), true, 'Same-page control changed');
      drawings.push(first);
    }
    assert.equal(drawings[0] === drawings.pop(), true, 'Same-site control changed');
    tunnels.clear();
    const errors = new Map();
    page.on('requestfailed', request => errors.set(request.url(), request.failure()?.errorText));
    const outcomes = await page.evaluate(async urls => {
      const events = [];
      for (const url of urls) {
        events.push(await new Promise(resolve => {
          const script = document.createElement('script');
          script.onload = () => resolve('load');
          script.onerror = () => resolve('error');
          script.src = url;
          document.body.appendChild(script);
        }));
      }
      return events;
    }, Object.values(scripts));
    const attempts = {};
    for (const [name, url] of Object.entries(scripts)) {
      attempts[name] = {
        event: outcomes.shift(),
        reachedProxy: tunnels.has(new URL(url).hostname + ':443'),
        error: errors.get(url) ?? 'no failure event',
      };
    }
    assert(attempts.control.reachedProxy, 'Third-party control failed');
    return {drawings, attempts};
  } finally {
    await browser.close();
  }
}
try {
  proxy.listen(0, '127.0.0.1');
  await once(proxy, 'listening');
  if (mode) await warmComponents(src, binary, home);
  const first = await run();
  const second = await run();
  console.log(JSON.stringify({
    bootstrapSeconds: mode ? 40 : 0, sites: sites.length,
    sessions: [first, second].map(({drawings, attempts}) => ({
      distinctDrawings: new Set(drawings).size, attempts,
    })),
    changedOnRestart: first.drawings.filter((x, i) => x !== second.drawings[i]).length,
  }));
} finally {
  await new Promise(resolve => proxy.close(resolve));
  await rm(home, {recursive: true, force: true, maxRetries: 5});
}

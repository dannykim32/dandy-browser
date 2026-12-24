// SPDX-License-Identifier: MPL-2.0
// Local regression cases for real MCP failures. No account or remote service.
import assert from 'node:assert/strict';

export function respond(req, res) {
  res.setHeader('Content-Type', 'text/html');
  switch (req.url) {
    case '/slow':
      return setTimeout(() => res.end('<main>Dispatch number 722</main>'), 1650);
    case '/json':
      res.setHeader('Content-Type', 'application/json');
      return res.end(JSON.stringify({values: 'x'.repeat(3500), marker: 'end'}));
    case '/text':
      res.setHeader('Content-Type', 'text/plain');
      return res.end('a'.repeat(5000));
    case '/empty':
      return res.end('<main></main>');
    case '/late-empty':
      return setTimeout(() => { res.writeHead(204); res.end(); }, 1450);
    case '/nocontent':
      res.writeHead(204);
      return res.end();
    case '/redirect':
      res.writeHead(302, {Location: 'http://localhost:' + req.socket.localPort + '/destination?secret-marker'});
      return res.end();
    case '/attachment':
      res.writeHead(200, {'Content-Disposition': 'attachment; filename="fixture.txt"'});
      return res.end('synthetic download');
    case '/superseded':
      // Commit the first document, then navigate away before parsing finishes.
      res.write('<script>location.replace("/destination")</script>');
      return setTimeout(() => res.end('<main>Never ready</main>'), 2000);
    default:
      return res.end('<main>Replacement document</main>');
  }
}

export async function checkDiagnostics(call, origin, browser, page) {
  const open = (path, options) => call('open_page', {url: origin + path, ...options});
  const [slow, queued] = await Promise.all([
    open('/slow', {timeout_ms: 1000}),
    call('read_section', {query: 'Dispatch', wait_ms: 4000}),
  ]);
  assert.equal(slow.status, 'loading');
  assert.equal(slow.phase, 'navigation');
  assert(queued.queue_ms >= 500 && queued.tool_ms >= 0);
  assert(JSON.stringify(queued.items).includes('722'));
  assert.equal((await browser.pages()).length, 2);

  const json = await open('/json');
  assert.equal(json.http_status, 200);
  assert.equal(json.format, 'json');
  assert(json.excerpt.join('').includes('marker'));
  const text = await open('/text');
  assert.equal(text.format, 'text');
  assert.equal(text.scan_limited, true);
  assert.equal(text.excerpt.join('').length, 4096);
  assert.equal((await open('/empty')).preview_state, 'no_visible_text');
  await assert.rejects(open('/superseded'), /replaced/);
  await assert.rejects(call('read_section', {query: 'Replacement'}), /replaced/);
  assert.equal((await open('/late-empty', {timeout_ms: 1000})).status, 'loading');
  await assert.rejects(open('/json'), /still loading/);
  await assert.rejects(call('read_section', {query: 'anything', wait_ms: 3000}), /HTTP 204/);
  await assert.rejects(open('/nocontent'), /HTTP 204/);
  await assert.rejects(open('/redirect'), err =>
    /localhost/.test(err.message) && !/secret-marker|destination/.test(err.message));
  const session = await browser.target().createCDPSession();
  await session.send('Browser.setDownloadBehavior', {behavior: 'deny'});
  await assert.rejects(open('/attachment'), /download/);
  assert.equal(page.url(), 'chrome://settings/modelAccess');
  assert.equal(await page.evaluate(() => document.visibilityState), 'visible');
  console.log('PASS slow navigation, queued read, JSON, text cap, empty preview, replacement, 204, redirect, download');
}

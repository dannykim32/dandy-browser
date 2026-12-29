// SPDX-License-Identifier: MPL-2.0
// Local regression cases for real MCP failures. No account or remote service.
import assert from 'node:assert/strict';

export function respond(req, res) {
  res.setHeader('Content-Type', 'text/html; charset=utf-8');
  switch (req.url) {
    case '/citations/private-marker':
      return res.end(`<main>
        <article><a href="https://x.com/demo/status/21?token=private-marker#private-marker">Posted</a><p>Rocketship</p></article>
        <a href="https://user:private-marker@x.com/demo/status/25">Credentials</a>
        <a href="https://x.com/messages/private-marker">Private</a>
        <a href="https://github.com/user/repo/issues/452?ref=private-marker">Issue</a>
        <a href="https://x.com.invalid/user/status/3">Spoof</a>
        <a hidden href="https://x.com/demo/status/26">Hidden</a>
        <a href="https://internal.invalid/secret/private-marker">Invite</a>
        <input value="private-marker"><input type="password" value="private-marker">
      </main>`);
    case '/late-control':
      return res.end(`<main>Loading</main><script>
        setTimeout(() => {
          document.querySelector('main').innerHTML = '<button>View details</button>';
        }, 1100);
      </script>`);
    case '/context':
      return res.end(`<main>
        <p>Launch in <code>--visible</code> mode for a window.</p>
        <div>€<!-- split -->29.99</div>
        <div>Qty<!-- split -->42<button>Order</button></div>
        <p>Private paragraph</p><input value="never expose this">
        <p>Protect <code>--secret</code><span hidden>hidden text</span> values.</p>
        <p>Another <code>--visible</code> example.</p>
        <p>Last <code>--visible</code> line.</p>
        <p>One more <code>--visible</code> line.</p>
        <p>Isolated <code>--masked</code><input type=password value="private input"> suffix.</p>
        <table aria-label="Sample"><tr><th>Key</th><th>Value</th></tr><tr><td>--row</td><td>42</td></tr></table>
      </main>`);
    case '/slow':
      return setTimeout(() => res.end('<main>Dispatch number 722</main>'), 1650);
    case '/stream':
      res.setHeader('Content-Type', 'application/json');
      res.write('{"details":"' + 'x'.repeat(2048));
      return setTimeout(() => res.end('","marker":"complete"}'), 3200);
    case '/dashboard':
      return res.end(`<main>Dashboard</main><script>
        addEventListener('beforeunload', () => {});
        addEventListener('load', () => history.replaceState({}, '', '/explore'));
      </script>`);
    case '/isolated-json':
      res.setHeader('Content-Type', 'application/json');
      res.setHeader('Content-Security-Policy', 'sandbox');
      return res.end(JSON.stringify({marker: 'isolated'}));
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
    case '/app?view=queue':
    case '/app?view=other':
    case '/app?view=twice':
      // Some apps bootstrap at their root and restore the route with
      // history.replaceState before DOMContentLoaded.
      res.write(`<script>location.replace('/${new URL(req.url, 'http://localhost').search}')</script>`);
      return setTimeout(() => res.end('<main>Old page</main>'), 750);
    case '/?view=twice':
      res.write(`<script>location.replace('/?view=restore')</script>`);
      return setTimeout(() => res.end('Intermediate page'), 750);
    case '/?view=restore':
      return res.end(`<script>history.replaceState(null, '', '/app?view=twice')</script>
        <main>Work queue</main>`);
    case '/?view=queue':
    case '/?view=other':
      return res.end(`<script>history.replaceState(null, '', '/app?view=queue')</script>
        <main>Work queue</main>`);
    case '/superseded':
      // Commit the first document, then navigate away before parsing finishes.
      res.write('<script>location.replace("/destination")</script>');
      return setTimeout(() => res.end('<main>Never ready</main>'), 2000);
    default:
      return res.end('<main>Replacement document</main>');
  }
}

export async function checkDiagnosticCitations(call, rpc, origin) {
  await call('open_page', {url: origin + '/citations/private-marker', preview: false});
  const post = (await call('find_controls', {query: 'Posted'})).items[0];
  assert(post.ref);
  for (const [name, args, count] of [
    ['get_links', {}, 2],
    ['get_links', {ref: post.ref}, 1],
    ['get_links', {query: 'Rocketship'}, 1],
    ['get_page_address', {}, 0],
  ]) {
    const reply = await rpc('tools/call', {name, arguments: args});
    // Inspect both the text and structured MCP representations.
    assert(!/private-marker|internal\.invalid|127\.0\.0\.1/.test(JSON.stringify(reply)));
    const result = reply.structuredContent.result;
    if (count) {
      assert.equal(result.items.length, count);
      assert.equal(result.items[0].url, 'https://x.com/demo/status/21');
      if (count === 2) assert.equal(result.items[1].url, 'https://github.com/user/repo/issues/452');
    } else {
      assert.equal(result.withheld, true);
    }
  }
  await call('finish_task', {});
  console.log('PASS citation filtering in text and structured MCP responses');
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

  const stream = await open('/stream', {timeout_ms: 1000});
  assert.equal(stream.status, 'loading');
  assert.equal(stream.phase, 'document');
  assert.equal(stream.http_status, 200);
  assert.equal(stream.format, 'json');
  for (const tool of ['outline_page', 'find_controls', 'read_section']) {
    await assert.rejects(call(tool, {query: 'marker'}), /Assistant tab is navigating/);
  }
  const loaded = await call('read_section', {query: 'marker', wait_ms: 5000});
  assert(JSON.stringify(loaded.items).includes('complete'));
  assert.equal((await call('finish_task', {})).closed, 1);
  assert.equal((await browser.pages()).length, 1);
  for (let i = 0; i < 5; i++) {
    await open('/json', {read_after: 'absent', close_after_read: true, wait_ms: 0});
    assert.equal((await browser.pages()).length, 2);
  }
  assert.equal((await call('finish_task', {})).closed, 1);
  assert.equal((await browser.pages()).length, 1);

  await assert.rejects(open('/isolated-json', {timeout_ms: 1500}), /isolated origin/);
  await assert.rejects(call('read_section', {query: 'marker'}), /isolated origin/);
  assert.equal((await call('finish_task', {})).closed, 1);
  assert.equal((await browser.pages()).length, 1);

  for (let i = 0; i < 5; ++i) {
    assert.equal((await open('/dashboard')).status, 'ready');
    assert.equal((await browser.pages()).length, 2);
  }
  const dashboard = await call('finish_task', {});
  assert.equal(dashboard.closed + dashboard.closing, 1);
  for (let i = 0; i < 40 && (await browser.pages()).length > 1; ++i)
    await new Promise(resolve => setTimeout(resolve, 50));
  assert.equal((await browser.pages()).length, 1);

  const delayed = await open('/late-control', {find: 'View details', wait_ms: 5000});
  assert.equal(delayed.controls[0].name, 'View details');
  assert.equal((await browser.pages()).length, 2, 'Waiting must not reopen the page');
  const app = await open('/app?view=queue', {read_after: 'Work queue'});
  assert.equal(app.observation.items[0].text, 'Work queue');
  await assert.rejects(open('/app?view=other'), /replaced/);
  await assert.rejects(call('read_section', {query: 'Work queue'}), /replaced/);
  await assert.rejects(open('/app?view=twice'), /replaced/);
  const lookup = await open('/context', {read_after: '--visible'});
  const hits = lookup.observation.items;
  assert.equal(hits.length, 4);
  assert.deepEqual(hits[0].nearby, ['Launch in', '--visible', 'mode for a window.']);
  assert.equal(hits[3].nearby, undefined, 'Context must stay bounded');
  assert(!JSON.stringify(hits).includes('Private paragraph'));
  const price = await call('read_section', {query: '€'});
  assert.deepEqual(price.items[0].nearby, ['€', '29.99']);
  const mixed = await call('read_section', {query: 'Qty'});
  assert.equal(mixed.items[0].nearby, undefined, 'Control boundaries');
  const secret = await call('read_section', {query: '--secret'});
  assert.deepEqual(secret.items[0].nearby, ['Protect', '--secret', 'values.']);
  const masked = await call('read_section', {query: '--masked'});
  assert.equal(masked.items[0].nearby, undefined, 'Editor boundaries');
  const row = await call('read_section', {query: '--row'});
  assert.equal(row.items[0].cells[1].text, '42');
  assert.equal(row.items[0].nearby, undefined);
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
  console.log('PASS slow navigation, queued read, delayed control, route restoration, split text, JSON, text cap, empty preview, replacement, 204, redirect, download');
}

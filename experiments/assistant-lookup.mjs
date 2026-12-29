// SPDX-License-Identifier: MPL-2.0
// Compare two-call lookups with targeted opens, with and without tab cleanup.
// Use the bundled MCP adapter, local test content and an isolated host config.
import assert from 'node:assert/strict';
import {execFile, spawn} from 'node:child_process';
import {once} from 'node:events';
import {mkdir, mkdtemp, readFile, rm, writeFile} from 'node:fs/promises';
import {createServer} from 'node:http';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {createInterface} from 'node:readline';
import {fileURLToPath} from 'node:url';
import {promisify} from 'node:util';
import {launch} from './browser-probes.mjs';
import {checkPublicCitations} from './assistant-citations.mjs';
import {checkDiagnosticCitations, checkDiagnostics, respond} from './assistant-diagnostics.mjs';

const [src, binary, mode] = process.argv.slice(2);
if (!src || !binary || !['separate', 'combined', 'release', 'focus', 'queries', 'queries-kept', 'queries-delayed', 'queries-json', 'diagnostics', 'long-wait', 'public-citations'].includes(mode)) {
  throw new Error('Usage: node experiments/assistant-lookup.mjs CHROMIUM_SRC Dandy.app separate|combined|release|focus|queries|queries-kept|queries-delayed|queries-json|diagnostics|long-wait|public-citations');
}
const queries = mode.startsWith('queries');
const visible = mode === 'focus';
const release = visible || mode === 'release';
const measure = fileURLToPath(new URL('../scripts/measure_process_tree.py', import.meta.url));
const home = await mkdtemp(join(tmpdir(), 'lookup-probe-'));
const env = {HOME: home, CFFIXED_USER_HOME: home, CODEX_HOME: join(home, 'codex')};
let longRequests = 0;
const server = createServer((req, res) => {
  if (mode === 'long-wait' && req.url === '/report') {
    longRequests++;
    const timer = setTimeout(() => res.end('<main>Dispatch number 722</main>'), 100_000);
    res.on('close', () => clearTimeout(timer));
    return;
  }
  if (mode === 'diagnostics') return respond(req, res);
  const index = Number(queries ?
      new URL(req.url, 'http://fixture/').searchParams.get('q') : req.url.slice(1));
  if (mode === 'queries-json') {
    res.setHeader('Content-Type', 'application/json');
    return res.end(JSON.stringify({status: 'success', data: {
      result: [{time: `Last dispatch is at ${index + 8}:30.`}],
    }}));
  }
  res.setHeader('Content-Type', 'text/html');
  if (visible && req.url === '/hiring') {
    return res.end('<a href="/details" target="_blank">Job description</a>');
  }
  if (visible && req.url === '/details') {
    return res.end(`<button onclick="window.open('/popup','job','width=400,height=360')">Open role</button>`);
  }
  if (mode === 'queries-delayed') {
    return res.end(`<main>Loading</main><script>
      setTimeout(() => document.querySelector('main').textContent =
        'Last dispatch is at ${index + 8}:30.', 200);
    </script>`);
  }
  res.end(`<main><h1>Warehouse ${index}</h1><p>Last dispatch is at ${index + 8}:30.</p></main>`);
});

const monitor = join(home, 'monitor');
const done = join(home, 'done');
let browser, peer, watcher, observerExit, watchLines, original;
try {
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  await mkdir(env.CODEX_HOME);
  if (visible) {
    const source = fileURLToPath(new URL('./focus-monitor.m', import.meta.url));
    await promisify(execFile)('xcrun', ['clang', '-fobjc-arc', '-framework', 'AppKit', source, '-o', monitor]);
    original = (await promisify(execFile)(monitor)).stdout.trim();
  }
  const live = mode === 'public-citations';
  browser = await launch(src, binary, home, env, {
    headless: !visible && !live, prepareComponents: live,
  });
  const [page] = await browser.pages();
  await page.goto('chrome://settings/modelAccess');
  await (await page.waitForSelector('pierce/#site')).select('assistant-tabs');
  const connect = await page.waitForSelector('pierce/#codex:not([disabled])');
  await connect.click();
  await page.waitForFunction(el => el.textContent.trim() === 'Revoke', {timeout: 15000}, connect);

  const adapter = join(home, 'Library/Application Support/Dandy Connectors/codex/browser_mcp.py');
  peer = spawn('python3', [adapter, '--installed', 'codex'],
      {env: {...process.env, ...env}, stdio: ['pipe', 'pipe', 'inherit'], timeout: mode === 'long-wait' ? 135_000 : 90_000});
  const lines = createInterface({input: peer.stdout})[Symbol.asyncIterator]();
  let id = 0, lastProgress = 0;
  async function rpc(method, params) {
    const requestId = ++id;
    peer.stdin.write(JSON.stringify({jsonrpc: '2.0', id: requestId, method, params}) + '\n');
    let response = JSON.parse((await lines.next()).value);
    while (response.method === 'notifications/progress') {
      assert.equal(response.params.progressToken, params._meta.progressToken);
      assert(response.params.progress > lastProgress);
      lastProgress = response.params.progress;
      response = JSON.parse((await lines.next()).value);
    }
    assert.equal(response.id, requestId);
    assert(!response.error, JSON.stringify(response.error));
    assert(!response.result.isError, JSON.stringify(response.result.content));
    return response.result;
  }
  await rpc('initialize', {protocolVersion: '2025-06-18', clientInfo: {name: 'probe', version: '1'}});
  peer.stdin.write('{"jsonrpc":"2.0","method":"notifications/initialized"}\n');
  // Pre-reuse builds always opened a new tab. Keep their baseline reproducible.
  const tools = (await rpc('tools/list', {})).tools;
  const supportsReuse = !!tools.find(t => t.name === 'open_page')?.inputSchema.properties.new_tab;
  if (queries && mode !== 'queries-kept') assert(supportsReuse, 'Missing tab reuse support');
  let toolCalls = 0;
  async function call(name, args) {
    toolCalls++;
    return (await rpc('tools/call', {name, arguments: args})).structuredContent.result;
  }
  if (visible) {
    watcher = spawn(monitor, [original, String(browser.process().pid), done],
        {stdio: ['ignore', 'pipe', 'inherit']});
    watchLines = createInterface({input: watcher.stdout})[Symbol.asyncIterator]();
    observerExit = once(watcher, 'exit');
    assert.equal((await watchLines.next()).value, 'ready', 'Could not restore the original application');
  }
  if (mode === 'long-wait') {
    const url = `http://127.0.0.1:${server.address().port}/report`;
    const result = await rpc('tools/call', {name: 'open_page', arguments: {url},
        _meta: {progressToken: 'fixture'}});
    assert.equal(result.structuredContent.result.status, 'ready');
    assert(JSON.stringify(result.structuredContent.result.excerpt).includes('722'));
    assert(lastProgress >= 75);
    assert.equal(longRequests, 1);
    assert(JSON.stringify((await call('read_section', {query: 'Dispatch'})).items).includes('722'));
    assert.equal((await browser.pages()).length, 2);
    assert.equal(await page.evaluate(() => document.visibilityState), 'visible');
    console.log('PASS 100-second automatic wait, progress, one navigation and same-tab read');
  } else if (live) {
    await checkPublicCitations(browser, call);
  } else if (mode === 'diagnostics') {
    const origin = `http://127.0.0.1:${server.address().port}`;
    if (tools.some(tool => tool.name === 'get_links')) {
      await checkDiagnosticCitations(call, rpc, origin);
    }
    await checkDiagnostics(call, origin, browser, page);
  } else {
    const elapsed = [];
    const query = 'Last dispatch';
    const count = queries ? 50 : 10;
    const reuse = queries && mode !== 'queries-kept';
    for (let i = 0; i < count; i++) {
      const t = performance.now();
      const path = queries ? `api/query?q=${i}` : String(i);
      const url = `http://127.0.0.1:${server.address().port}/${path}`;
      const args = mode === 'separate' ? {url, preview: false} : {url, read_after: query};
      if (release) args.close_after_read = true;
      else if (!reuse && supportsReuse) args.new_tab = true;
      const opened = await call('open_page', args);
      const read = mode === 'separate' ? await call('read_section', {query, wait_ms: 1500}) :
          opened.observation;
      assert(JSON.stringify(read.items).includes(`at ${i + 8}:30`), `wrong response for request ${i}`);
      if (release) assert.equal(opened.closed, true);
      if (queries) {
        const tasks = (await browser.pages()).filter(tab => tab !== page);
        assert.equal(tasks.length, reuse ? 1 : i + 1);
        assert(tasks.some(tab => tab.url() === url));
        assert.equal(page.url(), 'chrome://settings/modelAccess');
      }
      elapsed.push(performance.now() - t);
      if (!visible) assert.equal(await page.evaluate(() => document.visibilityState), 'visible');
    }
    const remaining = (await browser.pages()).length - 1;
    assert.equal(remaining, release ? 0 : (reuse ? 1 : count));
    if (visible) {
      const url = `http://127.0.0.1:${server.address().port}/hiring`;
      const first = await call('open_page', {url, find: 'Job description'});
      const second = await call('open_page', {link_ref: first.controls[0].ref, find: 'Open role'});
      await call('activate_control', {ref: second.controls[0].ref});
      await browser.waitForTarget(t => t.url() === new URL('/popup', url).href, {timeout: 5000});
      await new Promise(resolve => setTimeout(resolve, 800));
      const others = (await browser.pages()).filter(p => p !== page);
      assert.deepEqual(others.map(p => new URL(p.url()).pathname).sort(), ['/details', '/popup']);
      for (const other of others) {
        assert.equal(await other.evaluate(() => document.visibilityState), 'hidden');
      }
      assert.equal(page.url(), 'chrome://settings/modelAccess');
      await writeFile(done, '');
      console.log((await watchLines.next()).value);
      assert.equal((await observerExit)[0], 0);
      console.log('PASS 10 lookups, direct link and sized popup');
    } else {
      const report = join(home, 'footprint.json');
      await new Promise(resolve => setTimeout(resolve, 2400));
      await promisify(execFile)('python3', [measure, '--pid', String(browser.process().pid),
          '--label', mode, '--samples', '7', '--interval', '0.6', '--report', report]);
      const bytes = JSON.parse(await readFile(report, 'utf8')).median_summed_physical_footprint_bytes;
      assert(bytes > 0);
      console.log(JSON.stringify({mode, matches: elapsed.length, toolCalls, remaining,
        physicalMiB: Math.round(bytes / 1048576), elapsedMs: elapsed.map(Math.round)}));
    }
  }
} finally {
  if (watcher && watcher.exitCode === null) watcher.kill();
  server.close();
  if (peer && peer.exitCode === null && peer.signalCode === null) {
    const exited = once(peer, 'exit');
    peer.stdin.end();
    await exited;
  }
  try {
    await browser?.close();
  } finally {
    // macOS helpers can finish a preference write as Chromium exits.
    await rm(home, {recursive: true, force: true, maxRetries: 5, retryDelay: 200});
  }
}

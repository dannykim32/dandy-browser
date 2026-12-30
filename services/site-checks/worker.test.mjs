// SPDX-License-Identifier: MPL-2.0
import assert from 'node:assert/strict';
import test from 'node:test';
import {handle} from './worker.mjs';

const key = 'mock-only';
const env = {SAFE_BROWSING_KEY: key, LIMITER: {limit: async () => ({success: true})}};
const field = (bytes, tag = 10) => String.fromCharCode(tag, bytes.length) + bytes;
const encode = raw => btoa(raw).replaceAll('+', '-').replaceAll('/', '_');
const names = field('mw-4b') + field('se-4b') + field('uws-4b');
const prefix = field('abcd');
const url = 'https://example.invalid/v5/';
function request(path = 'matches', body = encode(prefix), headers = {}) {
  return new Request(url + path, {method: 'POST', body, headers: {
    'content-type': 'application/octet-stream', 'cf-connecting-ip': '192.0.2.1', ...headers,
  }});
}

for (const [path, raw, method] of [
  ['lists', names, 'hashLists:batchGet'],
  ['lists', names + field('version', 18).repeat(3), 'hashLists:batchGet'],
  ['matches', prefix + field('efgh'), 'hashes:search'],
]) {
  test('only approved data goes upstream for ' + path + ' length ' + raw.length, async () => {
    let captured;
    const result = await handle(request(path, encode(raw), {'X-Other': 'ignore'}), env, async (dest, init) => {
      captured = {dest, init};
      return new Response('proto', {headers: {'set-cookie': 'ignore'}});
    });
    assert.equal(result.status, 200);
    assert.equal(captured.dest, 'https://safebrowsing.googleapis.com/v5/' + method +
      '?$req=' + encode(raw) + '&$ct=application/x-protobuf');
    assert.deepEqual(captured.init.headers, {'X-Goog-Api-Key': key, 'User-Agent': 'Dandy/1'});
    assert.equal(captured.init.redirect, 'error');
    assert.equal(result.headers.get('cache-control'), 'no-store');
    assert.equal(result.headers.get('set-cookie'), null);
    assert.equal(await result.text(), 'proto');
  });
}

async function rejected(req, status = 400, config = env) {
  let contacted = false;
  const r = await handle(req, config, async () => { contacted = true; });
  assert.equal(contacted, false);
  assert.equal(r.status, status);
  assert.equal(await r.text(), '');
}
test('no generic proxy, URLs, credentials, or browser-origin requests', async () => {
  await rejected(request('other'), 404);
  await rejected(request('matches?key=x'));
  await rejected(new Request(url+'lists'));
  for (const h of ['Origin', 'Cookie', 'Authorization', 'Content-Encoding', 'Content-Type']) {
    await rejected(request('matches', encode(prefix), {[h]: 'ignored'}));
  }
});
test('reject arbitrary bytes, URL strings, invalid fields and overlong bodies', async () => {
  for (const value of ['','&&','X'.repeat(2049),encode(field('https://example.org')),
                       encode(field('abcd',18)),encode(prefix+prefix),
                       encode(prefix.slice(0,-1)),encode(prefix+'x'),encode(field('abc'))]) {
    await rejected(request('matches', value));
  }
});
test('only three public lists with bounded version fields', async () => {
  for (const value of [names.slice(0,7), names+field('mw-4b'),names+field('v',18).repeat(4),
                       names.replace('mw-4b','other'),field('v',18)+names]) {
    await rejected(request('lists', encode(value)));
  }
});
test('fail closed when deployment is incomplete or limited', async () => {
  await rejected(request(),503,{LIMITER:env.LIMITER});
  await rejected(request(),503,{SAFE_BROWSING_KEY:key});
  await rejected(request(),429,{...env,LIMITER:{limit:async()=>({success:false})}});
  await rejected(request(),503,{...env,LIMITER:{limit:async()=>{throw Error(key);}}});
});
test('no forwarding error bodies, empty or oversized responses', async () => {
  for (const send of [async()=>{throw Error(key);}, async()=>new Response(key,{status:403}),
                      async()=>new Response(null),async()=>new Response(new Uint8Array(262145))]) {
    const r=await handle(request(), env, send);
    assert.equal(r.status,502);
    assert.equal(await r.text(),'');
  }
});

// SPDX-License-Identifier: MPL-2.0
// Google Safe Browsing v5 local-list mode. Never forward client headers, URLs,
// cookies, error bodies, or arbitrary protobufs. No request logging or storage.
const names = new Set(['se-4b', 'mw-4b', 'uws-4b']);
const upstream = 'https://safebrowsing.googleapis.com/v5/';
const mime = 'application/octet-stream';
const maxInput = 2048;
const headers = {'Cache-Control': 'no-store', 'Content-Type': mime,
                 'X-Content-Type-Options': 'nosniff'};
const fail = status => new Response(null, {status, headers});

// Chromium sends canonical padded base64url. The accepted subset of the
// protocol uses length-delimited fields with single-byte tags and lengths.
function valid(encoded, lookup) {
  if (!encoded || encoded.length > maxInput || !/^[A-Za-z0-9_-]+={0,2}$/.test(encoded)) return false;
  let data;
  try {
    data = atob(encoded.replaceAll('-', '+').replaceAll('_', '/'));
  } catch {
    return false;
  }
  if (btoa(data).replaceAll('+', '-').replaceAll('/', '_') !== encoded) return false;
  const seen = new Set();
  let versions = 0;
  for (let i = 0; i < data.length;) {
    const tag = data.charCodeAt(i++);
    const len = data.charCodeAt(i++);
    if (!(len > 0 && len < 128 && i + len <= data.length)) return false;
    const value = data.slice(i, i + len);
    i += len;
    if (lookup) {
      if (tag !== 10 || len !== 4 || seen.size >= 128 || seen.has(value)) return false;
    } else if (tag === 18) {
      if (seen.size !== names.size || ++versions > names.size) return false;
      continue;
    } else if (tag !== 10 || !names.has(value) || seen.has(value)) {
      return false;
    }
    seen.add(value);
  }
  return lookup ? seen.size > 0 : seen.size === names.size;
}

async function limited(body, limit) {
  if (!body) throw Error();
  const reader = body.getReader();
  let size = 0;
  const chunks = [];
  for (;;) {
    const {done, value} = await reader.read();
    if (done) break;
    size += value.byteLength;
    if (size > limit) {
      await reader.cancel();
      throw Error();
    }
    chunks.push(value);
  }
  const bytes = new Uint8Array(size);
  let pos = 0;
  for (const chunk of chunks) {
    bytes.set(chunk, pos);
    pos += chunk.byteLength;
  }
  return bytes;
}

export async function handle(request, env, send = fetch) {
  const url = new URL(request.url);
  const lookup = url.pathname === '/v5/matches';
  if (!lookup && url.pathname !== '/v5/lists') return fail(404);
  if (url.protocol !== 'https:' || url.search || request.method !== 'POST' ||
      request.headers.get('content-type') !== mime ||
      ['origin', 'cookie', 'authorization', 'content-encoding'].some(h => request.headers.has(h))) {
    return fail(400);
  }
  const ip = request.headers.get('cf-connecting-ip');
  if (!ip || !env.SAFE_BROWSING_KEY || !env.LIMITER) return fail(503);
  try {
    if (!(await env.LIMITER.limit({key: ip})).success) return fail(429);
  } catch {
    return fail(503);
  }
  let encoded;
  try {
    const input = await limited(request.body, maxInput);
    encoded = new TextDecoder('utf-8', {fatal: true, ignoreBOM: true}).decode(input);
    if (!valid(encoded, lookup)) return fail(400);
  } catch {
    return fail(400);
  }
  const method = lookup ? 'hashes:search' : 'hashLists:batchGet';
  try {
    const r = await send(upstream + method + '?$req=' + encoded + '&$ct=application/x-protobuf', {
      headers: {'X-Goog-Api-Key': env.SAFE_BROWSING_KEY, 'User-Agent': 'Dandy/1'},
      redirect: 'error', cache: 'no-store',
      signal: AbortSignal.timeout(lookup ? 3000 : 20000),
    });
    if (r.status !== 200) {
      await r.body?.cancel();
      return fail(r.status === 429 ? 429 : 502);
    }
    const bytes = await limited(r.body, lookup ? 256 * 1024 : 5 * 1024 * 1024);
    return bytes.length ? new Response(bytes, {headers}) : fail(502);
  } catch {
    return fail(502);
  }
}

export default {fetch: (request, env) => handle(request, env)};

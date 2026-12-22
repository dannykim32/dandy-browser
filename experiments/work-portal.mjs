// SPDX-License-Identifier: MPL-2.0
// Synthetic Work and Personal sessions for browser comparisons. No real logins.
import {randomBytes} from 'node:crypto';
import {createServer} from 'node:http';

const links = Array.from({length: 24}, (_, i) =>
  `<a href="/help/${i + 1}">Reference ${i + 1}</a>`).join(' ');

function table(label, value) {
  return `<table><caption>${label}</caption><thead><tr><th>Tier</th><th>Close</th></tr></thead>` +
    `<tbody><tr><td>Priority</td><td>18:30</td></tr><tr><td>Standard</td><td>${value}</td></tr></tbody></table>`;
}

function page({pathname, searchParams}, account, trial) {
  const work = account === 'Work';
  const key = (work ? 231 : 961) + trial * 13;
  switch (pathname) {
    case '/home':
      return `<h1>Dashboard</h1><p>Account reference ${work ? 'Juniper' : 'Citrine'}</p>`;
    case '/queue':
      return '<h1>Review requests</h1><p>Calendar refresh · Unassigned</p>' +
        `<p>Search indexing · Assigned to you · REV-${key}</p><p>Search suggestions · Closed · REV-572</p>`;
    case '/delivery':
      return '<h1>Pickup windows</h1>' + table('Depot', (work ? '16:' : '09:') + (10 + trial)) +
        table('Partner', (work ? '20:' : '11:') + (30 + trial));
    case '/billing':
      return `<h1>Billing</h1><a href="/invoice?trial=${trial}">Manage invoices</a>`;
    case '/invoice':
      return `<h1>Current invoice</h1><p>Invoice code INV-${key}</p>`;
    case '/search':
      return `<h1>Search issues</h1><form><input type="hidden" name="trial" value="${trial}">` +
        '<label>Issue number <input type="search" name="q"></label><button>Find issue</button></form>' +
        (searchParams.get('q') === 'DS-84' ? `<p>Resolution FIX-${key}</p>` : '');
  }
}

export function createPortal() {
  const sessions = new Map();
  const server = createServer((req, res) => {
    res.setHeader('Content-Type', 'text/html; charset=utf-8');
    res.setHeader('Cache-Control', 'no-store');
    const origin = 'http://127.0.0.1:' + server.address().port;
    const url = URL.parse(req.url, origin);
    if (!url || url.origin !== origin || req.headers.host !== url.host || req.method !== 'GET') {
      return res.writeHead(400).end();
    }
    if (url.pathname === '/signin') {
      const account = url.searchParams.get('as');
      if (!['Work', 'Personal'].includes(account)) return res.writeHead(400).end();
      const sid = randomBytes(20).toString('hex');
      sessions.set(sid, account);
      return res.writeHead(303, {
        'Set-Cookie': `sid=${sid}; HttpOnly; SameSite=Lax; Path=/`,
        Location: '/home',
      }).end();
    }
    const account = sessions.get(req.headers.cookie?.match(/(?:^|; *)sid=([a-f0-9]+)(?:;|$)/)?.[1]);
    if (!account) return res.writeHead(401).end('<h1>Sign in required</h1>');
    const trial = url.searchParams.get('trial') ?? '0';
    if (!/^[0-9]$/.test(trial)) return res.writeHead(400).end();
    const content = page(url, account, Number(trial));
    if (!content) return res.writeHead(404).end();
    res.end(`<!doctype html><title>Studio | ${account}</title><header>${account}</header>` +
      `<main>${content}</main><footer><nav>${links}</nav></footer>`);
  });
  return server;
}

if (import.meta.main) {
  const server = createPortal();
  server.listen(0, '127.0.0.1', () => {
    const origin = 'http://127.0.0.1:' + server.address().port;
    console.log('Use two disposable browser profiles. Press Ctrl-C to stop.');
    for (const account of ['Work', 'Personal']) console.log(account, origin + '/signin?as=' + account);
  });
}

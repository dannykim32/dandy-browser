// SPDX-License-Identifier: MPL-2.0
// Opt-in live check. Only use public pages in the launcher's empty profile.
// The DOM is an independent test oracle. The connector only sees page tools.
import assert from 'node:assert/strict';
import {setTimeout as delay} from 'node:timers/promises';

function checkResults(items) {
  assert(items.length > 0 && items.length <= 24);
  for (const item of items) {
    const u = new URL(item.url);
    assert(u.protocol === 'https:' && !u.username && !u.password);
    assert(!u.port && !u.search && !u.hash);
    assert(Object.keys(item).every(key => ['url', 'article'].includes(key)));
  }
}

async function verifyPostText(browser, call, profile) {
  const tab = (await browser.pages()).find(p => p.url() === profile);
  assert(tab, 'X profile unavailable');
  const posts = await tab.evaluate(() => {
    const distinct = new Map();
    for (const article of document.querySelectorAll('article,[role=article]')) {
      const anchor = [...article.querySelectorAll('a[href*="/status/"]')]
          .find(a => /^\/\w+\/status\/\d+$/.test(a.pathname));
      if (!anchor) continue;
      const walker = document.createTreeWalker(article, NodeFilter.SHOW_TEXT);
      for (let n = walker.nextNode(); n; n = walker.nextNode()) {
        if (!n.parentElement.getClientRects().length) continue;
        const phrase = n.textContent.match(/[a-zA-Z][a-zA-Z ,'-]{15,40}/)?.[0].trim();
        if (!phrase) continue;
        distinct.set(new URL(anchor.pathname, location.origin).href, phrase);
        break;
      }
    }
    return [...distinct].slice(0, 5);
  });
  assert(posts.length, 'No public posts available for comparison');
  for (const [expected, query] of posts) {
    const {items} = await call('get_links', {query});
    checkResults(items);
    assert(items.some(item => item.url === expected), 'Article link missing');
  }
  console.log('X text to distinct post links verified:', posts.length);
}

export async function checkPublicCitations(browser, call) {
  for (const url of [
    'https://github.com/microsoft/vscode/issues',
    'https://en.wikipedia.org/wiki/Web_browser',
    'https://developer.mozilla.org/en-US/docs/Web/HTML',
    'https://docs.python.org/3/library/',
    'https://x.com/NASA',
  ]) {
    const host = new URL(url).hostname;
    const social = host === 'x.com';
    const filter = social ? {query: '/status/'} : {};
    try {
      const open = await call('open_page', {url, preview: false, timeout_ms: 30000});
      assert(open.http_status === 200, host + ' did not serve the public page');
      let links;
      for (let attempt = 0; attempt < 10; ++attempt) {
        await delay(900);
        links = await call('get_links', filter);
        if (links.items.length && (!social || links.items.length >= 5)) break;
      }
      checkResults(links.items);
      if (links.next_offset) {
        const next = await call('get_links', {...filter, offset: links.next_offset});
        checkResults(next.items);
      }
      const sameSite = links.items.filter(item => new URL(item.url).hostname === host);
      assert(sameSite.length, host + ' needs same-site citations');
      // Never follow an arbitrary external link from public page content.
      const target = sameSite[0].url;
      const subset = await call('get_links', {query: new URL(target).pathname});
      assert(subset.items.some(item => item.url === target));
      if (social) await verifyPostText(browser, call, url);
      const follow = social || host === 'github.com';
      if (follow) {
        await call('open_page', {url: target, preview: false, timeout_ms: 30000});
      }
      const address = await call('get_page_address', {});
      assert(address.url === (follow ? target : url), host + ' address mismatch');
      console.log('Verified', host, 'first page:', links.items.length);
    } finally {
      await call('finish_task', {});
    }
  }
}

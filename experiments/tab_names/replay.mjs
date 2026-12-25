// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
// Replay public HTML snapshots without running their scripts or subresources.
// Collect the public title, first eligible heading and local suggestion.
// Never load a signed-in profile or allow subresource requests.
import {readFileSync, writeFileSync} from 'node:fs';
import {createHash} from 'node:crypto';
import {join} from 'node:path';
import {pathToFileURL} from 'node:url';
const [dir, exe, modulePath] = process.argv.slice(2);
const {default: puppeteer} = await import(pathToFileURL(modulePath));
const source = readFileSync(new URL('../../personal/smart_tab_names.cc', import.meta.url), 'utf8');
const rule = source.match(/kLocalName\[\] =\s*uR"JS\(([\s\S]*?)\)JS";/)[1];
const probe = rule.replace('let subject = heading();', 'return heading();');
if (probe === rule) throw Error('Missing heading probe');
const html = join(dir, 'html');
const cases = JSON.parse(readFileSync(join(html, 'manifest.json'))).filter(r => r.sha256);
const mock = new Map();
// Separate stress suite. These template pages all contain a record number.
// Never pool them with observations from public sites.
const groups = [
  ['tracker','Issues | Workspace','Fix login for team','T'],
  ['reports','Analytics overview for the entire organization','Report for region','R'],
  ['docs','Untitled','Planning document','D'],
  ['orders','Customer order management dashboard','Order','PO'],
  ['library','Search results','Book','B'],
  ['travel','Flight search results · All available options','Flight','AX'],
  ['notes','Workspace','Meeting','M'],
  ['support','Support center | All open tickets and requests','Ticket','S'],
  ['catalog','Catalog','Item','C'],
];
for (const [host,title,topic,prefix] of (process.argv.includes("--holdout") ? [] : groups)) {
  for (let i=0; i<100; ++i) {
    const cue = prefix + (1000 + ((i*73+31)%100));
    const id = host + i;
    const row = {id,host:host+'.test',url:'https://'+host+'.test/'+i,cue,synthetic:true};
    const label = i%4 === 0 ? topic+' '+cue : cue+' '+topic;
    const original = i%5 === 0 ? label : title;
    mock.set(id, '<!doctype html><title>'+original+'</title><main><h1>'+label+'</h1></main>');
    cases.push(row);
  }
}
const browser = await puppeteer.launch({executablePath:exe, headless:true, pipe:true,
  args:['--use-mock-keychain','--disable-background-networking','--disable-component-update',
        '--host-resolver-rules=MAP * ~NOTFOUND','--no-first-run','--no-default-browser-check']});
try {
  const rows = [];
  const worker = async () => {
    const page = await browser.newPage();
    let current, body;
    await page.setRequestInterception(true);
    page.on('request', request => {
      if (request.frame() === page.mainFrame() && request.url() === current &&
          request.isNavigationRequest()) {
        request.respond({status:200,contentType:'text/html; charset=utf-8',body,
          headers:{'Content-Security-Policy':"default-src 'none'; style-src 'unsafe-inline'; form-action 'none'; base-uri 'none'; sandbox allow-same-origin"}});
      } else request.abort();
    });
    while (cases.length) {
      const row = cases.shift();
      body = mock.get(row.id) || readFileSync(join(html, row.id+'.html'));
      if (!row.synthetic && createHash('sha256').update(body).digest('hex') !== row.sha256)
        throw Error('Changed capture '+row.id);
      current = new URL(row.url).href;
      await page.goto(current,{waitUntil:'domcontentloaded',timeout:12000});
      const data = await page.evaluate('(() => ({title:document.title.trim().slice(0,512),heading:'+probe+',suggestion:'+rule+'}))()');
      rows.push({...row, ...data});
    }
  };
  await Promise.all(Array.from({length:4}, worker));
  rows.sort((a,b)=>a.id.localeCompare(b.id,'en'));
  writeFileSync(join(dir,'local.json'),JSON.stringify(rows,null,2));
  for (const mock of [false,true]) {
    const subset=rows.filter(r=>!!r.synthetic===mock);
    console.log(mock?'Stress':'Public',subset.length,'changed',subset.filter(x=>x.suggestion).length);
  }
} finally {await browser.close();}

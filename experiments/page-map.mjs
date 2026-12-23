// Run from the repository root with Node 24 and the pinned Chromium checkout.
// Uses a headless disposable browser and fictional pages served on loopback.
import assert from 'node:assert/strict';
import {once} from 'node:events';
import {createServer} from 'node:http';
import {parseArgs} from 'node:util';
import {resolve} from 'node:path';
import {pathToFileURL} from 'node:url';

const workspace = resolve(process.env.CHROMIUM_WORKSPACE ?? '.chromium');
const out = resolve(process.env.PERSONAL_CHROMIUM_TEST_OUT ?? resolve(workspace, 'src/out/Personal'));
const deps = resolve(workspace, 'src/third_party/devtools-frontend/src/node_modules');
const {default: puppeteer} = await import(pathToFileURL(resolve(deps,
  'puppeteer-core/lib/puppeteer/puppeteer-core.js')));
const {values} = parseArgs({options: {browser: {type: 'string'}, payloads: {type: 'boolean'}}});
const executablePath = resolve(values.browser ??
  resolve(out, 'Dandy.app/Contents/MacOS/Dandy'));

const pages = {
  '/': `<title>Parcel desk</title>
    <header><nav aria-label="Customer account">
      <a href="/signin"><svg aria-hidden="true"></svg><span>Sign in</span></a>
      <a href="/rates">Rates</a></nav></header>
    <main><h1>Parcel desk</h1><p>Track a delivery or manage your pickups.</p>
      <label>Tracking number <input></label><button>Track parcel</button>
      <section aria-label="Partner portal"><h2>For carriers</h2>
        <a href="/partner">Sign in</a></section></main>
    <footer><a href="/support">Sign-in help</a></footer>`,
  '/signin': `<title>Customer sign-in</title><main><h1>Customer sign-in</h1>
    <form aria-label="Customer sign-in"><label>Email <input type="email"></label>
    <label>Password <input type="password"></label><button>Continue</button></form></main>`,
  '/menu': `<title>Parcel desk mobile</title><nav aria-label="Customer account">
    <button aria-label="Account" aria-expanded="false"
      onclick="this.setAttribute('aria-expanded','true'); this.nextElementSibling.hidden=false">☰</button>
    <a href="/signin" hidden>Log in</a></nav>
    <main><h1>Parcel desk</h1></main>`,
  '/unlabeled': `<title>Unlabeled controls</title><button><svg aria-hidden="true"></svg></button>
    <button><svg aria-hidden="true"></svg></button>`,
  '/summary': `<title>Pickup schedule</title>
    <header><nav aria-label="Customer account"><a href="/">Home</a></nav></header>
    <main><h1>Pickup schedule</h1><p>Times are local to the depot.</p>
    <table aria-label="Denver depot"><tr><th>Service</th><th>Last pickup</th></tr>
      <tr><th scope="row">Standard</th><td>4:30 PM</td></tr>
      <tr><th scope="row">Express</th><td>6:00 PM</td></tr></table>
    <table aria-label="Boulder depot"><tr><th>Service</th><th>Last pickup</th></tr>
      <tr><th scope="row">Standard</th><td>3:45 PM</td></tr></table></main>`,
};
const host = createServer((req, res) => {
  res.writeHead(Object.hasOwn(pages, req.url) ? 200 : 404,
    {'Content-Type': 'text/html; charset=utf-8'});
  res.end('<!doctype html><html lang="en">' + (pages[req.url] ?? 'Missing page'));
});

function* walk(node, context = []) {
  if (['navigation', 'region', 'table', 'form', 'main'].includes(node.role)) {
    context = [...context, node.name || node.role];
  }
  yield {node, context};
  for (const child of node.children ?? []) yield* walk(child, context);
}

function findControls(tree, names) {
  return [...walk(tree)].filter(({node}) =>
    ['link', 'button'].includes(node.role) && !node.disabled &&
    names.includes(node.name?.toLowerCase()));
}

function readRow(tree, table, key) {
  const found = [];
  let columns = [];
  for (const {node, context} of walk(tree)) {
    if (node.role !== 'row' || context.at(-1) !== table) continue;
    const cells = node.children ?? [];
    if (cells.length && cells.every(cell => cell.role === 'columnheader')) {
      columns = cells.map(cell => cell.name);
    } else if (columns.length === cells.length &&
               cells.some(cell => cell.role === 'rowheader' && cell.name === key)) {
      found.push({table, columns, cells: cells.map(cell => cell.name)});
    }
  }
  return found;
}

// A compact whole-page baseline. Only roles, labels and hierarchy count
// toward its size. Each focused result below includes its context and handles.
function outline(node) {
  return [node.role, node.name ?? '', ...(node.children ?? []).map(outline)];
}
const bytes = value => Buffer.byteLength(JSON.stringify(value), 'utf8');
let browser;
try {
  host.listen(0, '127.0.0.1');
  await once(host, 'listening');
  const origin = 'http://127.0.0.1:' + host.address().port;
  browser = await puppeteer.launch({executablePath, headless: true, pipe: true});
  const page = await browser.newPage();
  await page.goto(origin);
  const full = () => page.accessibility.snapshot({interestingOnly: false});
  const baseline = async () => outline(await page.accessibility.snapshot());
  const landing = await baseline();
  const candidates = findControls(await full(), ['log in', 'login', 'sign in']);
  const choices = candidates.map(({node, context}, index) =>
    ({ref: index + 1, role: node.role, name: node.name, region: context.at(-1)}));
  assert.equal(choices.length, 2);
  const customer = choices.filter(item => item.region === 'Customer account');
  assert.equal(customer.length, 1);
  const handle = await candidates[customer[0].ref - 1].node.elementHandle();
  try {
    await Promise.all([page.waitForNavigation(), handle.click()]);
    assert.equal(page.url(), origin + '/signin');
  } finally {
    await handle.dispose();
  }
  const fields = [...walk(await full())].filter(({node}) => node.role === 'textbox')
    .map(({node}) => node.name);
  assert.deepEqual(fields, ['Email', 'Password']);
  await page.goto(origin + '/menu');
  assert.equal(findControls(await full(), ['log in']).length, 0);
  const menu = findControls(await full(), ['account']);
  assert.equal(menu.length, 1);
  const toggle = await menu[0].node.elementHandle();
  try {
    await toggle.click();
  } finally {
    await toggle.dispose();
  }
  const revealed = findControls(await full(), ['log in']);
  assert.equal(revealed.length, 1);
  assert.equal(revealed[0].context.at(-1), 'Customer account');
  await page.goto(origin + '/unlabeled');
  const unlabeled = await full();
  assert.equal([...walk(unlabeled)].filter(({node}) => node.role === 'button' && !node.name).length, 2);
  assert.equal(findControls(unlabeled, ['login', 'log in', 'sign in']).length, 0);
  await page.goto(origin + '/summary');
  const summary = await baseline();
  const rows = readRow(await full(), 'Denver depot', 'Standard');
  assert.deepEqual(rows, [{table: 'Denver depot', columns: ['Service', 'Last pickup'],
    cells: ['Standard', '4:30 PM']}]);
  console.log(JSON.stringify(values.payloads ? {landing, choices, summary, rows} : {
    navigation: {choices, destination: '/signin', fields, wholePageBytes: bytes(landing),
      candidateBytes: bytes(choices)},
    menu: {revealed: revealed[0].node.name}, unlabeled: {namedLoginCandidates: 0},
    lookup: {rows, wholePageBytes: bytes(summary), resultBytes: bytes(rows)},
  }, null, 2));
} finally {
  try {
    await browser?.close();
  } finally {
    host.close();
  }
}

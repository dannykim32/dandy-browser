// SPDX-License-Identifier: MPL-2.0
import assert from 'node:assert/strict';
import {once} from 'node:events';
import {test} from 'node:test';
import {createPortal} from './work-portal.mjs';

test('separate sessions give different evidence at identical URLs', async t => {
  const server = createPortal();
  t.after(() => server.close());
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  const origin = 'http://127.0.0.1:' + server.address().port;
  assert.equal((await fetch(origin + '/queue')).status, 401);
  const signIn = async account => {
    const response = await fetch(origin + '/signin?as=' + account, {redirect: 'manual'});
    assert.equal(response.status, 303);
    const cookie = response.headers.get('set-cookie').split(';')[0];
    return async path => (await fetch(origin + path, {headers: {cookie}})).text();
  };
  const work = await signIn('Work');
  const personal = await signIn('Personal');
  for (const [read, id, first, second] of [[work, 309, '16:16', '20:36'], [personal, 1039, '09:16', '11:36']]) {
    assert.ok((await read('/queue?trial=6')).includes('Assigned to you · REV-' + id));
    const tables = (await read('/delivery?trial=6')).split('</table>');
    assert.ok(tables[0].includes('Depot') && tables[0].includes('Standard</td><td>' + first));
    assert.ok(tables[1].includes('Partner') && tables[1].includes('Standard</td><td>' + second));
    assert.match(await read('/billing?trial=6'), /href="\/invoice\?trial=6"/);
    assert.ok((await read('/invoice?trial=6')).includes('INV-' + id));
    assert.doesNotMatch(await read('/search?trial=6'), /FIX-/);
    assert.ok((await read('/search?trial=6&q=DS-84')).includes('FIX-' + id));
  }
});

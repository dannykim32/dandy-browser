// SPDX-License-Identifier: MPL-2.0
// Shared launcher for matched macOS research fixtures. Never attach to an
// existing browser. The caller supplies a disposable home directory.
import {resolve, join} from 'node:path';
import {pathToFileURL} from 'node:url';

export async function launch(src, binary, home, env = {}, {headless = true, enableExtensions = false} = {}) {
  const {default: puppeteer} = await import(pathToFileURL(resolve(src,
      'third_party/devtools-frontend/src/node_modules/puppeteer-core/lib/puppeteer/puppeteer-core.js')));
  const executablePath = binary.endsWith('.app') ?
      resolve(binary, 'Contents/MacOS/Dandy') : resolve(binary);
  return puppeteer.launch({
    executablePath, protocolTimeout: 30000,
    userDataDir: join(home, 'profile'), headless, pipe: true, enableExtensions,
    env: {...process.env, ...env, HOME: home, CFFIXED_USER_HOME: home},
    args: ['--use-mock-keychain', '--disable-background-networking',
      '--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE 127.0.0.1, EXCLUDE localhost',
      '--no-first-run', '--no-default-browser-check'],
  });
}

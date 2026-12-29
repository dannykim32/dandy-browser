// SPDX-License-Identifier: MPL-2.0
// Shared launcher for matched macOS research fixtures. Never attach to an
// existing browser. The caller supplies a disposable home directory.
import {resolve, join} from 'node:path';
import {pathToFileURL} from 'node:url';
import {setTimeout as delay} from 'node:timers/promises';

export async function launch(src, binary, home, env = {}, options = {}) {
  const {headless = true, enableExtensions = false, localProxyPort, prepareComponents} = options;
  if (prepareComponents && localProxyPort) throw Error('Network bootstrap must precede the local test');
  const {default: puppeteer} = await import(pathToFileURL(resolve(src,
      'third_party/devtools-frontend/src/node_modules/puppeteer-core/lib/puppeteer/puppeteer-core.js')));
  const executablePath = binary.endsWith('.app') ?
      resolve(binary, 'Contents/MacOS/Dandy') : resolve(binary);
  const ignoreDefaultArgs = prepareComponents ?
      ['--disable-component-update', '--disable-background-networking'] : [];
  // Puppeteer otherwise requests another blank tab on every app launch.
  if (options.restoreSession) ignoreDefaultArgs.push('about:blank');
  return puppeteer.launch({
    executablePath, protocolTimeout: 30000,
    targetFilter: options.targetFilter,
    userDataDir: join(home, 'profile'), headless, pipe: true, enableExtensions,
    env: {...process.env, ...env, HOME: home, CFFIXED_USER_HOME: home},
    ignoreDefaultArgs,
    args: ['--use-mock-keychain',
      // Explicit, headless recovery only. Chromium otherwise waits for the
      // crash prompt even with --restore-last-session, to avoid a crash loop.
      ...(headless && options.recoverCrash ?
        ['--restore-last-session', '--hide-crash-restore-bubble'] : []),
      ...(prepareComponents ? [] : ['--disable-background-networking',
        '--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE 127.0.0.1, EXCLUDE localhost']),
      ...(localProxyPort ? ['--proxy-server=http://127.0.0.1:' + localProxyPort] : []),
      // Older Chrome for Testing builds lack the Extensions.loadUnpacked command.
      ...(options.unpackedExtension ? ['--load-extension=' + resolve(options.unpackedExtension)] : []),
      '--no-first-run', '--no-default-browser-check'],
  });
}

// Explicit opt-in only. The blank profile can contact browser vendors for
// components such as tracker lists. Close it before the offline fixtures.
export async function warmComponents(src, binary, home) {
  const blank = await launch(src, binary, home, {}, {
    prepareComponents: true, enableExtensions: true,
  });
  try {
    await delay(40_000);
  } finally {
    await blank.close();
  }
}

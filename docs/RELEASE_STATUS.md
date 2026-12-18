# Release status

This source is a development preview for Apple Silicon macOS. There is no supported binary release or automatic update service. A developer build runs locally. Each new Chromium security release requires an upstream review, rebuild, retest and manual installation.

The current source targets Chromium 159.0.8154.113. Google reported 16 security fixes in its [December 17 desktop release](https://chromereleases.googleblog.com/2026/12/stable-channel-update-for-desktop_01147941507.html). The previous signed ZIP uses 159.0.8154.108 and the earlier artwork. Do not distribute it as this candidate.

## Evidence and limits

The [lockfile](../chromium.lock.json) identifies the engine in this source snapshot. In the December 2026 rehearsal, a Chromium 159.0.8154.108 standalone passed all 180 headless browser test phases with zero retries. Two extension-popup cases still need an unlocked macOS session. The project’s new browser controls currently use English labels.

A three-space upgrade retained folders and pinned pages, including the saved title of an offline site. Cookies and local storage stayed separate across the two Chromium profiles. In disposable profiles, Codex and Claude Code registered from Settings, reused access after a full browser restart and lost access after revocation. Both hosts answered a randomized table question and followed a menu link to its destination. The staged app displayed 471 third-party project notices. The returned Dandy ZIP for source commit `04192a181e92` passed signature, stapled notarization and Gatekeeper checks. A fresh Finder install of the quarantined download on a second Mac is still pending.

- Spaces, persistent folders and pins, native split views and external-link routing have been exercised in disposable macOS sessions. Earlier builds also passed a normal-profile upgrade and signed-in GitHub review-request workflow. Future versions need their own install and upgrade checks.
- Native extension tests cover a Manifest V3 popup, content script, background worker, storage isolation and a native-messaging fixture. A temporary LastPass account passed a bounded save/fill/update/restart test on an earlier build. Other vendor helpers, Web Store flows and single sign-on integrations can behave differently.
- Local trials paired Codex and Claude Code with a browser space. In the Codex desktop pairing trial a second chat reused the grant, and site actions opened a menu and followed a link. [Interface limits](MODEL_CLIENT_SETUP.md) · [Comparative measurements](WEBSITE_AGENT_BENCHMARK.md)
- Production Safe Browsing is unconfigured. In development, a configured key allowed site warnings after the database initialized. The initial empty-database check allowed the visit, and the download-verdict endpoint returned HTTP 403. [Protection and data flows](PRIVACY_AND_DATA.md)
- Chromium's open media formats are available. H.264/AAC and Widevine are outside this build. Sync, complete Arc migration and parity across extensions and assistive technology remain open.

## What to verify on a candidate

Run the [native qualification checks](../CONTRIBUTING.md#repeatable-beta-checks) and verify the signed ZIP separately. The website search behind Pull Requests checks open reviews, assignments and authored PRs. It reads up to ten pages and 100 results per search. Team coverage depends on which requests GitHub includes for that account. Search results are a convenience, and can be incomplete.

## Before offering a download

Review the Chromium pin and relevant fixes, test the exact release commit, generate notices and third-party credits, and build and stage the standalone app. Sign and notarize it, staple the result and verify the returned archive. On a second Mac, test the actual quarantined download through Finder, including first launch, restart, spaces, external links and extension behavior. A binary release also needs a verified private reporting route, known limitations and manual update instructions. [Distribution](DISTRIBUTION.md) · [Security reports](../SECURITY.md)

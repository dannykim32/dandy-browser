# Release status

Dandy Browser is an experimental preview for Apple Silicon Macs. The new browser controls are in English. Beta 1 and Beta 2 require manual updates. Check [Releases](https://github.com/dannykim32/dandy-browser/releases) for available builds and [installation instructions](PUBLIC_RELEASE.md) before testing.

## Beta 3 development

The sidebar scrolls through long folder lists and keeps New tab below the list. The importer waits for the macOS dialog to finish closing before switching Spaces. The GitHub folder checks the status of PRs that disappear from a complete refresh before closing eligible background tabs it opened. Update-enabled packaging uses Sparkle and a signed GitHub feed. Check the release tag and distribution notes for availability.

## Beta 2

This source adds optional first-launch setup and reviewed [imports from Chrome and Arc](BROWSER_IMPORT.md). The Chromium pin and macOS app identity are unchanged. Beta 1 users can import from Space options. The candidate requires its own signature, notarization and installation checks. Use the release tag and checksums to distinguish builds.

## Beta 1

The beta 1 [source snapshot](https://github.com/dannykim32/dandy-browser/tree/3348a6431a90885f63f338cb9cd2b1d81f229c78) targets Chromium 159.0.8154.113. Google reported 16 security fixes in its [December 17 desktop release](https://chromereleases.googleblog.com/2026/12/stable-channel-update-for-desktop_01147941507.html). The previous signed ZIP at `aa61232d5f3c` also uses .113 but predates the changes to splits, Clear, pull requests, assistant permissions and layout.

## Evidence and limits

- On December 17, the polished candidate at `3348a6431a90` passed 376 native cases without a visible window (180 browser, 190 session and six organization cases). Seven restart setup phases are counted separately. It also passed 18 Model access layout combinations and four connector permission checks. Its 120 offline tests and the identity check against the pinned upstream files passed locally.
- A preceding build of the feature changes passed 378 native cases, including the three visible macOS checks for extension popups and typing before switching spaces. Those visible checks have not been repeated on the final package. Actual trackpad delivery and completeness of live GitHub search results remain unverified on this build.
- The earlier ZIP at `aa61232d5f3c` passed signature, stapled notarization and Gatekeeper checks. Each new package requires independent verification, including a quarantined Finder installation.
- Earlier upgrade tests retained folders and pinned pages across three spaces. Cookies and local storage stayed separate across two Chromium profiles. Tests with disposable profiles confirmed that a paired assistant could reconnect after restart and lost access on revocation.
- Spaces, persistent folders and pins, native split views and external-link routing have been exercised in disposable macOS sessions. Earlier builds also passed a normal-profile upgrade and signed-in GitHub review-request workflow. Future versions need their own install and upgrade checks.
- Native extension tests cover a Manifest V3 popup, content script, background worker, storage isolation and a native-messaging fixture. A temporary LastPass account passed a bounded save/fill/update/restart test on an earlier build. Other vendor helpers, Web Store flows and single sign-on integrations can behave differently.
- Local trials paired Codex and Claude Code with a browser space. In the Codex desktop pairing trial a second chat reused the grant, and site actions opened a menu and followed a link. [Interface limits](MODEL_CLIENT_SETUP.md) · [Comparative measurements](WEBSITE_AGENT_BENCHMARK.md)
- Production Safe Browsing is unconfigured. In development, a configured key allowed site warnings after the database initialized. The initial empty-database check allowed the visit, and the download-verdict endpoint returned HTTP 403. [Protection and data flows](PRIVACY_AND_DATA.md)
- Chromium's open media formats are available. H.264/AAC and Widevine are outside this build. Sync, complete Arc migration and parity across extensions and assistive technology remain open.

## What to verify on a candidate

Run the [native qualification checks](../CONTRIBUTING.md#repeatable-beta-checks) and verify the signed ZIP separately. The website search behind Pull Requests checks open reviews, assignments and authored PRs. It reads up to ten pages and 100 results per search. Team coverage depends on which requests GitHub includes for that account. Search results are a convenience, and can be incomplete.

## Before offering a download

Review the Chromium pin and relevant fixes, test the exact release commit, generate notices and third-party credits, and build and stage the standalone app. Sign and notarize it, staple the result and verify the returned archive. On a second Mac, test the actual quarantined download through Finder, including first launch, restart, spaces, external links and extension behavior. A binary release also needs a verified private reporting route, known limitations and manual update instructions. [Distribution](DISTRIBUTION.md) · [Security reports](../SECURITY.md)

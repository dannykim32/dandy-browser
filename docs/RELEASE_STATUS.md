# Dandy Browser release status

## Current distribution

Mac Beta 19 is public. Windows 11 x64 is in [private Microsoft Store testing](WINDOWS_STORE.md). The [engine maintenance patch](ENGINE_MAINTENANCE.md) is in qualification for both platforms. It is absent from Mac Beta 19 and Windows 1.0.1.0.

## Beta 19

[Beta 19](https://github.com/dannykim32/dandy-browser/releases/tag/v0.1.0-beta.19) is signed and notarized for Apple Silicon Macs running macOS 13 or later. Build `8195.44.19` uses Chromium `160.0.8195.44`. Upgrade directly from Beta 17 using **Space options (…) → Check for updates…**. Beta 18 was an internal candidate.

- **Keep your place.** The GitHub folder keeps cached results and retries when a refresh is incomplete. Confirmed closed and merged PRs still disappear. In a second window, Dandy preserves a view as a separate tab when it detects unsaved edits.
- **Choose site protection.** The local phishing list works offline. In **Settings → Privacy and resources**, opt into signed list updates or [Google Safe Browsing site checks](PRIVACY_AND_DATA.md#optional-google-site-checks) independently. Google checks require a restart.
- **Get a direct link.** A connected assistant can [cite a post or page](MODEL_CLIENT_SETUP.md#cite-a-page-or-post) on a site you’ve shared.
- **Find controls.** Change Space preferences in Settings, check for updates in About Dandy and copy or edit the address in external link previews. Press **⌘T** and type `>tour` or `>whats new` at any time.

## Beta 17

[Beta 17](https://github.com/dannykim32/dandy-browser/releases/tag/v0.1.0-beta.17) is signed and notarized for Apple Silicon Macs running macOS 13 or later. Build `8195.44.17` uses Chromium `160.0.8195.44`.

- **Find a downloaded file.** Click **Downloads** at the bottom right of the sidebar, press **⇧⌘J** or type `>downloads` in the command bar. Search works across restarts.
- **Refresh local phishing checks.** In **Settings → Privacy and resources**, you can opt into [signed list updates](PRIVACY_AND_DATA.md#automatic-phishing-list-updates). Checking a site happens on your Mac. The list download is off by default and pauses when automatic app updates are off.
- **Reconnect an assistant.** Dandy can find Codex in ChatGPT.app or Codex.app. If a read is interrupted, it can retry only with the original approval.
- **Update an existing install.** On Beta 3 or later, save your work and choose **Space options (…) → Check for updates…**. For a fresh install, drag Dandy from the DMG into Applications.

## Beta 16

[Beta 16](https://github.com/dannykim32/dandy-browser/releases/tag/v0.1.0-beta.16) is signed and notarized for Apple Silicon. Build `8154.113.16` uses Chromium `159.0.8154.113`.

Clicking the LastPass icon in a login field could open the menu and immediately dismiss it. Beta 16 fixes a one-pixel page resize during sidebar layout that caused this behavior. Unwanted autofill in unrelated form fields remains a separate, intermittent report.

- **Check the phishing list.** Open **Settings → Privacy and resources → Local phishing checks** to see when the list was collected and whether it’s still in use. Beta 16 ships the list with the app. Separate automatic list downloads are disabled.
- **Keep existing assistant permissions.** New Codex and Claude Code connections use `dandy`. Reconnecting an older `personal_chromium` setup preserves its name and tool rules. [Connection guide](MODEL_CLIENT_SETUP.md)
- **Browse.** ⌘T suggests history and bookmarks. ⇧⌘A finds open tabs. ⌘L selects the current address on one line. Choose **Commands** or type `>` to find actions.
- **Connect an assistant.** Start from the welcome screen, New Tab or `>model`. Review permissions and try a sample prompt in Codex or Claude Code. Viewing the guide grants no access.

## What changed for assistants

These features have been available since Beta 14.

- **Stay in your Space.** [Browse in assistant tabs](MODEL_CLIENT_SETUP.md#background-tabs-after-beta-13) lets a paired assistant work in another already open regular Space. The assistant keeps its original window if you focus a second view. Current-page and settings access still require the paired Space to be selected.
- **Fewer leftover tabs.** The connector asks the assistant to call `finish_task` after success or failure. Dandy also checks on disconnect. It preserves tabs you claim, edit or explicitly ask to keep. A chat reply alone does not signal completion.
- **Clearer errors.** Some services isolate direct API responses. Dandy explains when the assistant should use the regular website instead. In a signed-in Grafana check, Explore returned the expected constant while a different Space stayed selected. Both isolated query routes were refused, and the test tabs were cleaned up. This check used no production metrics.

## Before using Dandy

- **Protection.** Google site checks are off by default. Site warnings can miss threats. Live download verdicts are unavailable. Chromium may report missing Google API keys. Use your usual browser for sensitive tasks. [Protection and data flows](PRIVACY_AND_DATA.md)
- **Media and extensions.** H.264, AAC and Widevine are outside this build. Extension popups, native helpers, single sign-on and assistive technology can vary. The new controls are in English.
- **Migration.** There is no browser sync. [Chrome and Arc imports](BROWSER_IMPORT.md) create a new profile each time. Passwords and signed-in sessions stay behind.
- **GitHub.** The live folder depends on GitHub search, account permissions and organization sign-in. Results can be partial. Review wait measures time since Dandy first saw a request.
- **Assistants.** A local connection can return signed-in page content to your model host. [Review permissions](MODEL_CLIENT_SETUP.md) before connecting. [Website comparisons](WEBSITE_AGENT_BENCHMARK.md) describe specific test runs, not a guarantee on every site.

## Release checks

**Beta 19.** Before signing, 512 native cases and 239 offline checks passed. The signed app matched across the installer, Finder copy and updater archive. A disposable Beta 17 profile kept all 100 tabs across the upgrade and another launch. Separate tests verified the Space catalog, bookmark, cookie, local storage and assistant permissions. The signed browser showed Google test warnings after opt-in and made no site-check requests before consent or after withdrawal.

**Beta 17.** The [regression pass](BETA_17.md) covered 495 native cases and 227 offline checks. The installer and updater contain identical signed apps. A disposable Beta 16 profile kept all 50 tabs across the upgrade and another restart. A separate test preserved the Space catalog, a bookmark, a cookie and local storage.

**Beta 16.** A regression test checks that routine layout leaves the page size unchanged and dragging the sidebar still resizes it. With LastPass signed in, both in-field menus stayed open until dismissed on GitHub, after a reload and after switching tabs. The signed DMG and updater ZIP contained identical apps. Disposable Beta 13 and 15 profiles retained their Spaces, bookmark, cookie and local storage through upgrade and restart.

The [Beta 16 tag](https://github.com/dannykim32/dandy-browser/tree/v0.1.0-beta.16) and the signed build share the same source tree. The build record and source archive retain the original build ID `cda44a9b1634`. The tree ID is `3e28aa49fabd57615ca06e078d3ca31e8b8852b6`.

[Beta 15 verification](BETA_15.md) covered 494 native cases and 190 offline tests. The signed disk image and update ZIP contain the same app. A disposable Beta 14 profile retained its bookmark, cookie, local storage and Space catalog through upgrade and restart. A legacy assistant connection preserved its name and disabled tools.

**Earlier Beta 14 checks.** The browser suite passed 294 headless phases and 33 visible phases. A signed Finder installation opened with one visible window and restarted successfully. Isolated upgrade checks from Beta 11 and Beta 13 preserved a test bookmark, cookie, local storage and Space catalog. Five requests reused one assistant tab and left none after disconnect. These checks used disposable profiles.

In the signed-in Grafana check, both Spaces were already open in the development build. The test used `vector(1)` in Explore and verified a table cell containing `1`. A macOS activation monitor counted zero switches to Dandy during the probes. The browser was brought forward separately for setup and inspection. The dashboard closed asynchronously and the sidebar returned to its original count. Sign-in prompts can still require attention. A separate local fixture checked that 50 JSON lookups reused a single tab.

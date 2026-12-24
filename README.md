<img src="personal/branding/dandy-128.png" width="72" alt="">

# Dandy Browser

**Give your coding agent its own tab. Keep yours.**

Stay in a code review while Codex or Claude Code checks the docs, follows a link and brings back the command you need. Dandy is a Mac browser that lets your assistant work in the background using the sign-ins of a Space you choose.

[**Download for Mac**](https://github.com/dannykim32/dandy-browser/releases/download/v0.1.0-beta.11/Dandy-Browser-159.0.8154.113-ef9e7d643fc8-mac-arm64.dmg) · [Beta 11 release notes](https://github.com/dannykim32/dandy-browser/releases/tag/v0.1.0-beta.11) · [Connect an assistant](#try-it-with-codex-or-claude-code) · [Benchmarks](#how-dandy-compares)

Apple Silicon · macOS 13+ · Signed and notarized · Open source · No Dandy account required

> **Beta notice** — Production Safe Browsing is unconfigured. Use your usual browser for sensitive tasks. [Known limits](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/RELEASE_STATUS.md)

[![In a 12-task Claude Code retest, both integrations finished 12 of 12. Median browser text per chat was 4,011 tokens for Dandy and 21,363 for agent-browser on Chrome, a reduction of 81%.](docs/browser-tokens.svg)](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/SIGNED_IN_COMPARISON.md#automatic-retry-retest)

## How Dandy compares

Dandy’s built-in Model Context Protocol (MCP) server lets an assistant ask for a specific table row, heading or button by name. It can get just the relevant part of a page, even on sites with no AI integration.

We gave Claude Code the same three prompts, each with four tasks. It had to navigate two signed-in demo apps, filter a sports table and find a command in the Playwright docs. We checked the answers **and** the pages it left open.

| Claude Code retest | Dandy MCP 0.5.1 | agent-browser 0.45.1 on Chrome |
| --- | ---: | ---: |
| Correct results | 12/12 | 12/12 |
| Browser request and reply tokens | **4,011** | 21,363 |
| Total session tokens, including cache reads | **605,578** | 801,345 |
| Browser calls | 23 | **22** |
| Elapsed time | 42.7 s | **31.1 s** |

Dandy used **24% fewer total session tokens**. Chrome with agent-browser finished **11.6 seconds faster**. These are medians per chat from a small connector test before Beta 11. Token counts alone don’t determine cost. [Method and misses](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/SIGNED_IN_COMPARISON.md#automatic-retry-retest) · [Raw results](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/experiments/results/signed-in-workflows-159.json)

<details>
<summary>BrowserOS, Claude in Chrome, memory use and privacy defaults</summary>

- **BrowserOS.** In the [earlier comparison](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/SIGNED_IN_COMPARISON.md), Dandy and BrowserOS with a compatibility relay both completed 12/12. Dandy exchanged less browser text (3,891 vs 15,832 median tokens). BrowserOS used fewer total session tokens and finished faster. The direct BrowserOS connection returned metadata where Claude Code needed page text.
- **Claude in Chrome.** On a [separate work portal](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/WORK_PORTAL_COMPARISON.md), Dandy, BrowserOS, agent-browser and the Claude sidebar all answered 12/12. The sidebar didn’t expose comparable token counts.
- **Memory.** In a [20-tab local test](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/BETA_10.md#distribution-build-comparison), Dandy used 558 MiB, Chrome for Testing used 596 MiB and Brave used 530 MiB. Dandy used more CPU than both. This headless test doesn't measure everyday speed or battery life.
- **Privacy defaults.** Brave blocked the [third-party test cookie](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/BETA_10.md#cross-site-cookie-check) by default. Dandy and Chrome for Testing allowed it. Dandy blocked it after we enabled **Block third-party cookies** in Settings.

[Results across 20 public sites](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/WEBSITE_AGENT_BENCHMARK.md) · [Live navigation tests](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/LIVE_BROWSER_COMPARISON.md)

</details>

## What working in the background means

- **Keep your place.** Assistant tabs open in the background. In a [macOS focus test](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/BETA_10.md#does-the-browser-take-focus), we ran ten lookups, followed a job description link and triggered a popup. The foreground app never changed. Sign-in and system prompts can still need your attention.
- **Keep the sidebar clear.** Repeated lookups reuse an untouched assistant tab. In a [dashboard replay](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/BETA_10.md#repeated-dashboard-queries), 50 queries left one tab open. Median memory use fell from 1,072 to 286 MiB compared with opening a tab per query. Select a tab to keep it.
- **Choose what you share.** Grant read-only access to your current page, allow clicks on a selected site or let an assistant browse using the selected Space’s sign-ins. Access expires after seven days. Change it or revoke it in Settings. Page content the assistant reads can go to your model provider. [Data flows](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/PRIVACY_AND_DATA.md)

## When you’re doing the browsing

**Separate your accounts.** Give Work and Personal different profiles to keep sign-ins and extensions apart. Let Research share Work’s profile when you want the same logins with a different set of tabs. When Dandy is your default browser, preview links from other apps and pick a destination Space.

**Review pull requests from the sidebar.** Add **Pull Requests** from the Space menu. Expand **Your PRs** or **Review requested**, group by repository and sort by review wait. See draft and approval status when available. Closed and merged PRs disappear on refresh. Dandy uses your GitHub website sign-in, so you don't need a personal access token.

**Make a hundred tabs easier to scan.** Turn on [smart tab names](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/SMART_TAB_NAMES.md) to distinguish *SELECT · PostgreSQL* from *UPDATE · PostgreSQL*. The names are generated locally without a model, API key or extra network request. Pin important pages in nested folders, drag two tabs together to compare them, or reopen a URL to jump back to its existing tab in that Space.

**Choose your privacy settings.** Open **Settings → Privacy and resources** to block third-party cookies, turn off search suggestions and preloading, or enable Memory Saver. [What each setting changes](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/PRIVACY_AND_DATA.md)

## Try it with Codex or Claude Code

1. Open the DMG, drag **Dandy** into **Applications** and launch it. Start fresh or [preview an import from Chrome or Arc](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/BROWSER_IMPORT.md). Passwords and login sessions stay in the original browser.
2. Select a Space. Press **⌘T**, type `>model` and press Return. Choose **Browse in assistant tabs** and click **Connect** beside Codex or Claude Code. You’ll need the local client and Python 3.9+.
3. Keep Dandy running with that Space selected. Start a new chat in the connected client and try this.

> Use Dandy to open https://playwright.dev/docs/intro in a background tab. Follow the link to Running Tests. Find the flag that opens a visible browser and show me the full command. Leave the docs open and keep my current tab selected.

[Setup and permissions](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/MODEL_CLIENT_SETUP.md) · [Install and update](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/PUBLIC_RELEASE.md) · [Troubleshooting and limitations](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/RELEASE_STATUS.md)

<details>
<summary>Shortcuts and everyday browsing</summary>

| Shortcut | Action |
| --- | --- |
| ⌘T | See recent tabs, search pages or enter a new address. Type `>` to find commands. |
| ⌘L | Select the current URL on one line to copy or edit it. |
| ⌘D | Pin the current page. Closing it keeps its saved link. |
| ⌃Tab | Hold Control and tap Tab to cycle recent tabs. |
| ⌃1–9 | Switch Spaces by position. |
| ⌘S | Hide or show the sidebar. |
| ⌥⌘N | Start a quick lookup. Use ⌘O to open the result in a Space. |
| ⌃⌘N | Open an independent blank window in the same profile. |

Right-click a tab to **Move to** a Space or folder, add it to **Favorites** or **Duplicate** it. Clear Temporary tabs in the current Space and undo the batch within 20 seconds.

Beta 3 and later support automatic updates. For a manual check, choose **Space options (…) → Check for updates…**. Beta 1 and 2 require a new DMG.

</details>

## Build and contribute

[Browse the Beta 11 source](https://github.com/dannykim32/dandy-browser/tree/v0.1.0-beta.11) or check out `v0.1.0-beta.11` to build the published version.

Dandy’s sidebar, Space model and assistant integration live in [personal/](https://github.com/dannykim32/dandy-browser/tree/v0.1.0-beta.11/personal/). The [patch series](https://github.com/dannykim32/dandy-browser/tree/v0.1.0-beta.11/patches/) connects them to a [pinned Chromium revision](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/chromium.lock.json). Chromium handles rendering, profiles, extensions and credential storage. [Architecture](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/ARCHITECTURE.md) · [macOS build guide](https://github.com/dannykim32/dandy-browser/blob/v0.1.0-beta.11/docs/BUILD.md)

Run the offline tests from the repository root with Python 3.11 or newer.

```sh
python3 -m unittest discover -s tests -v
```

[Contributing](CONTRIBUTING.md) · [Report a security issue](SECURITY.md)

## License

Dandy’s local browser is open source and works without a Dandy account. Dandy’s original code is licensed under the [Mozilla Public License 2.0](LICENSE). If you distribute a build with changes to MPL-covered files, make the covered source available to its recipients. Chromium and third-party components retain their respective licenses. [Source and third-party notices](NOTICE.md)

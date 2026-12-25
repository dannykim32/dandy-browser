<img src="personal/branding/dandy-128.png" width="72" alt="">

# Dandy Browser

**Give your coding agent its own tab. Keep yours.**

Stay in a code review while Codex or Claude Code checks the docs, follows a link and brings back the command you need. Dandy is a Mac browser that lets your assistant work in the background using the sign-ins of a Space you choose.

[**Download for Mac**](https://github.com/dannykim32/dandy-browser/releases/download/v0.1.0-beta.11/Dandy-Browser-159.0.8154.113-ef9e7d643fc8-mac-arm64.dmg) · [Beta 11 release notes](https://github.com/dannykim32/dandy-browser/releases/tag/v0.1.0-beta.11) · [Connect an assistant](#try-it-with-codex-or-claude-code) · [Benchmarks](#how-dandy-compares)

Apple Silicon · macOS 13+ · Signed and notarized · Open source · No Dandy account required

> **Beta notice** — Production Safe Browsing is unconfigured. Use your usual browser for sensitive tasks. [Known limits](docs/RELEASE_STATUS.md)

**In the Beta 14 candidate** · Ask your assistant to check a dashboard in Engineering, then carry on in Personal. With [Browse in assistant tabs](docs/MODEL_CLIENT_SETUP.md#background-tabs-after-beta-13), the assistant can use Engineering’s sign-ins while both Spaces are open. Dandy reuses temporary tabs and cleans up untouched ones when the task ends. Tabs you select or edit stay open. The download above is still Beta 11.

**Also in the candidate** · Press **⌘N** for [two windows with one sidebar](docs/BETA_13.md#two-windows-in-one-space). View one page at two scroll positions, or press **⇧⌘A** to find a tab and **⌥Return** to put it beside your current page. Try the [guided tour](docs/BETA_13.md) or opt in to [reversible Space edits](docs/MODEL_CLIENT_SETUP.md#dandy-help-and-settings-in-beta-13).

## How Dandy compares

Dandy’s built-in Model Context Protocol (MCP) server lets an assistant ask for a specific table row, heading or button by name. It can get just the relevant part of a page, even on sites with no AI integration.

We gave Claude Code the same three prompts, each with four tasks. It had to navigate two signed-in demo apps, filter a sports table and find a command in the Playwright docs. We checked the answers **and** the pages it left open.

| Claude Code comparison | Beta 12 development build | agent-browser on Chrome |
| --- | ---: | ---: |
| Correct results | 12/12 | 12/12 |
| Browser request and reply tokens | **4,157** | 21,360 |
| Browser calls | **15** | 26 |
| Total session tokens, including cache reads | 441,150 | 590,874 |
| Elapsed time | 27.9 s | 35.2 s |
| Tabs left open on task sites | 4 | 4 |

**81% less browser text** went through Dandy’s connector. Both integrations left exactly four result tabs in every chat. Dandy can follow a link in place and return to a planned page without opening it twice. Figures are medians per four-task chat across three chats per integration. Speed and total session tokens varied across runs. The download above is still Beta 11. [All runs and limitations](docs/BETA_12.md#claude-code-on-signed-in-sites) · [Per-run data](experiments/results/beta-12.json) · [Earlier comparisons](docs/SIGNED_IN_COMPARISON.md)

<details>
<summary>BrowserOS, Claude in Chrome, memory use and privacy defaults</summary>

- **BrowserOS.** In the [earlier comparison](docs/SIGNED_IN_COMPARISON.md), Dandy and BrowserOS with a compatibility relay both completed 12/12. Dandy exchanged less browser text (3,891 vs 15,832 median tokens). BrowserOS used fewer total session tokens and finished faster. The direct BrowserOS connection returned metadata where Claude Code needed page text.
- **Claude in Chrome.** On a [separate work portal](docs/WORK_PORTAL_COMPARISON.md), Dandy, BrowserOS, agent-browser and the Claude sidebar all answered 12/12. The sidebar didn’t expose comparable token counts.
- **Performance.** In our [20-tab desktop test](docs/BETA_12.md#opening-and-keeping-20-tabs), median CPU dropped from 2.00% of one core in Beta 11 to 0.36% in Beta 12. Retail Chrome measured 0.37%. Chrome loaded local tabs about 8 ms sooner and used about 9 MiB less memory. The headless test doesn't measure battery life.
- **Privacy.** Signed Beta 12 and Brave both blocked the third-party cookie and link audit ping after browser components loaded. Brave also stopped both sample tracker connections, varied its canvas output across sites and sent Global Privacy Control. Dandy and Chrome did none of those three things. [How we tested privacy](docs/BETA_12.md#cross-site-privacy-and-compatibility)

[Results across 20 public sites](docs/WEBSITE_AGENT_BENCHMARK.md) · [Live navigation tests](docs/LIVE_BROWSER_COMPARISON.md)

</details>

## What working in the background means

- **Keep your place.** Assistant tabs open in the background. In a [macOS focus test](docs/BETA_10.md#does-the-browser-take-focus), we ran ten lookups, followed a job description link and triggered a popup. The foreground app never changed. Sign-in and system prompts can still need your attention.
- **Keep the sidebar clear.** Repeated lookups reuse an untouched assistant tab. In a [dashboard replay](docs/BETA_10.md#repeated-dashboard-queries), 50 queries left one tab open. Median memory use fell from 1,072 to 286 MiB compared with opening a tab per query. Select a tab to keep it.
- **Choose what you share.** Grant read-only access to your current page, allow clicks on a selected site or let an assistant browse using the selected Space’s sign-ins. Access expires after seven days. Change it or revoke it in Settings. Page content the assistant reads can go to your model provider. [Data flows](docs/PRIVACY_AND_DATA.md)

## When you’re doing the browsing

**Separate your accounts.** Give Work and Personal different profiles to keep sign-ins and extensions apart. Let Research share Work’s profile when you want the same logins with a different set of tabs. When Dandy is your default browser, preview links from other apps and pick a destination Space.

**Review pull requests from the sidebar.** Add **Pull Requests** from the Space menu. Expand **Your PRs** or **Review requested**, group by repository and sort by review wait. See draft and approval status when available. Closed and merged PRs disappear on refresh. Dandy uses your GitHub website sign-in, so you don't need a personal access token.

**Make a hundred tabs easier to scan.** Turn on [smart tab names](docs/SMART_TAB_NAMES.md) to distinguish *SELECT · PostgreSQL* from *UPDATE · PostgreSQL*. The names are generated locally without a model, API key or extra network request. Pin important pages in nested folders, drag two tabs together to compare them, or reopen a URL to jump back to its existing tab in that Space.

**Choose your privacy settings.** Open **Settings → Privacy and resources** to block third-party cookies, turn off search suggestions and preloading, or enable Memory Saver. [What each setting changes](docs/PRIVACY_AND_DATA.md)

## Try it with Codex or Claude Code

1. Open the DMG, drag **Dandy** into **Applications** and launch it. Start fresh or [preview an import from Chrome or Arc](docs/BROWSER_IMPORT.md). Passwords and login sessions stay in the original browser.
2. Select a Space. Press **⌘T**, type `>model` and press Return. Choose **Browse in assistant tabs** and click **Connect** beside Codex or Claude Code. You’ll need the local client and Python 3.9+.
3. Keep Dandy running. On Beta 11, leave that Space selected. On the Beta 14 candidate, you can switch to another regular Space. Start a new chat in the connected client and try this.

> Use Dandy to open https://playwright.dev/docs/intro in a background tab. Follow the link to Running Tests. Find the flag that opens a visible browser and show me the full command. Leave the docs open and keep my current tab selected.

[Setup and permissions](docs/MODEL_CLIENT_SETUP.md) · [Install and update](docs/PUBLIC_RELEASE.md) · [Troubleshooting and limitations](docs/RELEASE_STATUS.md)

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

Dandy’s sidebar, Space model and assistant integration live in [personal/](personal/). The [patch series](patches/) connects them to a [pinned Chromium revision](chromium.lock.json). Chromium handles rendering, profiles, extensions and credential storage. [Architecture](docs/ARCHITECTURE.md) · [macOS build guide](docs/BUILD.md)

Run the offline tests from the repository root with Python 3.11 or newer.

```sh
python3 -m unittest discover -s tests -v
```

[Contributing](CONTRIBUTING.md) · [Report a security issue](SECURITY.md)

## License

Dandy’s local browser is open source and works without a Dandy account. Dandy’s original code is licensed under the [Mozilla Public License 2.0](LICENSE). If you distribute a build with changes to MPL-covered files, make the covered source available to its recipients. Chromium and third-party components retain their respective licenses. [Source and third-party notices](NOTICE.md)

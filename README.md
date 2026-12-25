<img src="personal/branding/dandy-128.png" width="72" alt="">

# Dandy Browser

**Give your coding agent its own tab. Keep yours.**

Dandy is a Mac browser for people who work across accounts, keep dozens of tabs open and use Codex or Claude Code.

Halfway through a code review? Ask your assistant to check a dashboard in your Engineering Space. Keep reading the diff, or switch to Personal. Dandy uses Engineering’s sign-in for the lookup without bringing the browser forward. Your assistant can close its temporary tabs when it finishes.

[**Download Beta 14 for Mac**](https://github.com/dannykim32/dandy-browser/releases/download/v0.1.0-beta.14/Dandy-Browser-159.0.8154.113-529b378ee165-mac-arm64.dmg) · [Release notes](https://github.com/dannykim32/dandy-browser/releases/tag/v0.1.0-beta.14) · [Try it with Codex or Claude Code](#try-it-with-codex-or-claude-code) · [Benchmarks](#how-dandy-compares)

Apple Silicon · macOS 13+ · Signed and notarized · Open source · No Dandy account or AI subscription needed for everyday browsing

> **Beta notice** — Dandy checks a limited offline list of phishing hosts. Google Safe Browsing and live download verdicts are unavailable. Use your usual browser for sensitive tasks. [Known limits](docs/RELEASE_STATUS.md)

## Three things to try before you switch

1. **Find a tab you lost.** Open a few pages. Press **⇧⌘A**, type part of a title and press **⌥Return** to put the matching page beside the one you’re reading. Tab search stays local to the Space.
2. **Put the same project on two screens.** Press **⌘N** for a second window with the same sidebar. Keep the spec on one screen and the pull request on the other. You can even view the same page at two scroll positions. [How the two views handle drafts](docs/BETA_13.md#two-windows-in-one-space)
3. **Triage reviews from the sidebar.** Add **Pull Requests** from the Space menu. Separate your own PRs from review requests, group by repository and sort by review wait. Merged and closed PRs disappear on refresh.

[Preview an import from Chrome or Arc](docs/BROWSER_IMPORT.md) or start fresh. The **Why switch to Dandy?** tour on New Tab runs offline. Connecting an assistant is optional.

## What working in the background means

**You choose the account.** Pair your assistant in one Space and leave it open. Switch to another regular Space whenever you want. Use separate profiles when you need separate sign-ins. Spaces sharing a profile also share cookies.

**You choose the access.** Read the current page, allow clicks on one site, or let the assistant browse in its own tabs. The last option allows reading signed-in content and taking actions, including submitting forms. Your model provider can receive the content it reads. Access expires after seven days and you can revoke it sooner in Settings. [Permissions and data flow](docs/PRIVACY_AND_DATA.md#optional-local-model-connection)

**You choose what stays open.** Select, edit or organize a tab to keep it. Dandy reuses untouched assistant tabs. The connector asks the assistant to clean up after success or failure, and Dandy checks again on disconnect. A chat reply alone doesn’t guarantee cleanup.

**What we verified in Beta 14.** In a signed-in Grafana test, the assistant read a constant query result in Explore while another Space was selected. The foreground app never changed during the checks. Two direct API responses were isolated by the site. Dandy refused to read them, explained the restriction and cleaned up the tabs. In a separate local test, 50 JSON requests reused one tab. [Test details and limits](docs/RELEASE_STATUS.md#what-changed-for-assistants)

## How Dandy compares

Dandy’s built-in Model Context Protocol (MCP) server lets an assistant ask for a specific table row, heading or button by name. It can get just the relevant part of a page, even on sites with no AI integration.

[![Claude Code completed all 12 tasks on each integration. The Beta 12 Dandy connector exchanged 4,157 browser tokens per chat versus 21,360 with agent-browser on Chrome.](docs/browser-tokens.svg)](docs/BETA_12.md#claude-code-on-signed-in-sites)

In an earlier Beta 12 comparison, we gave Claude Code the same three prompts, each with four tasks. It had to navigate two signed-in demo apps, filter a sports table and find a command in the Playwright docs. We checked the answers **and** the pages it left open.

| Claude Code comparison | Beta 12 development build | agent-browser on Chrome |
| --- | ---: | ---: |
| Correct results | 12/12 | 12/12 |
| Browser request and reply tokens | **4,157** | 21,360 |
| Browser calls | **15** | 26 |
| Total session tokens, including cache reads | 441,150 | 590,874 |
| Elapsed time | 27.9 s | 35.2 s |
| Tabs left open on task sites | 4 | 4 |

**81% fewer tokens in browser requests and replies.** This figure covers the browser part of the conversation. It doesn’t predict your total bill. Both integrations left exactly four result tabs in every chat. Dandy can follow a link in place and return to a planned page without opening it twice. Figures are medians per four-task chat across three chats per integration. Speed and total session tokens varied across runs. [All runs and limitations](docs/BETA_12.md#claude-code-on-signed-in-sites) · [Per-run data](experiments/results/beta-12.json) · [Earlier comparisons](docs/SIGNED_IN_COMPARISON.md)

<details>
<summary>BrowserOS, Claude in Chrome, memory use and privacy defaults</summary>

- **BrowserOS.** In the [earlier comparison](docs/SIGNED_IN_COMPARISON.md), Dandy and BrowserOS with a compatibility relay both completed 12/12. Dandy exchanged less browser text (3,891 vs 15,832 median tokens). BrowserOS used fewer total session tokens and finished faster. The direct BrowserOS connection returned metadata where Claude Code needed page text.
- **Claude in Chrome.** On a [separate work portal](docs/WORK_PORTAL_COMPARISON.md), Dandy, BrowserOS, agent-browser and the Claude sidebar all answered 12/12. The sidebar didn’t expose comparable token counts.
- **Performance.** In our [20-tab desktop test](docs/BETA_12.md#opening-and-keeping-20-tabs), median CPU dropped from 2.00% of one core in Beta 11 to 0.36% in Beta 12. Retail Chrome measured 0.37%. Chrome loaded local tabs about 8 ms sooner and used about 9 MiB less memory. The headless test doesn't measure battery life.
- **Privacy.** Signed Beta 12 and Brave both blocked the third-party cookie and link audit ping after browser components loaded. Brave also stopped both sample tracker connections, varied its canvas output across sites and sent Global Privacy Control. Dandy and Chrome did none of those three things. [How we tested privacy](docs/BETA_12.md#cross-site-privacy-and-compatibility)

[Results across 20 public sites](docs/WEBSITE_AGENT_BENCHMARK.md) · [Live navigation tests](docs/LIVE_BROWSER_COMPARISON.md)

</details>

## When you’re doing the browsing

**Separate your accounts.** Give Work and Personal different profiles to keep sign-ins and extensions apart. Let Research share Work’s profile when you want the same logins with a different set of tabs. When Dandy is your default browser, preview links from other apps and pick a destination Space.

**Make a hundred tabs easier to scan.** Turn on [smart tab names](docs/SMART_TAB_NAMES.md) to distinguish *SELECT · PostgreSQL* from *UPDATE · PostgreSQL*. The names are generated locally without a model, API key or extra network request. Pin important pages in nested folders, drag two tabs together to compare them, or reopen a URL to jump back to its existing tab in that Space.

**Choose your privacy settings.** Open **Settings → Privacy and resources** to block third-party cookies, turn off search suggestions and preloading, or enable Memory Saver. [What each setting changes](docs/PRIVACY_AND_DATA.md)

## Try it with Codex or Claude Code

1. Open the DMG, drag **Dandy** into **Applications** and launch it. Start fresh or [preview an import from Chrome or Arc](docs/BROWSER_IMPORT.md). Passwords and login sessions stay in the original browser.
2. Select a Space. Press **⌘T**, type `>model` and press Return. Choose **Browse in assistant tabs** and click **Connect** beside Codex or Claude Code. You’ll need the local client and Python 3.9+.
3. Keep the paired Space open. Switch to another Space if you like. Start a new chat in the connected client and try this.

> Use Dandy to open https://playwright.dev/docs/intro in a background tab. Follow the link to Running Tests. Find the flag that opens a visible browser and show me the full command. Keep my current tab selected and clean up your temporary tabs when you finish.

[Setup and permissions](docs/MODEL_CLIENT_SETUP.md) · [Install and update](docs/PUBLIC_RELEASE.md) · [Troubleshooting and limitations](docs/RELEASE_STATUS.md)

<details>
<summary>Shortcuts and everyday browsing</summary>

| Shortcut | Action |
| --- | --- |
| ⌘T | Search or enter an address with history and bookmark suggestions. Type `>` for commands. |
| ⇧⌘A | Search open tabs and pins in this Space. |
| ⌘N | Open a second window with the same sidebar. |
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

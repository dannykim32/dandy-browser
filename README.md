# <img src="personal/branding/dandy-128.png" width="40" align="center" alt=""> Dandy Browser

**I built Dandy to replace Arc on my Mac.**

What I loved about Arc was how easy it was to leave a project and pick it back up. When [Arc announced it was shutting down](https://resources.arc.net/hc/en-us/articles/44412972248471-Arc-Sunset-Key-Dates-and-What-to-Expect), I decided to build the browser I wanted to switch to.

Dandy is an open-source Mac browser. Create a **Space** for work, another for personal browsing and one for your side project. Each Space keeps its tabs, folders and pins together. You choose which Spaces share sign-ins and which use separate profiles.

You can also give Codex or Claude Code permission to check a dashboard in one Space while you keep working in another.

**Still have your Arc data?** [Preview a local import](docs/BROWSER_IMPORT.md) to bring over Spaces, nested folders, pins and Favorites. Unpinned tabs become saved links. You’ll sign in again.

[**Download Beta 14 for Mac**](https://github.com/dannykim32/dandy-browser/releases/download/v0.1.0-beta.14/Dandy-Browser-159.0.8154.113-529b378ee165-mac-arm64.dmg) · [Watch the demo](#dandy-in-49-seconds) · [Try it in a minute](#try-it-in-a-minute) · [Compare browsers](#how-dandy-compares) · [Codex & Claude Code](#optional-help-from-codex-or-claude-code) · [Release notes](https://github.com/dannykim32/dandy-browser/releases/tag/v0.1.0-beta.14)

Apple Silicon · macOS 13+ · Signed and notarized · No Dandy account required

## Dandy in 49 seconds

**Switch projects without losing your place.**

Watch me import a sample Arc sidebar, compare two pages side by side and switch from planning a trip to working on a design. Then see how to give an assistant its own background tabs.

https://github.com/user-attachments/assets/290fbdad-b680-4bb9-bf31-bd8c04c12cb5

> **Beta safety note** — Dandy checks a limited offline list of phishing sites. Google Safe Browsing and live download verdicts are unavailable. Keep your usual browser for sensitive tasks. [Known limits](docs/RELEASE_STATUS.md)

**Would Dandy fit your workflow?** [Give your favorite assistant this review prompt](docs/SHOULD_I_SWITCH.md). It can check the public code and tests against what you need before you install Dandy or share a single tab.

## What changes when you switch

**Organize tabs with Spaces. Separate accounts with profiles.** Give Work and Research their own Spaces and use the same profile to stay signed in across both. Use a different profile for Personal to keep its cookies, sign-ins and extensions separate. [How Spaces work](docs/PRIVACY_AND_DATA.md#spaces-and-saved-pages)

**One Space, two windows.** Press **⌘N** to open a second window in the current Space. Write in one window and read in the other. Reorder tabs in either sidebar and both update. You can even read two parts of the same page. [How separate views handle drafts](docs/BETA_13.md#two-windows-in-one-space)

**Close the page. Keep the pin.** Press **⌘D** to pin a page. Close it when you’re done. Its link stays in the folder where you put it. Clear the temporary tabs in one go, with 20 seconds to undo.

**Reopen a link without making a duplicate.** Press **⌘T** and enter the exact address of a page already open in this Space. Dandy [returns to it without reloading](docs/BETA_10.md#keeping-one-copy-of-a-page), even if you’re halfway through a reply. Choose **Duplicate tab** when you want a copy.

**Tell similar tabs apart.** Five pages might all start with “PostgreSQL: Documentation…”. See *SELECT · PostgreSQL* and *UPDATE · PostgreSQL* at a glance. Optional [smart tab names](docs/SMART_TAB_NAMES.md) run locally without an AI service.

**GitHub reviews come to you.** Add **Pull Requests** from the Space menu. See your PRs separately from requests for your review. Group by repository or sort by how long a review has waited. Closed and merged PRs drop out on refresh.

## Try it in a minute

1. Drag **Dandy** from the DMG into **Applications**. Launch it and choose **Start fresh**. You can leave your default browser alone.
2. Open two pages you’d like to compare. Press **⇧⌘A** and type a word from the other page’s title. Press **⌥Return** to see them side by side. [Tab search](docs/BETA_13.md#find-a-tab-in-this-space) stays on your Mac.
3. Try the offline **Why switch to Dandy?** tour on New Tab. Or [preview a Chrome or Arc import](docs/BROWSER_IMPORT.md) to see what would carry over.

| Coming from | A reason to try Dandy | What carries over |
| --- | --- | --- |
| **Chrome** | Create a Space for each project and use the same work profile across Spaces. Search by folder and title together, even inside collapsed folders. | Bookmarks, pins, supported preferences and links to open tabs, grouped by window and tab group where available. |
| **Arc** | Keep your sidebar layout. Add a live GitHub review queue and search tabs across two windows of the same Space. | Local Spaces, nested folders, pins, aliases and Favorites. Unpinned pages become saved links. |
| **Firefox** | Use separate profiles for Work and Personal so each Space has its own sign-ins and extensions. | Export bookmarks as HTML and import them in the bookmark manager. |

Chrome and Arc imports create a new profile. Sign in again and choose which extensions to reinstall. Dandy has no cross-device sync. Check [media and extension limits](docs/RELEASE_STATUS.md#before-using-dandy) before you move everything.

## How Dandy compares

**What can another site learn from a click?** We embedded one site inside another, then followed a link that asked the browser to report the click. The link worked in every browser.

| Fresh Mac profiles | Embedded site got its original cookie | Link sent a separate click report |
| --- | :---: | :---: |
| **Dandy Beta 12** | **No** | **No** |
| Chrome 159 | Yes | Yes |
| Firefox 162 | No | No |
| Brave 1.101 | No | No |

Dandy leaves remote search suggestions and page preloading off by default. You can still search local history and bookmarks as you type. [Privacy controls](docs/PRIVACY_AND_DATA.md#privacy-and-resources)

Brave went further. It blocked both sample tracker connections that Dandy and Chrome attempted. We tested Firefox separately with Dandy as a common reference. [Cookie and click tests](docs/BETA_13.md#what-reached-the-other-site) · [Tracker tests](docs/BETA_12.md#cross-site-privacy-and-compatibility)

**How much memory do 20 tabs use?** Dandy used 9 MiB more than Chrome, with nearly identical median CPU use. Brave used the least memory and CPU. Chrome opened local tabs fastest.

| Three-run median on the same Mac | Dandy Beta 12 | Chrome 159 | Brave 1.101 |
| --- | ---: | ---: | ---: |
| Memory at 20 tabs | 551 MiB | 542 MiB | 533 MiB |
| CPU at 20 tabs, as a share of one core | 0.36% | 0.37% | 0.28% |
| Open and load one local tab | 30.56 ms | 22.29 ms | 29.30 ms |

We tested [local pages without a visible window](docs/BETA_12.md#opening-and-keeping-20-tabs). Battery life and live sites will vary. We haven’t repeated the full comparison on Beta 14.

**What happens when the tabs pile up?**

- [**100 tabs**](docs/BETA_13.md#with-100-tabs-open) — After we optimized the sidebar, median time to open and load another local tab fell by about **29%** versus the previous Dandy build. We ran each build twice.
- [**Two restarts**](docs/BETA_13.md#what-comes-back-tomorrow) — All **50 pages** returned exactly once after each restart. The Space, test cookie and local storage survived both times.

## Optional help from Codex or Claude Code

**Give your coding agent its own tab. Keep yours.** Dandy connects to Codex or Claude Code and uses the model you select in that client. Everyday browsing needs neither.

Give your assistant permission to browse in the Work Space and ask it to check a dashboard. Leave Work open and switch to Personal. Your assistant can use your work profile’s sign-in while you keep reading.

In our [Beta 14 Grafana test](docs/RELEASE_STATUS.md#release-checks), the assistant read the expected result from a signed-in Explore page. Dandy came to the foreground **zero times** during the checks. Sign-in prompts may still need you.

Dandy’s built-in MCP server lets an assistant ask for one table row, heading or button. That keeps the browser’s reply short.

[![Claude Code completed 12 of 12 tasks with each integration. Dandy exchanged 81% fewer browser tokens than agent-browser on Chrome.](docs/browser-tokens.svg)](docs/BETA_12.md#claude-code-on-signed-in-sites)

| Claude Code on the same 12 tasks | Dandy Beta 12 | agent-browser on Chrome |
| --- | ---: | ---: |
| Correct answers verified against open pages | **12/12** | **12/12** |
| Browser calls per chat | **15** | 26 |
| Browser request and reply tokens per chat | **4,157** | 21,360 |
| Time per chat | **27.9 s** | 35.2 s |

Figures per chat are medians of three four-task chats per integration. The 81% applies only to browser requests and replies. Total session tokens including cache reads were 441,150 vs 590,874. Across [earlier runs](docs/BETA_12.md#what-changed-during-testing), total usage and speed varied.

[Prompts and scoring](docs/BETA_12.md#claude-code-on-signed-in-sites) · [Raw results](experiments/results/beta-12.json) · [20 public sites](docs/WEBSITE_AGENT_BENCHMARK.md) · [Live navigation](docs/LIVE_BROWSER_COMPARISON.md)

- [**BrowserOS**](docs/SIGNED_IN_COMPARISON.md) and Dandy both finished 12/12 in an earlier test with a compatibility relay for BrowserOS. Dandy exchanged less browser text. BrowserOS finished faster and used fewer total session tokens.
- [**Claude in Chrome**](docs/WORK_PORTAL_COMPARISON.md) tied Dandy, BrowserOS and agent-browser at 12/12 on a separate work portal. The sidebar didn’t report comparable token counts.

**What you grant.** Assistant tabs can read signed-in content and submit forms. Your model provider can receive what the assistant reads. Access expires after seven days. Revoke it sooner in Settings. [Permissions and data flow](docs/PRIVACY_AND_DATA.md#optional-local-model-connection)

### Try it with Codex or Claude Code

<details>
<summary>Connect a client, review permissions and run a sample task</summary>

1. Choose a Space. Press **⌘T**, type `>model` and press Return. You’ll need the local client and Python 3.9+.
2. Review the permissions. You can limit access to reading the current page. For the example below, choose **Browse in assistant tabs** and click **Connect** beside your client.
3. Leave the paired Space open. Start a new chat in the connected client and try this.

> Use Dandy to open https://playwright.dev/docs/intro in a background tab. Follow the link to Running Tests. Find the flag that opens a visible browser and show me the full command. Keep my current tab selected and clean up your temporary tabs when you finish.

**What stays open.** Dandy reuses untouched assistant tabs and checks for cleanup on disconnect. Select, edit or organize a tab to keep it. A chat reply alone doesn’t guarantee cleanup. [Setup and troubleshooting](docs/MODEL_CLIENT_SETUP.md)

</details>

## Shortcuts and updates

[Install and update](docs/PUBLIC_RELEASE.md) · [Troubleshooting](docs/RELEASE_STATUS.md)

<details>
<summary>Keyboard shortcuts and update instructions</summary>

| Shortcut | Action |
| --- | --- |
| ⌘T | Search or enter an address with history and bookmark suggestions. Type `>` for commands. |
| ⇧⌘A | Search open tabs and pins in this Space. |
| ⌘N | Open a second window in the current Space. |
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

## Who maintains Dandy?

I’m [Danny Kim](https://github.com/dannykim32). I maintain Dandy as an open-source project. The Mac app supports signed updates. I publish the [Chromium patch review process](SECURITY.md#chromium-patch-review) so you can check how updates are handled. There’s no guaranteed patch schedule.

## Build and contribute

Dandy’s sidebar, Space model and assistant integration live in [personal/](personal/). The [patch series](patches/) connects them to a [pinned Chromium revision](chromium.lock.json). Chromium handles rendering, profiles, extensions and credential storage.

[Architecture](docs/ARCHITECTURE.md) · [macOS build guide](docs/BUILD.md)

Run the offline tests from the repository root with Python 3.11 or newer.

```sh
python3 -m unittest discover -s tests -v
```

[Contributing](CONTRIBUTING.md) · [Report a security issue](SECURITY.md)

## License

Dandy’s original code is licensed under the [Mozilla Public License 2.0](LICENSE). If you distribute a build with changes to MPL-covered files, make the covered source available to its recipients.

Chromium and third-party components retain their respective licenses. [Source and third-party notices](NOTICE.md)

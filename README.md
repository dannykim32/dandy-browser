# <img src="personal/branding/dandy-128.png" width="40" align="center" alt=""> Dandy Browser

**One sidebar across two windows. A different page on each screen.**

Read a spec on one screen and check the work on the other. Open a tab in either window and both sidebars update. Each window keeps its own selection. Dandy is an independent, open-source browser for Mac and Windows.

If you liked Arc’s sidebar, you’ll recognize Spaces, pins and folders. If you use Chrome, try the same address and new tab shortcuts you already know. Start fresh alongside your usual browser. No browser sign-up.

| Platform | Get Dandy | Updates |
| --- | --- | --- |
| Mac · Apple Silicon · macOS 13+ | [Download Beta 19](https://github.com/dannykim32/dandy-browser/releases/download/v0.1.0-beta.19/Dandy-Browser-160.0.8195.44-8313573ce2bc-mac-arm64.dmg) · signed and notarized | About Dandy |
| Windows 11 · x64 | [Private Store preview](docs/WINDOWS_STORE.md) · invitation required | Microsoft Store |

[Watch the demo](#watch-dandy) · [Try it in a minute](#try-it-in-a-minute) · [Compare browsers](#how-dandy-compares) · [Mac privacy](docs/PRIVACY_AND_DATA.md) · [Windows privacy](docs/WINDOWS_PRIVACY.md)

> **Use these betas for non-sensitive browsing.** The latest [engine maintenance](docs/ENGINE_MAINTENANCE.md) is still in testing. Live download checks are unavailable. [Release notes and limits](docs/RELEASE_STATUS.md#before-using-dandy)

## Watch Dandy

<picture>
  <source media="(prefers-reduced-motion: reduce)" srcset="https://raw.githubusercontent.com/dannykim32/dandy-browser/a66db83101363884c9dc0a1857d0f61199b62f84/Dandy-Cover.png">
  <img src="https://raw.githubusercontent.com/dannykim32/dandy-browser/a66db83101363884c9dc0a1857d0f61199b62f84/Dandy-Demo.webp" width="570" alt="Dandy pairs a release checklist with a preview, switches to Personal and shows how an assistant can check the build in Work.">
</picture>

[Download the full-resolution MP4](https://raw.githubusercontent.com/dannykim32/dandy-browser/a66db83101363884c9dc0a1857d0f61199b62f84/Dandy-Browser.mp4) · [Try the shortcuts](#shortcuts-and-updates) · [How we measured browser tokens](docs/BETA_12.md#claude-code-on-signed-in-sites)

*This 48-second demo uses fictional projects, Mac captures from Beta 14 and a Beta 17 development build, and a Windows preview running in a VM. The assistant result comes from a separate local connector run.*

## Try it in a minute

1. On Mac, drag Dandy into Applications. On Windows, launch the installed app from Start. Choose **Start fresh**. Keep your usual browser as the default.
2. Open two public pages. Pin your reference page with **⌘D** on Mac or **Ctrl+D** on Windows.
3. Press **⌘N** or **Ctrl+N**. Pick the other page in the second window. Open a third page and watch both sidebars update.

A Space holds your tabs and folders. Use a separate profile when you also want separate sign-ins. **Uninstalling the Windows app can erase your local profile.** Update in place through the Store.

## What you can do differently

The ⌘ shortcuts below are for Mac. On Windows, use **Ctrl+T** for search and commands, **Ctrl+L** to edit the address and **Ctrl+J** for Downloads. Assistant connections are currently Mac-only.

**See who’s waiting for a review.** Choose **Space options (···) → Add GitHub PR folder…**. Dandy separates your own GitHub pull requests from requests for your review. Group by repository or sort by **Longest review wait**. The clock starts when Dandy first sees a request. Merged and closed pull requests drop out on refresh.

**Organize work separately from sign-ins.** A Space is a set of tabs, pins and folders. A profile holds cookies, sign-ins and extensions. Give Engineering and Design separate Spaces that share a Work profile, then give Personal its own profile. [How account separation works](docs/PRIVACY_AND_DATA.md#spaces-and-saved-pages)

**Read two parts of the same document.** Press **⌘N** to open a second window in the same Space. Select the same web page in both windows and scroll each one independently. **Writing in both windows?** Dandy keeps a separate tab when it detects unsaved edits in the view you leave. Save important work first. Before editing, Option-click the page in the other window’s sidebar to [keep a separate tab](docs/BETA_13.md#two-windows-in-one-space).

**Tell similar tabs apart.** In **Space options (···)**, turn on [smart tab names](docs/SMART_TAB_NAMES.md) to see **SELECT · PostgreSQL** and **UPDATE · PostgreSQL** instead of two titles that start with “PostgreSQL: Documentation”. Dandy generates the names on your Mac. You can always switch back to the original title.

**Keep a link after closing the page.** Press **⌘D** to pin it. If you enter an [exact address that’s already open](docs/BETA_10.md#keeping-one-copy-of-a-page), Dandy takes you back to that tab without a reload.

**Search locally as you type.** Dandy suggests pages from your history and bookmarks. By default, it leaves remote suggestions and page preloading off and blocks third-party cookies. [Privacy controls](docs/PRIVACY_AND_DATA.md#privacy-and-resources)

Open the tour on **New Tab**, or type `>tour` in the command bar.

### Choose your site protection

**Windows.** The private 1.0.1.0 release has no Dandy site checks. The 1.0.2.0 candidate adds local phishing warnings and an optional signed list download in **Settings → About Dandy**. Windows does not have the Mac relay for Google site checks.

**Mac.** Dandy checks for known phishing sites using a built-in list. **Settings → Privacy and resources** shows how old the list is. Each list expires 30 days after collection.

- **Keep the list current.** Turn on [automatic list updates](docs/PRIVACY_AND_DATA.md#automatic-phishing-list-updates) to get signed updates between releases. Everyone downloads the same file. The request leaves out the sites you visit.
- **Add Google warnings.** Beta 19 adds [optional checks](docs/BETA_18_SITE_CHECKS.md) for phishing, malware and unwanted software. For possible matches, Dandy’s relay forwards a short fingerprint to Google. It can sometimes identify the site.

Both options are off by default. You can change them independently.

### Bring your setup over

The table describes Mac imports. Windows import testing has used sample profiles. Keep your original browser and data until you have checked the result.

On Mac, choose **Space options (…) → Import from Chrome or Arc…** to preview a local profile before importing. Each import creates a fresh profile. You’ll sign in again and reinstall the extensions you want.

| Coming from | What you can bring |
| --- | --- |
| Chrome | Bookmarks, pins, supported preferences and links to open tabs, grouped by window and tab group where available. |
| Arc | Spaces, nested folders, pins, aliases and Favorites. Unpinned tabs become saved links. |
| Safari or Firefox | [Import a bookmarks HTML file](docs/BROWSER_IMPORT.md#bookmarks-from-safari-or-firefox) into Dandy’s bookmark manager. |

Dandy has no cross-device sync, and this build omits H.264, AAC and Widevine. [Check what transfers](docs/BROWSER_IMPORT.md#where-things-go) · [Evaluate Dandy with your own assistant](docs/SHOULD_I_SWITCH.md)

## Optional help from Codex or Claude Code

**Mac only.** Windows builds do not include the assistant connection.

Ask your assistant to check a dashboard in Work while you read in Personal. With **Browse in assistant tabs**, Dandy gives it a background tab in the Space you authorized. Leave that Space open. You can switch away.

In a [signed-in Grafana test](docs/RELEASE_STATUS.md#release-checks), Dandy returned the expected value without coming to the foreground once. Two direct API routes refused access. The regular dashboard worked. Sign-in prompts may still need you.

**What you share.** An assistant can read signed-in content and submit forms in its own tabs. Your model provider can receive what it reads. Access expires after seven days. Revoke it sooner in **Settings → Model access**. [Permissions and data flow](docs/PRIVACY_AND_DATA.md#optional-local-model-connection)

### Try it with Codex or Claude Code

<details>
<summary>Connect a client, review permissions and run a sample task</summary>

1. Choose a Space. Press **⌘T**, type `>model` and press Return. You’ll need the local client and Python 3.9+.
2. Review the permissions. You can limit access to reading the current page. For the example below, choose **Browse in assistant tabs** and click **Connect** beside your client.
3. Leave the paired Space open. Start a new chat in the connected client and try this.

> Use Dandy to open https://playwright.dev/docs/intro in a background tab. Follow the link to Running Tests. Find the flag that opens a visible browser and show me the full command. Keep my current tab selected and clean up your temporary tabs when you finish.

**What stays open.** Dandy reuses untouched assistant tabs and checks for cleanup on disconnect. Select, edit or organize a tab to keep it. A chat reply alone doesn’t guarantee cleanup. [Setup and troubleshooting](docs/MODEL_CLIENT_SETUP.md)

</details>

## How Dandy compares

These measurements come from Mac builds. We haven’t run the same comparisons on Windows.

**12 out of 12 on both tools. Dandy used 81% fewer browser tokens.** Dandy’s built-in MCP server can return a specific table row, heading or button. We gave Claude Code the same signed-in tasks through two browser tools and checked the answers against the pages.

| Median per four-task chat | Dandy Beta 12 | agent-browser on Chrome |
| --- | ---: | ---: |
| Browser request and reply tokens | **4,157** | 21,360 |
| Browser calls | **15** | 26 |
| Time | **27.9 s** | 35.2 s |

We ran three chats per tool. The 81% counts only tokens exchanged with the browser. Overall usage, including cache reads, was 441,150 vs 590,874 tokens. Results varied between runs. [Method and prompts](docs/BETA_12.md#claude-code-on-signed-in-sites) · [Raw results](experiments/results/beta-12.json) · [Earlier trials](docs/BETA_12.md#what-changed-during-testing)

**Privacy on a fresh profile.** In our local tests, Dandy, Firefox and Brave all withheld an embedded site’s original cookie and skipped a separate click report. Chrome sent both. Brave also blocked two sample tracker connections that Dandy attempted. [Cookie and click tests](docs/BETA_13.md#what-reached-the-other-site) · [Tracker tests](docs/BETA_12.md#cross-site-privacy-and-compatibility)

**Memory and speed.** With 20 local tabs open, Dandy Beta 12 used 551 MiB, Chrome 542 MiB and Brave 533 MiB. Chrome loaded new tabs fastest. In a separate [restart test](docs/BETA_13.md#what-comes-back-tomorrow), all 50 pages returned exactly once after each of two restarts.

<details>
<summary>See the test conditions and other browser comparisons</summary>

| Three-run median on the same Mac | Dandy Beta 12 | Chrome 159 | Brave 1.101 |
| --- | ---: | ---: | ---: |
| Memory at 20 tabs | 551 MiB | 542 MiB | 533 MiB |
| CPU at 20 tabs, as a share of one core | 0.36% | 0.37% | 0.28% |
| Open and load one local tab | 30.56 ms | 22.29 ms | 29.30 ms |

We tested [local pages without a visible window](docs/BETA_12.md#opening-and-keeping-20-tabs). Battery life and live sites will vary. We haven’t repeated the full comparison on Beta 19.

**What happened with more tabs open?**

- [**100 tabs**](docs/BETA_13.md#with-100-tabs-open) — After we optimized the sidebar, median time to open and load another local tab fell by about **29%** versus the previous Dandy build. We ran each build twice.
- [**Two restarts**](docs/BETA_13.md#what-comes-back-tomorrow) — All **50 pages** returned exactly once after each restart. The Space, test cookie and local storage survived both times.

We ran the [Firefox comparison](docs/BETA_13.md#what-reached-the-other-site) separately with Dandy as the reference. The [tracker comparison](docs/BETA_12.md#cross-site-privacy-and-compatibility) used Chrome and Brave alongside Dandy.

- [**BrowserOS**](docs/SIGNED_IN_COMPARISON.md) and Dandy both finished 12/12 in an earlier test with a compatibility relay for BrowserOS. Dandy exchanged less browser text. BrowserOS finished faster and used fewer total session tokens.
- [**Claude in Chrome**](docs/WORK_PORTAL_COMPARISON.md) tied Dandy, BrowserOS and agent-browser at 12/12 on a separate work portal. The sidebar didn’t report comparable token counts.

[20 public sites](docs/WEBSITE_AGENT_BENCHMARK.md) · [Live navigation](docs/LIVE_BROWSER_COMPARISON.md)

</details>

## Shortcuts and updates

[Install and update on Mac](docs/PUBLIC_RELEASE.md) · [Troubleshooting](docs/RELEASE_STATUS.md)

<details>
<summary>Mac shortcuts and update instructions</summary>

| Shortcut | Action |
| --- | --- |
| ⌘T | Search or enter an address with history and bookmark suggestions. Type `>` for commands. |
| ⌘, | Open Settings. Search for a setting or choose a category. |
| ⇧⌘J | Open Downloads and search for a file, even when the sidebar is hidden. |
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

Mac Beta 3 and later support automatic updates. For a manual check, choose **Space options (…) → Check for updates…**. Beta 16 and 17 can show “error code 0” in About because that screen checks for Chromium updates separately. Beta 1 and 2 require a new DMG.

</details>

## Send feedback

[Report a bug](https://github.com/dannykim32/dandy-browser/issues/new?template=bug_report.yml) · [Suggest a feature](https://github.com/dannykim32/dandy-browser/issues/new?template=feature_request.yml) · [Report a security problem privately](SECURITY.md)

GitHub issues are public. Use a sample page and remove personal details from screenshots.

## Inside Dandy

Dandy is an independent project by [Danny Kim](https://github.com/dannykim32), built on a [pinned Chromium revision](chromium.lock.json). Chromium handles page rendering, extensions, profiles and credentials. Dandy’s source lives in [personal/](personal/), with [patches](patches/) connecting it to Chromium.

[Beta 19 checks](docs/RELEASE_STATUS.md#release-checks) covered 512 native cases and 239 offline checks before signing. A disposable Beta 17 profile kept all 100 tabs across the upgrade and another launch. A separate test verified the Space catalog, a bookmark, a cookie and local storage.

| Design question | Implementation | Browser test |
| --- | --- | --- |
| How can two windows share tabs and keep different pages selected? | [Space and window management](personal/workspace.cc) | [A second view exists only while both windows display it](https://github.com/dannykim32/dandy-browser/blob/8c14dcd064b55f857a3a8d1872e854a26554d75e/personal/tests/command_bar_browsertest.cc#L439) |
| Can finding a tab send your query to a search engine? | [Command bar](personal/command_bar.cc) | [The local finder never searches the web](https://github.com/dannykim32/dandy-browser/blob/8c14dcd064b55f857a3a8d1872e854a26554d75e/personal/tests/command_bar_browsertest.cc#L1112) |
| What happens when you switch Spaces during an assistant task? | [Space and profile checks](personal/model_pairing.cc#L632-L671) | [The assistant stays in its authorized Space](https://github.com/dannykim32/dandy-browser/blob/8c14dcd064b55f857a3a8d1872e854a26554d75e/personal/tests/model_bridge_browsertest.cc#L1215) |

Found a bug? Include your Dandy beta number if you know it. Open the [issue form](https://github.com/dannykim32/dandy-browser/issues/new/choose). Reports are public. Leave out account details and private links. [Report security issues privately](SECURITY.md).

[Architecture](docs/ARCHITECTURE.md) · [macOS build guide](docs/BUILD.md) · [Contribute](CONTRIBUTING.md)

Dandy supports signed updates. I publish the [Chromium patch review process](SECURITY.md#chromium-patch-review). There’s no guaranteed patch schedule.

Run the offline tests from the repository root with Python 3.11 or newer.

```sh
python3 -m unittest discover -s tests -v
```

## License

Dandy’s original code is licensed under the [Mozilla Public License 2.0](LICENSE). If you distribute a build with changes to MPL-covered files, make the covered source available to its recipients.

Chromium and third-party components retain their respective licenses. [Source and third-party notices](NOTICE.md)

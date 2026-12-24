<img src="personal/branding/dandy-128.png" width="76" alt="">

# Dandy Browser

Dandy is a Chromium browser for Apple Silicon Macs. Keep projects in separate Spaces, review GitHub pull requests from the sidebar, and let Codex or Claude Code look things up in a background tab while you keep working.

[**Download a published beta for Mac**](https://github.com/dannykim32/dandy-browser/releases) · [Install and update](docs/PUBLIC_RELEASE.md)

**macOS 13 or later · Apple Silicon · Signed and notarized**

This is an experimental beta. Production Safe Browsing is unconfigured. Use your usual browser for sensitive tasks. [Known limits](docs/RELEASE_STATUS.md)

## One window, different accounts

Give **Work** and **Personal** separate Chromium profiles to keep sign-ins and extensions apart. Create a **Research** Space that shares Work’s profile when you want the same accounts with a different set of tabs. Pick a color and icon for each Space so you can spot it in the sidebar.

- **Bring your setup.** Preview [bookmarks, tabs and settings from Chrome or Arc](docs/BROWSER_IMPORT.md) before importing. Arc Spaces and folders come over too. Passwords and sessions stay in the original browser.
- **Choose where links go.** When Dandy is your default browser, preview a link from another app and choose which Space should open it.
- **Reuse the main window.** ⌘N brings the selected Space forward. ⌘⇧N opens or reuses a private window for that profile. Neither shortcut creates another Space.

## Find a tab in a crowded sidebar

| What you want to do | How it works |
| --- | --- |
| Keep a page handy | Press ⌘D to pin it, drag it into a folder, or right-click to make it a Favorite. Closing a pin keeps its saved link. |
| Tell similar pages apart | Turn on [smart tab names](docs/SMART_TAB_NAMES.md) in the Space menu. Dandy can show **SELECT · PostgreSQL** and **UPDATE · PostgreSQL** instead of two identical title prefixes. It runs locally without an AI service. Hover to see the original title. |
| Recognize saved sites | Dandy reuses cached and imported favicons. Optionally enable [Fetch missing icons from sites](docs/PRIVACY_AND_DATA.md#saved-site-icons) in the Space menu. |
| Compare two pages | Drag one tab onto the middle of another to split them. Resize the divider or drag one half back into Temporary to separate them. |
| Start with a clean slate | Clear Temporary tabs in the current Space. Undo the batch within 20 seconds. Pins and Favorites stay put. |

## Keep up with GitHub reviews

Add a **Pull Requests** folder from the Space menu. It uses your GitHub website sign-in. No personal access token is required.

Expand **Your PRs** or **Review requested** independently. Use the sliders to include assigned PRs, group by repository, and sort by last update, creation date or review wait. Hover for dates. Review wait starts when Dandy first sees the request. Filter by activity over the last 1, 2, 4, 8 or 12 weeks. Spaces sharing a profile share that filter.

Dandy shows draft, ready and approved states when GitHub provides them. Merged and closed PRs drop out on refresh. If your organization requires SSO, complete sign-in on GitHub in that Space and refresh the folder.

## Give an assistant its own tab

Dandy includes a local Model Context Protocol (MCP) server. It can return headings, table rows and controls by name, so an assistant can read a table or follow a link without locating it in a screenshot.

1. In the Space you want to share, open **Settings** (⌘,) and select **Model access**. You’ll need Python 3.9+ and a local Codex or Claude Code installation.
2. Choose **Read current page** for a question about the open tab, or **Browse in assistant tabs** to let the assistant open pages, read, click and fill fields using that profile’s sign-ins. Click **Connect** beside the host.
3. For assistant tabs, leave that Space selected and try this in a new chat.

> Open https://docs.python.org/3/tutorial/ in Dandy. Find the chapter on exceptions and explain the first example of handling an exception.

The connection lasts seven days. Use **Update access** or **Revoke** in Settings to change it sooner. Page content returned to the assistant goes to your chosen model host. [Permissions and setup](docs/MODEL_CLIENT_SETUP.md) · [Data flows](docs/PRIVACY_AND_DATA.md) · [Website benchmarks](docs/WEBSITE_AGENT_BENCHMARK.md) · [Signed-in comparisons](docs/SIGNED_IN_COMPARISON.md)

In a [12-task Claude Code retest](docs/SIGNED_IN_COMPARISON.md#automatic-retry-retest), Dandy and agent-browser on Chrome both finished 12/12. Dandy exchanged 81% fewer tokens in browser requests and replies at the median (4,011 vs 21,363 per chat). Chrome with agent-browser was faster (31.1 vs 42.7 seconds). Across three prompts, median total session tokens fell by 24% with Dandy. Results depend on the connector and task.

## New in the Beta 11 candidate

**Try the guided setup.** Choose **Set up Codex or Claude Code** on the welcome screen or follow the assistant link on New Tab. Pick your permissions, connect one assistant and copy a sample prompt into a fresh chat. Viewing the guide grants no access.

**Find a page or action.** Press **⌘T** to see recent tabs. Choose **Commands** or type `>` to split, move, pin, create a folder or create a Space. Use `>model` for assistant setup. **⌘L** keeps the selected address on one line.

<details>
<summary>Which commands can I use?</summary>

Open **Commands** for the actions available here. Split View compares two pages. Move tab to lets you pick a Space or folder. Pin keeps a page handy. New folder groups pages and New space creates a workspace.

Type after `>` to find other commands. Try `>copy` for the URL, `>reopen` for a closed tab or `>duplicate` for an intentional second copy. You can also switch Spaces, add a Favorite, reset a pin, open a quick lookup, blank or incognito window, or open Settings or Model access.

</details>

## More ways to browse

- **Use one command bar.** Press **⌘T** to start with an empty field or **⌘L** to edit the selected address in the current tab. Use **⌘D** to pin the current tab.
- **Wait for slow pages.** The updated connector waits up to five minutes automatically. If the page is still loading, the assistant can read it later in the same tab. A site or chat app may set a shorter limit.
- **Keep dashboard queries together.** Repeated URL lookups in one connection reuse an untouched background tab. Select the tab to keep it, or ask the assistant to open a separate page for comparison.
- **Look up a fact in one call.** Ask an assistant to find a phrase and close the lookup tab after a match. The connector can wait for text that arrives after the page loads. It keeps the page open when results are incomplete or you take over the tab.
- **Follow a link without switching tabs.** An assistant can open a link from the page by its reference. Dandy routes new tabs and sized popups from hidden assistant pages into the background. Moving the task tab to a different window ends access.
- **Tune privacy and resource use.** Open **Settings → Privacy and resources**. Adjust third-party cookies, search suggestions, page preloading and Memory Saver together. Opening the panel leaves your settings unchanged.
- **Return to an open page.** Open the same web address again with **⌘T**, a new-tab link or **Open in** from a preview. Dandy selects the existing tab in that Space and keeps your edits. For a second copy, right-click a live tab and choose **Duplicate tab**.
- **Move a tab.** Right-click → **Move to** → choose a Space and a folder. Ordinary live tabs can move between Spaces that share sign-ins. Separate profiles stay isolated. Nested folders offer **Move here** or a deeper destination.
- **Find a saved page.** Search the current Space by title, address or folder. In a test with 500 saved pages, the command bar used 87% less CPU per edit than the previous implementation. Type `>` for all actions.
- **Look something up.** From your main window press **⌥⌘N** to search in a temporary window. Use **⌘O** to keep the page in your Space or choose another Space from the menu. **⌃⌘N** opens a blank window with its own tabs. Both share your current sign-ins and browsing history.
- **Keep your place.** Sidebar rows stay in place when Chromium only reports attention or resource usage. Click the site name or press **⌘L** in a temporary link window to copy or edit the full URL.

**What we measured.** In a local dashboard test, 50 queries left one tab instead of 50. The median browser footprint was 286 MiB with reuse and 1,072 MiB with separate tabs. All 400 query checks passed, including JSON and delayed results.

In an earlier test the connector returned the right time in 90 of 90 local lookups. Combining open and read cut tool calls from 20 to 10 per ten lookups. Optional cleanup left zero extra tabs and reduced the browser footprint from 502 to 262 MiB in that workflow. In a separate macOS run, the app in front kept focus through ten lookups, a link and a popup.

In four rounds with 20 local test tabs, Dandy’s release build used a median 558 MiB, down from 730 MiB with developer checks. Brave used 530 MiB and Chrome for Testing used 596 MiB. Dandy still used more idle CPU than either browser.

[Measurements against Brave, Chrome for Testing and Dandy Beta 9](docs/BETA_10.md) · [How to use one-off lookups](docs/MODEL_CLIENT_SETUP.md#one-off-lookups-in-beta-10-development-builds)

## Keyboard shortcuts

| Action | Shortcut |
| --- | --- |
| Open a tab, find a pin or search commands | ⌘T (type `>` for commands) |
| Edit the current URL in the command bar | ⌘L |
| Cycle recent tabs | Hold ⌃ and tap Tab |
| Switch Spaces | ⌃1–9 or ⌘⌥← or ⌘⌥→ |
| Toggle the sidebar | ⌘S |
| Add a split | ⌃⇧= |

## Install or upgrade

Open the DMG, drag **Dandy** into **Applications**, eject the disk image and open Dandy. Choose **Start fresh** or preview an import. If you already have an update-enabled build, use **Space options (…) → Check for updates…**. Save your work before choosing **Restart to update**. Beta 1 and 2 require a manual upgrade.

## Build and contribute

Dandy’s sidebar, Space model and assistant integration live in [personal/](personal/). The [patch series](patches/) connects them to a [pinned Chromium revision](chromium.lock.json). Chromium handles rendering, profiles, extensions and credential storage. [Architecture](docs/ARCHITECTURE.md) · [macOS build guide](docs/BUILD.md)

Run the offline tests from the repository root with Python 3.11 or newer.

```sh
python3 -m unittest discover -s tests -v
```

[Contributing](CONTRIBUTING.md) · [Report a security issue](SECURITY.md)

## License

Dandy’s local browser is open source and works without a Dandy account. Dandy’s original code is licensed under the [Mozilla Public License 2.0](LICENSE). If you distribute a build with changes to MPL-covered files, make the covered source available to its recipients. Chromium and third-party components retain their respective licenses. [Source and third-party notices](NOTICE.md)

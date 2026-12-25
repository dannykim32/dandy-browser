# Why switch to Dandy?

**Included in Beta 14 for Apple Silicon.** This guide describes the features introduced during Beta 13 development. [Beta 12 comparisons](BETA_12.md) cover a different build.

## Try the tour

Choose **Why switch to Dandy?** in Welcome or on the New Tab page. The three steps work offline. They use local HTML, CSS and links, with no scripts, tracking or automatic setup. You can return to New Tab at any point.

1. **Spaces.** Open two pages in one Space. Press **⇧⌘A** and type part of the other page’s title. Press **⌥Return** to see both side by side. [Preview a Chrome or Arc import](BROWSER_IMPORT.md) before saving. Firefox users can move bookmarks via HTML. A Space organizes pages. Separate profiles isolate sign-ins.
2. **Privacy.** Compare what two local sites actually received below. Open the methods in the tour to see what the test leaves out.
3. **Assistant tabs.** [Connect Codex or Claude Code](MODEL_CLIENT_SETUP.md) only if you want to grant access to sites in this profile. Ask it to compare two documentation pages and leave both open. Review the pages and revoke the grant in Settings when finished.

## Find a tab in this Space

Press **⇧⌘A** to find a tab or saved pin by title, site or folder. This shortcut searches only the current Space. For an address or a web search use **⌘T**.

Say you’re reviewing a change and remember the spec is somewhere in the **Payments** folder. Press **⇧⌘A**. Or press **⌘T** and choose **Find tabs** or type `@tabs`. Try `payments refund`. The words can come from different places, including the folder path, site, URL path, sidebar name and page title. Collapsed folders stay closed while you search.

- **Return** switches to the selected tab or reopens a pin marked **Closed**. Use **↑** and **↓** to move through all matches. The arrows above the results move five at a time.
- **⌥Return** or **Split beside** pairs two eligible open tabs. This keeps both pages open and creates no copies. For a closed pin, reopen it first.
- **Escape** dismisses the bar. Click **×** in the Tabs label to clear the lookup and return to ordinary search.

While the **Tabs** label is visible, a miss stays local. Dandy reads the current Space’s tab and pin metadata when the bar opens. It skips the active page, other Spaces, page bodies, URL query strings and fragments. Open the bar again to refresh the list. Ordinary **⌘T** without the Tabs label still sends a submitted web search to your chosen provider.

## Addresses and search suggestions

Press **⌘T** for an empty field or **⌘L** to edit the current address. Type to see recent history and bookmarks from this profile. Press Return to open or search what you typed. Use the arrow keys to choose a suggestion. With **Settings → Privacy and resources → Suggest searches as you type** enabled, the default search engine can receive partial queries and offer completions. This setting starts off for new profiles. Use `>` for commands and **⇧⌘A** for local tab search.

## Change your Space with an assistant

To change your Space color or icon, open the Space menu and choose **Space color** or **Space icon**. Or connect an assistant in **Settings → Model access**. Set **Settings access** to **Manage this Space** and ask “Make this Space sky blue.” Expand **Recent changes** to undo. For advice alone leave Settings access on **Help only**. [See what each permission allows](MODEL_CLIENT_SETUP.md).

## Two windows in one Space

1. Open a document and a reference page in the same Space. Press **⌘N** to open a new window in the same Space. To choose a specific inactive page, right-click it and select **Open in second window**. Drag the windows apart.
2. Both sidebars show the same tabs, pins and folders. Each window highlights its own active page. A small window outline marks the page in the other window. Click that web page to view it in both windows. Each view has its own scroll position and form state. Switching away releases the hidden view and can lose text you typed there. Following a link to a different URL gives that view its own tab. Splits, groups and assistant tabs stay with their window.
3. Open a third tab. Select a background tab from either sidebar to bring it into that window with its draft intact. Try **⇧⌘A** to find a tab across both windows. Reorder a row or close a tab and check both lists.
4. Click the red window button or choose **··· → Windows → Return to one window** to keep the pages together. **⌘W** closes the current view. If the other window still shows that page, its view and sidebar entry survive. Closing the last view removes the live tab from both lists.

You can also choose **··· → Windows → Open this Space in a new window** or press **⌘T**, type `>mirror` and press Return. Dandy picks another available page or opens a New Tab. Option-click a regular web page in the other window or choose **Open copy in this window** to keep a separate tab even after switching away. Dandy also keeps pages with an unsaved-change warning, audible media, active capture or picture-in-picture. The option is unavailable while a page loads, after a form POST, or for assistant tabs.

The two-window limit applies across both layouts. Return to one window before changing layouts. Switching to a different Space reunites a mirrored pair. Splits and groups stay together. An active assistant task can prevent closing its owner until the task finishes. A normal restart restores the pages to one window.

## Work in two Spaces at once

1. Start with two Spaces, for example Work and Research. In Work, open **··· → Windows → Open Research in new window**. Drag the windows apart.
2. Choose Work in the Research sidebar. Focus moves to the existing Work window. Each Space keeps its own tabs. Spaces that share a profile also share sign-ins.
3. Create a third Space. It appears in both sidebars and takes the place of the focused Space. The other window stays put.
4. In the Space you want to keep in front, choose **··· → Windows → Return to one window**. Switch back to the hidden Space to pick up its tabs again.

With two main windows already open, **⌘N** reveals an existing window. For independent tabs with the same sign-ins use **⌃⌘N**. For a quick lookup use **⌥⌘N**, then **⌘O** to open a web address in a Space. **⇧⌘N** opens or focuses Incognito.

Restarting returns to a single visible Space. To view two pages from the same Space instead, return to one window and follow [Two windows in one Space](#two-windows-in-one-space).

## What comes back tomorrow?

We opened 50 distinct local pages in one Space, quit Dandy and relaunched it twice. Both times, all 50 URLs returned exactly once, with the same Space ID and a test cookie and local storage value intact. We used the browser’s default startup behavior. The test launcher normally requests a blank tab each time, so this check explicitly omits that request.

To repeat the check with the pinned Chromium checkout and a development app on Mac, use the following command.

```sh
node experiments/tab-restore.mjs "$CHROMIUM_SRC" "$DANDY_APP" 50
```

This headless check uses a disposable profile and a local server. It measures tab identity by URL and checks first-party state on the first page. It doesn’t cover crash recovery, real account sessions, page contents in other tabs or unsaved forms.

## What reached the other site?

We set a first-party cookie on one site and embedded that site in another. We checked whether the embedded site got the original cookie and whether a link sent it a separate HTML audit ping. The first-party cookie worked and the link opened in every browser.

| Fresh headless profile on Mac | Original cookie received in iframe | Click ping received |
| --- | --- | --- |
| Dandy development build | No | No |
| Dandy Beta 12 | No | No |
| Google Chrome 159.0.8154.113 | Yes | Yes |
| Firefox 162.0.2 | No | No |
| Brave 1.101.68 after component startup | No | No |
| Dandy Beta 11, positive control | Yes | Yes |

Chrome and Brave results come from the [signed Beta 12 comparison](BETA_12.md#cross-site-privacy-and-compatibility) after component startup. Brave went further in that test. It stopped two sample tracker connections that Dandy attempted, varied canvas output across sites and sent Global Privacy Control. Chrome also loaded local tabs faster than Beta 12 in the separate 20-tab comparison.

For Firefox we used a [second loopback fixture](../experiments/site-boundaries.py) without WebDriver preferences. Two runs each of Firefox, the development build and signed Betas 11 and 12 agreed within each build. Beta 12 anchors the two fixtures. These were separate experiments. Both used 127.0.0.1 and localhost, a Secure SameSite=None cookie and an ordinary link with a ping attribute. The second fixture waited one second after navigation for a ping. All four isolated first-party local storage and none sent the Global Privacy Control header in that iframe. See the [per-run observations](../experiments/results/beta-13.json).

A blocked cookie and a missing ping say little about other tracking techniques. A site can still associate clicks with an account or use scripts. Component updates and user preferences can change results. The Firefox comparison does not measure fingerprinting, tracking lists, vendor telemetry or speed.

## How much text did the assistant need?

In the [Beta 12 Claude Code experiment](BETA_12.md#claude-code-on-signed-in-sites), each connector completed 12/12 tasks. Dandy exchanged 4,157 browser request and reply tokens per chat compared with 21,360 through agent-browser on Chrome. That’s 81% less browser text. Total session tokens including cache reads were 441,150 and 590,874 respectively. These are medians of three chats per connector. The experiment compares integrations on these tasks. It cannot predict costs on other tasks.

## With 100 tabs open

We changed the sidebar to look up tab IDs in an index and retain unchanged Temporary rows. It still rebuilds changed rows and treats splits and saved pages separately. A browser test keeps a reference to an unrelated tab through a real navigation and verifies both the updated title and the surviving row.

| Build and run | Median open + load | First 20 | Last 20 | Footprint at 100 |
| --- | ---: | ---: | ---: | ---: |
| Before 1 | 56.1 ms | 39.9 ms | 69.0 ms | 2,083 MiB |
| Before 2 | 51.0 ms | 35.0 ms | 67.2 ms | 2,092 MiB |
| Candidate 1 | 39.0 ms | 31.9 ms | 47.0 ms | 2,084 MiB |
| Candidate 2 | 37.3 ms | 32.0 ms | 44.1 ms | 2,098 MiB |

Median time per additional tab fell about 29% across these two runs per build. Memory was similar. Both local builds used Chromium 159.0.8154.113 on the same Apple Silicon Mac. The before runs preceded the candidate runs. Cache warmth, scheduling and other work could affect the difference.

The [fixture](../experiments/tab-footprint.mjs) starts one tab, then times 99 more. Each measurement includes creating a tab and loading local HTML. It verifies titles and 100 paragraphs per page. The footprint sums process measurements, which can overlap. The [timings](../experiments/results/beta-13.json) exclude startup. This small, headless workload does not measure live site speed, foreground typing latency or battery life.

Run these commands from the source root using paths to a pinned checkout and browser executables. Each invocation uses a disposable profile. Repeat with a new output directory per timing trial.

```sh
python3 experiments/site-boundaries.py firefox "$FIREFOX_EXECUTABLE"
python3 experiments/site-boundaries.py dandy "$DANDY_EXECUTABLE"
node experiments/tab-footprint.mjs "$CHROMIUM_SRC" "$DANDY_EXECUTABLE" "$NEW_OUTPUT_DIR" 100
```

## Offline phishing warnings

Before a main-frame HTTP or HTTPS request, including a redirect target, Dandy compares the exact hostname against a local snapshot. The snapshot contains 5,602 matches between two public phishing lists. IPs, public suffixes, unknown registries and private registry roots are excluded at runtime. A match blocks navigation with a local warning. A parent match alone never blocks a subdomain. The list contains no information about Dandy users.

Try `https://site-warning.dandy.test/` in this development build. This reserved test host exercises the warning without visiting a reported site. It remains enabled even after expiry, so it cannot prove list freshness. The automated test checks a direct visit and a redirect with a local request counter and verifies a different subdomain still opens.

**Coverage is limited.** The list expires 30 days after collection and refreshes with a browser build. There is no live reputation check or download verdict here. New threats, pages on other hosts and embedded resources can be missed. A listed host can recover before expiry. Report a mistaken block without including browsing history, account details or private URLs. Production Google Safe Browsing remains unconfigured.

[Beta 15 development builds](BETA_15.md) show the list’s date and state in Settings.

### Maintainer checks

Run `python3 scripts/site_protection.py` to check the snapshot offline. Release staging requires a snapshot under seven days old. To refresh, run `python3 scripts/site_protection.py --refresh` on the build machine, review both provider digests, overlap and notices, then commit and rebuild. Only that explicit command contacts the two providers. Recheck feed terms and false positives before distribution. The local table keeps sorted 128-bit SHA-256 prefixes and the [source licenses](../NOTICE.md#phishing-list-data). Hashes are a compact lookup format. They do not make public hostnames secret.

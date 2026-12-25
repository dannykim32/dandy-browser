# Beta 10 development measurements

December 23, 2026 · Apple M5 Pro · 48 GB · macOS 26.7.3 · Apple Silicon

## Keeping one copy of a page

Open a web address with **⌘T**, promote it from a temporary window, or follow an ordinary new-tab link. A matching live tab in the selected Space comes forward without a reload. The whole address matters, including query parameters and fragments. **⌘L** still edits the current tab. Existing copies stay open. To make another, right-click a live tab and choose **Duplicate tab**.

The [web link check](../experiments/tab-reuse.mjs) uses real clicks on a local fixture. It verifies that a Command-click and an ordinary new-tab link reveal an unsent draft without another request. Different queries, POSTs, links with an explicit opener and sized popups keep their own page. There is no global rule that merges restored tabs, saved identities, new windows, assistant requests or arbitrary script-driven navigation.

**Move to** groups destinations by Space, then by folder. A folder containing other folders offers **Move here**. An ordinary live tab can move to a different Space sharing the same profile. The move preserves the live document and tab ID. A last tab leaves a blank page behind. If the destination already has the URL, both documents stay intact. Separate profiles, split pairs, grouped tabs, Favorites and assistant-owned pages are excluded from live transfers. Folders and dormant pins can be reorganized within their own Space.

## Repeated dashboard queries

Fifty local query URLs previously left 50 tabs. Replaying the same sequence after the fix left one background tab. We then compared the two modes in the same release configuration using fresh profiles and the bundled connector. Each response had to contain the expected value, the original Settings tab had to stay visible and the tab count had to match after each request.

| Mode | Correct answers | Tabs left per run | Median browser footprint |
| --- | ---: | ---: | ---: |
| Default reuse | 150/150 | 1 | 286 MiB |
| Explicit separate tabs | 150/150 | 50 | 1,072 MiB |

These are three runs per mode with 50 calls each. One additional JSON run and one delayed-render run returned another 100/100 correct answers and left one tab each. The [trial data](../experiments/results/beta-10-performance.json) records each run. Memory includes the original Settings tab and is measured after the workload. This is a local fixture with a scripted MCP client. It cannot diagnose a particular production service, predict model tool choice or establish a universal tab limit.

An upgrade check also paired the archived Beta 8 adapter with the new browser in a disposable profile. A local response delayed by 21.2 seconds exceeded the navigation deadline. A plain follow-up read recovered the expected result, then 50 additional opens reused one tab.

The diagnostics fixture also exercises navigation past a short deadline, a queued read, empty previews, bounded long responses, superseded documents, downloads, delayed and immediate HTTP 204 responses, and redirect privacy. [Slow page recovery](MODEL_CLIENT_SETUP.md#slow-pages-in-beta-10-development-builds)

## What an assistant can finish in one call

The task was to open ten local dispatch reports in sequence and retrieve the correct time from each. The same installed Dandy connector ran all three variants. The baseline used `open_page(preview=false)` followed by `read_section`. The other two passed `read_after` on open. Only the last variant asked for `close_after_read`. These trials predate automatic reuse. On newer builds the first two modes explicitly request separate tabs to reproduce the original workload.

| Workflow | Correct | Calls per 10 | Extra tabs left | Browser footprint after 10 | Time per lookup |
| --- | ---: | ---: | ---: | ---: | ---: |
| Open, then read | 30/30 | 20 | 10 | 501 MiB | 31.5 ms |
| Open and read together | 30/30 | 10 | 10 | 502 MiB | 30.5 ms |
| Open, read and release | 30/30 | 10 | 0 | 262 MiB | 34 ms |

Combining the open and read halved tool calls. It had little effect on browser memory while all ten tabs stayed open. Releasing the tabs reduced the median footprint from 502 to 262 MiB (48%) and added 3.5 ms to the median local lookup compared with keeping the tabs open in the combined workflow. The test does not measure model token use or end-to-end chat speed.

Each row covers three fresh runs. Calls count host-facing MCP tool requests, excluding initialization. A combined call still makes separate requests to Chromium. Times are medians of the three within-run medians, including local adapter and page work. They exclude model reasoning, remote network latency and startup. The harness speaks MCP directly, with a disposable Codex configuration. No model inferred an answer or picked a tool. The memory column covers the browser process tree, including the original Settings tab, after the workload. It excludes the external host.

When the phrase is missing or only appears outside a returned excerpt, the connector leaves the page open. Dandy checks the exact new tab before closing. Selecting it, moving it to another window or marking it as saved protects it from cleanup. A successful lookup can still leave a history entry. [Permissions and options](MODEL_CLIENT_SETUP.md#one-off-lookups-in-beta-10-development-builds)

## Does the browser take focus?

In a separate visible macOS run, the test brought the previous app back to the front after pairing. It watched activation notifications while the connector opened, read and released ten local pages, followed a job description link by reference, and clicked a button that requested a sized popup. **Zero app switches** were recorded. The original app stayed in front. The three hiring pages were hidden tabs when inspected.

This tests an already running browser and an established pairing. Setup, macOS prompts, actual hiring sites, embedded frames and assistants using other browser tools fall outside the test. The popup stayed in the background. It did not become a new controllable page for the assistant.

## Searching a Space with 500 saved pages

The command bar now decodes the saved organization once and invalidates it on a preference change. Each edit checks live tab state, ranks matches by title, URL, folder and recency, and reuses the same five result views when their IDs stay in order. Selecting an action rechecks the current target. The initial command list keeps Split View within reach. Type `>` to browse the full catalog.

In a headless browser test on this Mac, median **UI-thread CPU per edit fell from 2.165 ms to 0.276 ms** (87% less). Both runs used the same assertion-enabled Chromium build settings. The fixture has 499 partial title matches before a stronger prefix match. Each of six batches typed prefixes of “report sum” three times, 30 edits per batch. Batch means in microseconds were 2240, 2179, 2082, 2151, 2145, 2202 before and 309, 258, 279, 256, 272, 286 after. This measures filtering and synchronous view updates after the bar opens. It excludes setup, actual key delivery, painting and network activity. Timing is diagnostic only.

To rerun the current measurement from a built macOS output directory, use the test binary with its normal resources alongside it.

```sh
./workspace_browser_tests --headless --use-mock-keychain --measure-dandy-command-bar \
  --test-launcher-print-test-stdio=always --test-launcher-retry-limit=0 \
  --gtest_filter=CommandBarBrowserTest.LargeSpaceKeepsBestMatchesAndBoundsInitialActions
```

## Distribution build comparison

A non-debug build still enabled developer assertions. We compared the same Dandy source with those checks enabled and disabled, alongside two other browsers. We changed only `dcheck_always_on` in the distribution configuration. This also changes V8 debug checks. Both builds retain the V8 sandbox. Developer builds keep their diagnostics.

| Browser | 1 tab MiB | 20 tabs MiB | Settled MiB | Back to 1 MiB | 1 tab CPU % | 20 tabs CPU % | Settled CPU % | Back to 1 CPU % |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Dandy · release checks | 169.6 | 558.0 | 551.6 | 195.8 | 1.11 | 2.14 | 1.83 | 0.03 |
| Dandy · developer checks | 210.6 | 730.4 | 728.9 | 247.1 | 1.69 | 3.02 | 6.08 | 0.14 |
| Chrome for Testing 159.0.8154.112 | 188.3 | 596.3 | 590.0 | 406.4 | 0.12 | 0.26 | 0.01 | 0.02 |
| Brave 1.101.68 | 134.6 | 530.4 | 530.8 | 163.9 | 0.17 | 0.27 | 0.15 | 0.04 |

At 20 tabs, the release build used **24% less memory** than the developer-check build in this test. The four release results ranged from 549 to 593 MiB, compared with 717 to 737 MiB with developer checks. The release median fell between Brave and Chrome for Testing. After another 20 seconds to settle, Dandy still used more CPU than both. Its settled samples ranged from 0.66% to 2.62% of one core. These short, local trials cannot establish battery life or performance on a busy website.

We rotated browser order across four rounds with fresh profiles and no concurrent builds. Each cell is the median of the four run medians. The workload and sampling method below apply, with one extra idle measurement before closing tabs. All 16 trials passed the process stability checks. These measurements preceded the assistant tab reuse change and used ordinary tabs. [Trial data and run order](../experiments/results/beta-10-performance.json)

## Earlier sidebar comparison with developer checks

| Browser | One tab, MiB | 20 tabs, MiB | Back to one, MiB | One tab, CPU % | 20 tabs, CPU % | Back to one, CPU % |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Dandy Beta 10 development | 209.6 | 731.0 | 252.8 | 1.86 | 3.23 | 1.22 |
| Dandy Beta 9 candidate | 209.1 | 729.5 | 250.7 | 1.40 | 3.37 | 1.16 |
| Chrome for Testing 159.0.8154.112 | 190.4 | 592.8 | 407.8 | 0.11 | 0.24 | 0.10 |
| Brave 1.101.68 | 137.9 | 529.3 | 166.0 | 0.18 | 0.29 | 0.06 |
| Dandy before sidebar changes | 209.1 | 739.3 | 250.7 | 1.51 | 4.09 | 1.18 |

In this earlier comparison, Dandy used 138 MiB more than Chrome for Testing and 202 MiB more than Brave, with higher CPU use than either. Its footprint was close to Beta 9. After closing 19 tabs Dandy fell below Chrome for Testing and stayed above Brave. Three short runs cannot establish a general speedup from the sidebar changes.

Each entry is the median of three fresh-profile runs. We measured one local page, then 20 same-origin pages with 100 paragraphs each, then closed 19. Each phase settled for 2.4 seconds before seven samples spaced 600 ms apart. Memory sums macOS per-process physical footprint charges. Shared resources can affect the total. CPU uses the six interval deltas of cumulative user and system time, where 100% is one core. We reject intervals with missing or changed process identities. The [trial data](../experiments/results/beta-10.json) includes process counts and order.

Dandy and Brave used Chromium 159.0.8154.113. Chrome for Testing was one patch version earlier. We used the signed Beta 9 candidate, a local distribution build for Beta 10, and official testing or release binaries for the two comparison browsers. We alternated the four initial builds, then ran the final Dandy build separately. Build flags, services and process retention differ. The samples used headless Puppeteer, disabled background networking, no user accounts or extensions and no real site workload. The figures cannot predict battery life or rank retail browsers on real websites.

A separate Dandy trace still showed renderer garbage collection after an extra 16 seconds of settling. This identifies a contributor to CPU time. It does not isolate the cause of the gap. The sidebar regression test verifies that resource and attention notifications preserve existing rows. Dandy still processes loading notifications because saved destinations and titles depend on them.

## Cross-site cookie check

The server set a synthetic unpartitioned Secure, SameSite=None cookie on 127.0.0.1, then recorded whether it arrived on a first-party request and in a localhost iframe. These are different loopback sites. All four browsers sent it first-party. In fresh profiles Brave withheld it in the iframe. Both Dandy builds and Chrome for Testing sent it. Enabling Dandy’s third-party cookie block withheld it in the iframe and preserved first-party access. Restarting retained the setting, and reversing the change restored the initial behavior.

One early run timed out interacting with the restored startup tab via Puppeteer. The restart probe now opens a fresh tab in the same profile and bounds protocol waits. Three consecutive runs passed.

This tests one cookie, with no exception configured. It says nothing about ads, fingerprinting, partitioned storage, other tracking methods or all upstream network traffic. [Privacy and resources](PRIVACY_AND_DATA.md)

## Reproduce

Use macOS, a pinned Chromium checkout with its bundled Puppeteer, Node.js and Python 3. Supply the actual path to the browser executable for each trial. A Dandy app bundle also works. The connector experiment needs a Dandy build with the bundled adapter and an installed Codex CLI. Its home, pairing and host configuration are temporary.

```sh
node experiments/tab-footprint.mjs "$CHROMIUM_SRC" "$BROWSER_EXECUTABLE" "$NEW_OUTPUT_DIR" 20
node experiments/tab-footprint.mjs "$CHROMIUM_SRC" "$BROWSER_EXECUTABLE" "$NEW_IDLE_OUTPUT_DIR" 20 --idle
node experiments/privacy-probe.mjs "$CHROMIUM_SRC" "$BROWSER_EXECUTABLE"
node experiments/privacy-probe.mjs "$CHROMIUM_SRC" "$DANDY_APP" --settings
for mode in separate combined release queries queries-kept queries-json queries-delayed diagnostics; do
  node experiments/assistant-lookup.mjs "$CHROMIUM_SRC" "$DANDY_APP" "$mode"
done
```

The optional focus check opens a visible test browser and temporarily returns focus to the previously active app. Run this on an unlocked Mac with Xcode command line tools and avoid switching apps during the check.

```sh
node experiments/assistant-lookup.mjs "$CHROMIUM_SRC" "$DANDY_APP" focus
```

Use a new output directory for every run. The settings probe clicks each of the four controls independently, reads the backing preferences, restarts the same disposable profile and reverses the changes. The headless assistant probe checks Settings visibility after each completed lookup. The two-call workflow checks it after the read. Headless visibility cannot establish macOS focus behavior. For earlier model-driven trials, see [signed-in workflows](SIGNED_IN_COMPARISON.md). Those results used different builds and tasks.

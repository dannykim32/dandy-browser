# Beta 12 browser comparisons

December 23, 2026 · Apple M5 Pro · 48 GB · macOS 26.7.3

The performance and Claude Code comparisons used the local distribution build. We repeated the privacy checks on the signed Beta 12 candidate. The signed Beta 11 download has different defaults. [Per-run measurements, prompts and scoring rules](../experiments/results/beta-12.json)

## Opening and keeping 20 tabs

| Median of three trials | Beta 11 | Beta 12 | Chrome | Brave |
| --- | ---: | ---: | ---: | ---: |
| Launch to protocol ready | 446 ms | 430 ms | 444 ms | 398 ms |
| Create and load a local tab | 35.37 ms | 30.56 ms | 22.29 ms | 29.30 ms |
| Physical footprint at 20 tabs | 558 MiB | 551 MiB | 542 MiB | 533 MiB |
| CPU at 20 tabs, median interval | 2.00% | 0.36% | 0.37% | 0.28% |
| CPU at 20 tabs, mean interval | 2.08% | 0.50% | 0.41% | 0.52% |
| CPU after another 20 s, median interval | 1.03% | 0.24% | 0.32% | 0.02% |
| CPU after another 20 s, mean interval | 3.54% | 3.42% | 3.46% | 4.84% |
| Footprint after closing 19 tabs | 193 MiB | 192 MiB | 187 MiB | 164 MiB |

Compared with Beta 11, Dandy reduced median CPU in the first 20-tab window by **82%** and the time to open and load a local tab by **14%**. Dandy’s median first-window CPU ranged from 0.27% to 0.38% across trials, overlapping Chrome’s 0.36% to 0.42%. The 0.01 percentage point difference is too small to call. Short bursts in the later window drove up mean CPU in all four browsers.

Chrome finished opening tabs 8.27 ms sooner and used about 9 MiB less at 20 tabs. All three Chrome trials were faster on tab loading. Dandy’s 14 ms lead in median launch time is small for a three-trial sample. These measurements do not support an overall speed or battery-life ranking.

Chromium’s periodic stack sampler was doing work even in idle tabs. In an isolation test on Beta 11, disabling just that sampler brought the median consumed CPU in one 20-tab window from over 1% of a core to about 0.12%. The Mac release build now skips automatic sampling. Explicit profiling, development diagnostics, crash handling and process isolation remain available.

Dandy also groups intermediate title, favicon and loading changes for a temporary tab over at most 16 ms of scheduled delay. A finished load, a pin, a Favorite, a structural change or a selection still uses the normal queue. An earlier version delayed saved titles too. Tests caught stale titles after pinning during navigation and a failed drag to Temporary. We narrowed batching and reran both scenarios. A third check caught a pending redraw after navigation, so finished loads now flush the pending work. All three passed five consecutive runs.

A diagnostic trace of 35 successive local tabs recorded 120 sidebar refresh tasks before batching and 52 afterward. Their summed UI-thread time fell from 413 ms to 131 ms. This is one trace per build, measuring the refresh tasks alone.

### Method

The [runner](../experiments/compare-resources.py) launches one fresh process tree at a time. Each browser runs three times in varying order. The [fixture](../experiments/tab-footprint.mjs) verifies all 20 page titles and 100 paragraphs per page before measuring. Each phase takes seven samples 600 ms apart, starting after 2.4 seconds. An additional 20-second pause separates the two 20-tab phases. After closing 19 tabs it checks one remains.

Launch measures time until the automation protocol is ready. A tab measurement includes creating a page and loading local HTML. We take the median of the 19 tab times per trial. Physical footprint sums macOS process footprints, with possible shared-memory overlap. CPU uses changes in cumulative user and system time over complete intervals. One full core is 100%. The table reports medians across trials. The data includes both averages and medians within each sampling window so brief spikes remain visible.

All four used Chromium 159.0.8154.113, including retail Google Chrome and Brave 1.101.68. These are headless runs with background networking disabled, no normal profile and no live website workload. The first rotation overlapped some unrelated window and connector tests. The browser processes under comparison ran one at a time. These tests cannot establish battery life, foreground responsiveness, typical RAM savings or general browsing speed.

```sh
python3 experiments/compare-resources.py "$CHROMIUM_SRC" "$NEW_OUTPUT_DIR" \
  --candidate "$DANDY_12_APP" --baseline "$DANDY_11_APP" \
  --chrome "$CHROME_EXECUTABLE" --brave "$BRAVE_EXECUTABLE"
```

## Cross-site privacy and compatibility

**Brave provided broader tracking protection in this test.** Dandy blocked third-party cookies and link audit pings from the first offline launch. After startup with component downloads enabled, Brave matched both protections and also prevented two sample tracker connections. Only Brave changed the canvas output between sites and sent Global Privacy Control.

| After component startup | Dandy Beta 12 | Chrome | Brave |
| --- | ---: | ---: | ---: |
| First-party cookie and ordinary link worked | Yes | Yes | Yes |
| Embedded site received its unpartitioned cookie | No | Yes | No |
| Embedded site saw its first-party local storage | No | No | No |
| Cross-site referrer | Origin | Origin | Origin |
| Ordinary link sent a separate audit ping | No | Yes | No |
| Global Privacy Control sent | No | No | Yes |
| Tracker connections attempted, out of two | 2 | 2 | 0 |
| Distinct canvas results across three sites | 1 | 1 | 3 |
| Sites whose canvas result changed on restart | 0 | 0 | 3 |

**Why startup matters.** In the original offline test, Brave sent the audit ping. In fresh offline profiles all three browsers also attempted both tracker connections. We repeated the tests after giving a blank profile in each browser 40 seconds online to fetch normal browser components. Brave then suppressed the ping and both tracker connections. Dandy and Chrome produced the same results in both conditions. We kept extensions enabled in the matched reruns. The difference between runs does not establish which individual component caused it. One Brave repeat timed out waiting for the link navigation. We switched the probe to a fresh tab for every browser and repeated both conditions. The results matched the earlier complete runs.

### What we measured

We used disposable headless profiles on the same Mac with signed Dandy build `8154.113.12`, Chrome `159.0.8154.113` and Brave `1.101.68`. The [recorded results](../experiments/results/beta-12-privacy.json) include both startup conditions. Browser components can change independently of the browser version.

- **Cookies and pings.** The [link and storage test](../experiments/privacy-probe.mjs) checks a Secure, SameSite=None cookie set on 127.0.0.1 in an iframe embedded from localhost. It also checks local storage, referrers, the Global Privacy Control header and JavaScript property. The server confirms a normal link loaded and watches 500 ms for the separate HTML audit request. Sites can still log clicks with JavaScript. Global Privacy Control signals an opt-out preference to sites.
- **Tracker connections.** The [local proxy](../experiments/privacy-boundaries.mjs) serves three synthetic sites and refuses every HTTPS tunnel. It counts attempts to load Google Analytics and Meta Pixel scripts. A neutral third-party script reached the proxy in every run. No test requests reached those companies. We counted connection attempts, so a zero can mean the browser blocked a request or substituted a local resource.
- **Canvas.** We drew identical text and shapes on three sites. Repeated reads on each page and a return to the first site had to match. We compared the drawings again after restarting the same profile. We stored counts only. Variation makes that one signal harder to match across sites. A stable drawing alone cannot identify a person.

The [raw data](../experiments/results/beta-12-privacy.json) records a client-side block for Meta Pixel and a load event without a connection for Google Analytics in Brave after startup. The latter is consistent with a local substitute.

These probes cover two tracker URLs and one fingerprinting technique. They do not rank every privacy feature, measure vendor telemetry or establish how often real sites break. For the design behind these protections, see [Brave Shields](https://brave.com/shields/) and [Brave’s fingerprinting defenses](https://brave.com/privacy-updates/4-fingerprinting-defenses-2.0/).

The Dandy probe also changes four Settings controls, restarts the browser and reverses the changes. It adds a site exception through Settings and confirms that the embedded cookie works again while the global block stays on. It checks two disposable Beta 11 profiles upgraded to the candidate, one with untouched defaults and one with deliberate choices. Blocking third-party cookies can affect embedded sign-ins. [Exceptions and other tradeoffs](PRIVACY_AND_DATA.md)

```sh
node experiments/privacy-probe.mjs "$CHROMIUM_SRC" "$DANDY_12_APP" --settings "$DANDY_11_APP"
for browser in "$DANDY_12_APP" "$CHROME_EXECUTABLE" "$BRAVE_EXECUTABLE"; do
  for probe in privacy-probe privacy-boundaries; do
    node "experiments/$probe.mjs" "$CHROMIUM_SRC" "$browser"
    # Opt in to a separate online startup before the offline test.
    node "experiments/$probe.mjs" "$CHROMIUM_SRC" "$browser" --warm-components
  done
done
```

## Claude Code on signed-in sites

| Release candidate | Dandy MCP 0.7.1 | agent-browser 0.45.1 on Chrome |
| --- | ---: | ---: |
| Correct answers backed by result tabs | 12/12 | 12/12 |
| Browser calls per chat | 15 | 26 |
| Browser request and reply tokens | 4,157 | 21,360 |
| Total session tokens including cache reads | 441,150 | 590,874 |
| Elapsed per chat | 27.9 s | 35.2 s |
| Tabs on task sites at finish, by chat | 4, 4, 4 | 4, 4, 4 |

Dandy exchanged 81% less browser text and needed 11 fewer calls per chat. Each chat asked for four separate result tabs. Both integrations left exactly those four in all three chats. Counts of correct answers are totals. Calls, tokens and elapsed time are medians of three chats per connector.

Earlier Dandy runs left 10, 6 and 6 tabs. Following an ordinary link opened a new page, and switching between tasks lost track of the starting page. Dandy now follows direct links in the untouched assistant tab and can return to the same task and exact URL without a reload. A first fix left 6, 4 and 4 tabs. We reproduced the remaining duplicate pages after a stale click and a history rewrite. The final build rejects the expired reference without claiming the current tab. Selecting a tab yourself still protects it. Explicit new tabs, site popups and pages containing edits can still leave more than one tab per task.

### What changed during testing

| Checkpoint | Dandy correct | Chrome integration correct | Median seconds, Dandy / Chrome |
| --- | ---: | ---: | ---: |
| Signed Beta 11 baseline | 9/12 | 12/12 | 33.4 / 41.0 |
| Early Beta 12 | 9/12 | 12/12 | 31.8 / 41.0 |
| Allow exact route restoration | 12/12 | 12/12 | 36.2 / 28.8 |
| Group sidebar updates | 12/12 | 12/12 | 33.8 / 30.6 |
| Join split text and support waiting on controls | 12/12 | 12/12 | 29.6 / 26.7 |
| New client working directory | 12/12 | 12/12 | 26.5 / 35.5 |
| Follow links in place and remember task pages | 12/12 | 12/12 | 30.9 / 34.0 |
| Resume after rejected actions and history changes | 12/12 | 12/12 | 27.9 / 35.2 |

The first two rows share one Chrome run. Both integrations completed 72/72 across the last six comparisons, repeating the same 12 tasks. Across those 18 chats per connector, Dandy’s median time was 30.15 s versus 33.2 s for the Chrome integration. Median browser text was 3,683 versus 22,092 tokens. Total session tokens were 462,806.5 versus 439,408.5. The builds, sites and model responses varied. Browser text savings persisted. Overall speed and session token counts varied enough that a general cost or speed advantage remains unproven.

After narrowing sidebar batching and clarifying tool argument errors and descriptions, an additional validation attempt timed out in both Claude clients after 270 seconds with no model output or task tabs. We stopped the next stalled pair and left that attempt unscored. We repeated the complete comparison from an empty temporary client working directory outside Documents. Both clients completed all three rounds there. We did not isolate the cause of the stall.

The [same three prompts](SIGNED_IN_COMPARISON.md#reproduction-and-limits) each cover shopping and HR demo sessions, a public sports table and documentation. A point requires a matching answer and evidence in a separate result tab. Each connector ran three fresh Claude Code 2.1.357 chats with Sonnet 5.6, one server per chat, 32 turns and a 270-second deadline. The two integrations ran concurrently. Some trials, including the last pair, overlapped local builds or tests. Network and model latency varied. Time covers the model process, excluding setup.

Browser tokens count the tool arguments and replies using o200k_base. Total session tokens are host-reported input, cache reads, cache creation and output. They measure different things. Neither number directly measures cost.

The first runs exposed a real failure. The shopping app loaded the requested page, navigated to its own root and restored the route through the History API. Dandy treated this as an unrelated page replacement. During a background open the initial frame may now initiate one same-origin hop to the root, with no user gesture or server redirect. The exact requested URL must return by DOMContentLoaded. Intermediate documents are unavailable to the connector. A changed query, second hop or cross-origin replacement still fails.

The [local regression cases](../experiments/assistant-diagnostics.mjs) also cover split text, protected inputs and table boundaries. The connector can wait for a control to appear without opening the page again. The tests use public demo accounts and local fixtures. They do not establish compatibility with every workplace SSO flow.


## Usability checks

The distribution build passed six organization tests, 190 session tests, 240 headless browser cases across 255 phases and 145 Python tests. The exported source passed 142 Python tests. The six visible tests cover rapid Space switching, shared and separate profiles, typing and extension popups. An earlier run timed out behind a macOS Documents permission prompt. A byte-identical copy of the final test executable passed all six from a temporary folder outside Documents.

In a separate foreground test, ten assistant lookups, a direct link and a popup produced zero Dandy activations or application switches. Fifty delayed responses and 50 JSON queries each returned all expected matches with one remaining assistant tab per sequence. These are controlled fixtures on a running browser. macOS prompts and third-party sites may still take focus.

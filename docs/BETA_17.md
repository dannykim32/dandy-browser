# Beta 17 launch checks

[Release notes and limitations](RELEASE_STATUS.md#beta-17)

## Signed build

Build `8195.44.17` comes from `601a7c8bb445`. After the Downloads shortcut landed, the final pre-sign run passed 495 native cases (6 organization, 188 sessions, 294 headless, 7 foreground), 226 Python tests and one Node check. The earlier development runs below describe how the build changed.

Gatekeeper accepted the notarized DMG and app. Finder showed the drag-to-Applications layout. A quarantined copy in a disposable folder opened the welcome screen, and the new sidebar button opened searchable Download History. The mounted installer and updater archive contained the same app. A local Sparkle installation test installed that exact app on quit. Separate signed Beta 16 → 17 profile tests verified 50 tabs through two launches, along with the Space catalog, a bookmark, a cookie and local storage. A downloaded file appeared immediately in Downloads and remained listed after restart. The built-in phishing test address triggered a warning on both launches.

The signed connector checks exercised two temporary grants, denied cross-client edits, rejected a stale setting change and verified undo. A fixture with 50 queries left one tab open. These tests used disposable data.

## Public update verification

All four downloads from the [public release](https://github.com/dannykim32/dandy-browser/releases/tag/v0.1.0-beta.17) matched the staged files byte for byte. The live feed matched the signed appcast. The shipped release check returned 0.

- **In-app upgrade.** With automatic updates enabled, a disposable signed Beta 16 copy offered 160.0.8195.44 through **Space options → Check for updates…**. **Install and Relaunch** replaced it with the exact notarized Beta 17 app. A second Dandy instance was already running. The disposable window did not reopen on its own, so we launched the upgraded copy again with the same isolated home. Both tabs, the bookmark, the Space catalog and the automatic update setting were intact. Automatic window reopening with a single installed copy remains unverified.
- **Install on quit.** A separate Sparkle test using Beta 16’s updater framework and public feed downloaded and installed the same notarized app on quit. A signed Beta 16 profile preserved a bookmark, cookie, local storage and the Space catalog through the installed build’s first and second launches. This test triggered a background check directly.

## Chromium 160 regression pass

On December 26, 2026, the Apple Silicon distribution build compiled against [Chromium 160.0.8195.44](https://chromium.googlesource.com/chromium/src/+/5889dad322d30e3302e2bdaed2c4ad7cdb46a4a6). The 64 patches replayed and reversed exactly. The patched checkout matched the exported series. GN checked the Dandy targets and the app reported the pinned engine version.

| Final native run | Cases passed | What was checked |
| --- | ---: | --- |
| Organization | 6 | Saved state, schema handling and profile isolation |
| Sessions | 188 | Persistence, restore and window ownership |
| Headless browser | 293 | 311 phases including restart setup, both importers, command dispatch, settings, assistant permissions and site protection |
| Foreground browser | 7 | Rapid and isolated Space switches, handoff, typing, quick lookup and two extension tests |

All 494 cases passed. Test launcher retries were disabled. Chromium removed three focused tab group session tests and added one session saving metric test. That accounts for the change from 496 on 159. All 318 browser phases are still present. Another 213 Python tests and the work portal Node test passed.

The initial run exposed a crash during import and isolated Space creation. Both paths now use Chromium’s default avatar helper because the old index is invalid. macOS also requested Documents access for the test executable. The first isolated run lacked Chromium’s `chrome/test/data/title1.html` extension fixture. Once copied, all seven foreground checks passed from a temporary directory with the same binary, framework, resources and test page.

### Recovery checks

The [50-tab probe](../experiments/tab-restore.mjs) enumerates all page targets without attaching a debugger to every unloaded tab. It compares the complete URL list after each restart and checks a cookie, local storage and the Space ID. The optional upgrade run opens the previous app only for the first launch. Both runs use throwaway profiles.

```sh
node experiments/tab-restore.mjs "$CHROMIUM_SRC" "$DANDY_APP" 50
node experiments/tab-restore.mjs "$CHROMIUM_SRC" "$DANDY_APP" 50 --upgrade-from "$BETA_16_APP"
node experiments/crash-restore.mjs "$CHROMIUM_SRC" "$DANDY_APP"
node experiments/extension-window.mjs "$CHROMIUM_SRC" "$DANDY_APP"
```

All 50 tabs and the first-party test state survived both relaunches on 160. The same check passed when signed Beta 16 created the profile and the local candidate handled both relaunches. These checks cover profile migration. See the signed build section for the separate installer test.

The [crash probe](../experiments/crash-restore.mjs) waits for a persisted crash marker before terminating its own disposable child. Otherwise a short run can still look like a clean exit. Headless recovery explicitly requests restore and suppresses the prompt in that probe only. In the visible check, an immediate automated press left the New Tab page open. After allowing the prompt to settle, pressing **Restore** without either switch recovered all 14 tabs in two independent windows, including the newest tab. The Space IDs and local storage survived the next normal restart.

### Resource use compared with Beta 16

We ran four paired trials on one Apple Silicon Mac, alternating which build ran first. Each [headless trial](../experiments/tab-footprint.mjs) used a fresh profile, disabled background networking and loaded 20 local pages of 100 paragraphs each. We waited 20 seconds before the idle phase, then closed 19 tabs. These are medians across trials.

| Measure | Signed Beta 16 | Local Chromium 160 build |
| --- | ---: | ---: |
| Additional tab through page load | 29.00 ms | 29.57 ms |
| One tab | 170.99 MiB | 170.50 MiB |
| 20 tabs | 547.79 MiB | 545.70 MiB |
| 20 tabs idle | 543.36 MiB | 543.28 MiB |
| After closing 19 tabs | 195.97 MiB | 195.77 MiB |
| Idle CPU, 3.6 seconds | 3.70% | 4.55% |

The [process sampler](../scripts/measure_process_tree.py) sums physical footprint across processes, which can count shared memory more than once. Each CPU result averages six 0.6-second intervals per trial, expressed as a percentage of one core. Time to the debugging protocol varied from 535 to 6,078 ms on Beta 16 and 392 to 894 ms on the candidate. That measurement cannot establish how quickly a usable window appears.

We repeated the idle measurement over 36 seconds, with nine 4-second intervals per run and both run orders. The two means for Beta 16 were 0.83% and 0.84%, compared with 0.83% and 0.83% for the candidate. The higher CPU reading in the short sample did not persist in this workload. Two longer runs per build are too few to draw conclusions about battery life.

## December 27 list and connector checks

The Chromium 160 distribution build and GN checks passed with the [production channel](../personal/site_protection_channel.inc) pinned. All 226 offline Python tests, the Node work portal test, 15 native SiteProtection tests and three BrowserSecurity tests passed. These are focused results for the channel change. The full native run above predates it.

A fresh profile left at the default made zero requests to the list host over 372 seconds. Before refreshing the bundled snapshot, in a second disposable profile with Sparkle enabled, switching on list updates in Settings produced one request to `dannykim32.github.io` after 125 seconds. The weekly signature verified. Version 1 contained 5,577 hosts and matched [the published file](https://github.com/dannykim32/dandy-lists/blob/0661601d20b298b5173772a7bf8fb606ec6bea5c/hosts.txt) byte for byte. The browser reused it after restart without downloading it again.

We disabled automatic app checks in the disposable copy’s Sparkle preferences and relaunched. Settings showed that list updates were paused. Re-enabling app checks restored the on state. Turning list updates off in Settings survived another restart and left the verified local list active. None of those launches requested the list.

With no Codex executable on PATH, the connector found the CLI inside ChatGPT.app. Registration and renewal in a disposable home preserved a disabled tool. Tests also cover the original Codex.app path.

## P0

| Check | Evidence and remaining work |
| --- | --- |
| Chromium maintenance | The [shipped build check](SHIPPED_RELEASE_CHECK.md) is live. [The first manual run](https://github.com/dannykim32/dandy-browser/actions/runs/51904823035) reported early rollout. The December 26 release check returned 2 because [160 was in early rollout](https://chromereleases.googleblog.com/2026/12/early-stable-update-for-desktop_0238121502.html). At signed verification the pin matched the newer live rollout. The fully rolled macOS version was still 159.0.8154.113. |
| Safe assistant retries | The candidate binds interrupted reads to the original registration and approval. [Tests](../tests/test_model_bridge_mcp.py) replace the grant under the same profile and switch to another profile. Both tests stopped the read. Page instructions remain untrusted. Test an installed upgrade before claiming compatibility. |
| Local protection | The December 27 [bundled snapshot](SITE_PROTECTION.md) passed verification with 5,579 exact hosts. It is newer than the first signed download, so the browser keeps the bundled data until a fresher list arrives. The watch checks both the source snapshot and the snapshot offered to users. Beta 16 has no separate list feed. Beta 17 adds opt-in signed list updates. Neither has production Google Safe Browsing credentials. |
| Recovery | Passed locally, including independent and mirrored windows, Space isolation, import persistence and recovery after a crash. |
| Signed upgrade | The signed package, Finder launch and [public update checks](#public-update-verification) passed with the relaunch limitation above. A queued older update and an opted-out profile are separate cases. |

## P1

| Check | Evidence and remaining work |
| --- | --- |
| Useful reports | The candidate asks before opening GitHub, displays the build, and attaches no logs. The issue chooser has a private security link. Verify the chooser from the installed build. |
| Extension compatibility | Popup focus and four window transfers with unsaved edits passed in disposable profiles. [Beta 16's LastPass result](RELEASE_STATUS.md#release-checks) concerns the login-field menu. The intermittent unrelated autofill report and broader vault coverage remain open. |
| Independent list delivery | The [personal Mac job](WEEKLY_MAC.md) published the first signed list. The first calendar-triggered run, cold-start verification and signed upgrade check remain open. The installer now requests an immediate launch if the initial check is pending. This change has mock coverage only. |
| Assistant setup | Confirm reconnect after upgrade and with an intentionally disabled tool. The local Python runtime is still a prerequisite. [Setup and permission limits](MODEL_CLIENT_SETUP.md) |
| Performance | Repeat the [matched trials](../experiments/compare-resources.py) on the signed build. Check sustained idle CPU, memory and time to a usable window on real workloads before making performance claims. |

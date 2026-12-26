# Beta 17 launch checks

[Beta 16](RELEASE_STATUS.md) is the public download. This page tracks the candidate. P0 items gate a release. P1 items need evidence or a clear limitation before a wider announcement.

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

All 50 tabs and the first-party test state survived both relaunches on 160. The same check passed when signed Beta 16 created the profile and the local candidate handled both relaunches. This checks profile migration only. Installation through the signed update channel still needs testing.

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

## P0

| Check | Evidence and remaining work |
| --- | --- |
| Chromium maintenance | The [shipped build check](SHIPPED_RELEASE_CHECK.md) is live. [The first manual run](https://github.com/dannykim32/dandy-browser/actions/runs/51904823035) reported early rollout. The December 26 release check returned 2 because [160 was in early rollout](https://chromereleases.googleblog.com/2026/12/early-stable-update-for-desktop_0238121502.html). Recheck Apple Silicon Stable and the release notes before signing. |
| Safe assistant retries | The candidate binds interrupted reads to the original registration and approval. [Tests](../tests/test_model_bridge_mcp.py) replace the grant under the same profile and switch to another profile. Both tests stopped the read. Page instructions remain untrusted. Test an installed upgrade before claiming compatibility. |
| Local protection | The December 24 [bundled snapshot](SITE_PROTECTION.md) passed verification with 5,602 exact hosts. Refresh and review before signing. The watch checks both the source snapshot and the snapshot offered to users. The shipping app has no separate list feed and no production Google Safe Browsing configuration. |
| Recovery | Passed locally, including independent and mirrored windows, Space isolation, import persistence and recovery after a crash. |
| Signed upgrade | Verify a quarantined installation, launch, app signatures and the signed Beta 16 → 17 upgrade. Check a queued older update and an opted-out profile. Neither a local compile nor a mock updater proves the signed upgrade path. |

## P1

| Check | Evidence and remaining work |
| --- | --- |
| Useful reports | The candidate asks before opening GitHub, displays the build, and attaches no logs. The issue chooser has a private security link. Verify the chooser from the installed build. |
| Extension compatibility | Popup focus and four window transfers with unsaved edits passed in disposable profiles. [Beta 16's LastPass result](RELEASE_STATUS.md#release-checks) concerns the login-field menu. The intermittent unrelated autofill report and broader vault coverage remain open. |
| Independent list delivery | The [personal Mac procedure](PUBLISHING_LISTS.md#set-up-on-the-personal-signing-mac) keeps the recovery key offline. Production keys, the separate Pages site, opt-in activation, cold-start and signed upgrade verification remain open. No production channel is pinned. |
| Assistant setup | Confirm reconnect after upgrade and with an intentionally disabled tool. The local Python runtime is still a prerequisite. [Setup and permission limits](MODEL_CLIENT_SETUP.md) |
| Performance | Repeat the [matched trials](../experiments/compare-resources.py) on the signed build. Check sustained idle CPU, memory and time to a usable window on real workloads before making performance claims. |

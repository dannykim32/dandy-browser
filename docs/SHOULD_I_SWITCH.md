# Should I switch to Dandy?

Start with one thing you wish your current browser did better. You can use this page yourself or give it to an assistant with access to the public repository. Neither requires installing Dandy or granting access to your browsing.

## Ask your model

Copy this into a chat. Replace the example with your own priorities. You can describe the kind of work you do without sharing private URLs, account details or browsing history.

```text
I used Arc on an Apple Silicon Mac. I want my folders back, two windows
on one project, and separate work and personal sign-ins. I also use
Chrome on my phone. Would you switch, try Dandy alongside Chrome, or pass?

Review https://github.com/dannykim32/dandy-browser and its evaluation guide
https://github.com/dannykim32/dandy-browser/blob/codex/dandy-beta-1/docs/SHOULD_I_SWITCH.md
Check the most important claims against the source and tests. Compare
with my current setup using primary sources for both browsers.
Give me the strongest reason to try it, the biggest dealbreaker, and
one five-minute test that could change your mind.
Cite your evidence. Tell me what you couldn't verify.
```

If your assistant can’t open GitHub, share the public files below for the question you care about. A coding assistant can also read a local checkout. No commands, credentials or browser permissions are needed for a source review.

## What matters to you?

**I spent years organizing Arc.** If your Mac still has a readable local Arc sidebar, preview one profile. Look for your Space names, pins, Favorites and nested folders. Unpinned tabs become links.

Dandy can't recover an Arc account from the cloud. Archives, Boosts, Easels, split layouts and unsaved forms stay behind. [What transfers](BROWSER_IMPORT.md#where-things-go) · [Import limits](BROWSER_IMPORT.md#privacy-and-limits)

Dandy creates one new profile per imported Arc profile. Spaces that shared a profile still share it. Your cookies and passwords stay behind. Check how your Spaces are grouped before you sign in again.

**I use two monitors.** Press **⌘N** to share a Space’s sidebar across two windows. Read a spec in one and write in the other. An eligible page can appear twice with separate scroll positions. Dandy preserves the view as a separate tab when it detects unsaved edits. Option-click the page in the other sidebar before editing to keep a separate tab.

**I switch between accounts.** Two Spaces can share one login. Use different profiles to isolate cookies, site storage and extensions. If you need to pick up the same tabs on your phone, Dandy lacks cross-device sync. [Window behavior](BETA_13.md#two-windows-in-one-space) · [Account boundaries](ARCHITECTURE.md#space-windows-and-account-contexts)

**I review code.** The live GitHub folder separates your PRs from review requests. The saved Arc list is a snapshot. Results in the live folder depend on GitHub search and organization sign-in. [How to tell the two lists apart](BROWSER_IMPORT.md#github-pull-requests)

**I want my assistant to browse while I work.** Dandy supports pairing with Codex and Claude Code. The client supplies the model. The assistant can use a paired, open Space in the background. Its access can include signed-in data and form submissions.

Your provider can receive what the assistant reads. A grant lasts seven days unless revoked sooner. A finished reply alone doesn't guarantee tab cleanup. [Permissions and examples](MODEL_CLIENT_SETUP.md#background-tabs-after-beta-13) · [Beta 14 checks](RELEASE_STATUS.md#release-checks)

## Check the implementation

For the code that shipped in [Beta 19](https://github.com/dannykim32/dandy-browser/tree/v0.1.0-beta.19), select that tag. The default branch can move ahead. Test code documents intended behavior. [Release results](RELEASE_STATUS.md) describe what was run.

| Question | Source to inspect | Test or measurement |
| --- | --- | --- |
| Which Arc data gets copied? | [ReadArc](../personal/browser_import.cc) and [import into a new profile](../personal/browser_import_commit.cc) | [ArcStructureAndProfileSeparation and ImportedSpacesPersist](../personal/tests/browser_import_browsertest.cc) |
| Do Work and Personal share cookies? | [Space and profile selection](../personal/workspace.cc) | [StorageAndExtensionProfileOwnership](../personal/tests/workspace_browsertest.cc) checks cookies, local storage and extensions for both separate and shared profiles. |
| When does a tab move or get a second view? | [SelectMirrorTab](../personal/workspace.cc) | [MirrorCopiesOnlyWhileBothViewsAreSelected](../personal/tests/command_bar_browsertest.cc) |
| Does tab search send a web query? | [Find tabs mode](../personal/command_bar.cc) | [LocalFinderNeverSearchesTheWeb](../personal/tests/command_bar_browsertest.cc) |
| Which GitHub reviews appear? | [GitHub provider](../personal/github_folder.cc) | [Grouping, sorting and refresh tests](../personal/tests/github_folder_browsertest.cc) |
| Which Space and tabs can an assistant use? | [Pairing and task tabs](../personal/model_pairing.cc) and [MCP adapter](../scripts/model_bridge_mcp.py) | [PairedAssistantWorksInParkedSpace and AssistantTabCleanup](../personal/tests/model_bridge_browsertest.cc) |
| What protection ships? | [Profile defaults](../patches/0057-private-profile-defaults.patch) and [offline checks](../personal/site_protection.cc) | [Site protection tests](../tests/test_site_protection.py) and [privacy results](../experiments/results/beta-12-privacy.json) |

## What the comparisons establish

- **Privacy.** Dandy, Firefox and Brave kept the original cookie out of a cross-site frame and suppressed a click report that Chrome sent. Brave also stopped two tracker connections Dandy attempted. [Methods and versions](BETA_13.md#what-reached-the-other-site)
- **Performance.** At 20 local tabs Dandy’s CPU use was close to Chrome’s. Chrome opened tabs faster. Brave had the smallest memory footprint. These were headless tests. [Three-run medians](BETA_12.md#opening-and-keeping-20-tabs)
- **Assistant efficiency.** In the final Beta 12 comparison Dandy exchanged 81% fewer browser request and reply tokens than agent-browser on Chrome. Both scored 12/12. Across repeated builds, total session tokens and speed varied. [All stages](BETA_12.md#what-changed-during-testing) · [Trial data](../experiments/results/beta-12.json)

These earlier comparisons don't establish a Beta 19 speed, privacy or cost advantage across the web. Check [current limits](RELEASE_STATUS.md#before-using-dandy) and the [Chromium patch review process](../SECURITY.md#chromium-patch-review). There is no guaranteed patch turnaround.

## A five-minute trial

Leave your default browser unchanged. Use public pages. Google site checks are optional in Beta 19. Live download verdicts are unavailable. Keep sensitive tasks in your usual browser.

1. On an Apple Silicon Mac running macOS 13 or newer, [install the beta](PUBLIC_RELEASE.md) and choose **Start fresh**. Open two pages in one Space.
2. Press **⇧⌘A** and search for the other page. Press **⌥Return** to read both side by side.
3. Return to separate tabs. Press **⌘N**, choose a different page in each window and reorder a tab. Do both sidebars update while each window keeps its own selection?
4. If you still have Arc data, open **Space options (…) → Import from Chrome or Arc…**. Preview one profile. Cancel before importing. Would you have to rebuild anything you rely on?

Keep using your current browser for any workflow that fails this trial. [Back to Dandy](../README.md)

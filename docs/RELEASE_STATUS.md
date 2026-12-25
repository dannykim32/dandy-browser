# Dandy Browser release status

## Beta 14 candidate

This source targets Apple Silicon build `8154.113.14`. Check [GitHub Releases](https://github.com/dannykim32/dandy-browser/releases) for the latest signed download. The source can be ahead of the published app.

- **Browse.** ⌘T suggests history and bookmarks. ⇧⌘A finds open tabs. ⌘L selects the current address on one line. Choose **Commands** or type `>` to find actions.
- **Connect an assistant.** Start from the welcome screen, New Tab or `>model`. Review permissions and try a sample prompt in Codex or Claude Code. Viewing the guide grants no access.

## What changed for assistants

- **Stay in your Space.** [Browse in assistant tabs](MODEL_CLIENT_SETUP.md#background-tabs-after-beta-13) lets a paired assistant work in another already open regular Space. The assistant keeps its original window if you focus a second view. Current-page and settings access still require the paired Space to be selected.
- **Fewer leftover tabs.** The connector asks the assistant to call `finish_task` after success or failure. Dandy also checks on disconnect. It preserves tabs you claim, edit or explicitly ask to keep. A chat reply alone does not signal completion.
- **Clearer errors.** Some services isolate direct API responses. Dandy explains when the assistant should use the regular website instead. In a signed-in Grafana check, Explore returned the expected constant while a different Space stayed selected. Both isolated query routes were refused, and the test tabs were cleaned up. This check used no production metrics.

## Before using Dandy

- **Protection.** Production Safe Browsing is unconfigured. Do not rely on Dandy for malicious site or download warnings. Chromium may report missing Google API keys. Use your usual browser for sensitive tasks. [Protection and data flows](PRIVACY_AND_DATA.md)
- **Media and extensions.** H.264, AAC and Widevine are outside this build. Extension popups, native helpers, single sign-on and assistive technology can vary. The new controls are in English.
- **Migration.** There is no browser sync. [Chrome and Arc imports](BROWSER_IMPORT.md) create a new profile each time. Passwords and signed-in sessions stay behind.
- **GitHub.** The live folder depends on GitHub search, account permissions and organization sign-in. Results can be partial. Review wait measures time since Dandy first saw a request.
- **Assistants.** A local connection can return signed-in page content to your model host. [Review permissions](MODEL_CLIENT_SETUP.md) before connecting. [Website comparisons](WEBSITE_AGENT_BENCHMARK.md) describe specific test runs, not a guarantee on every site.

## Release checks

The candidate must pass the [local checks](../README.md) and desktop tests before signing. Distribution also requires Developer ID signing, notarization, a Finder install and launch check, and update verification. See the [Beta 10 comparison](BETA_10.md) for earlier measurements.

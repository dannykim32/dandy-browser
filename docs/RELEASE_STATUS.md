# Dandy Browser release status

## Beta 11 candidate

This source targets Apple Silicon build `8154.113.11`. Check [GitHub Releases](https://github.com/dannykim32/dandy-browser/releases) for the latest signed download. The source can be ahead of the published app.

- **Browse.** ⌘T starts with recent tabs. ⌘L selects the current address on one line. Choose **Commands** or type `>` to find actions.
- **Connect an assistant.** Start from the welcome screen, New Tab or `>model`. Review permissions and try a sample prompt in Codex or Claude Code. Viewing the guide grants no access.

## Before using Dandy

- **Protection.** Production Safe Browsing is unconfigured. Do not rely on Dandy for malicious site or download warnings. Chromium may report missing Google API keys. Use your usual browser for sensitive tasks. [Protection and data flows](PRIVACY_AND_DATA.md)
- **Media and extensions.** H.264, AAC and Widevine are outside this build. Extension popups, native helpers, single sign-on and assistive technology can vary. The new controls are in English.
- **Migration.** There is no browser sync. [Chrome and Arc imports](BROWSER_IMPORT.md) create a new profile each time. Passwords and signed-in sessions stay behind.
- **GitHub.** The live folder depends on GitHub search, account permissions and organization sign-in. Results can be partial. Review wait measures time since Dandy first saw a request.
- **Assistants.** A local connection can return signed-in page content to your model host. [Review permissions](MODEL_CLIENT_SETUP.md) before connecting. [Website comparisons](WEBSITE_AGENT_BENCHMARK.md) describe specific test runs, not a guarantee on every site.

## Release checks

The candidate must pass the [local checks](../README.md) and desktop tests before signing. Distribution also requires Developer ID signing, notarization, a Finder install and launch check, and update verification. See the [Beta 10 comparison](BETA_10.md) for earlier measurements.

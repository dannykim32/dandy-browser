<img src="personal/branding/dandy-128.png" width="76" alt="">

# Dandy Browser

Dandy is a Chromium browser for Apple Silicon Macs. It gives each project a space in the sidebar and lets Codex or Claude Code browse in a tab of its own. You can keep reading while your assistant looks something up using the sign-in for that space.

[**Download for Mac · Apple Silicon**](https://github.com/dannykim32/dandy-browser/releases) · [Installation guide](docs/PUBLIC_RELEASE.md) · [Known limits](docs/RELEASE_STATUS.md)

Look for a DMG under **Assets**. Until one appears, only the source is available. Beta 2 and earlier require manual updates. Update-enabled builds offer **Restart to update** in the sidebar. This experimental browser has no production Safe Browsing configuration. Use it as a second browser for testing.

## A window for work and personal browsing

- **Return to your tabs.** Starting in Beta 9, **⌘N** brings the main window forward. **⌘T** opens another page. **⌘⇧N** opens or reuses the private window for the current profile. Use **New space** to add a Space.
- **Choose which accounts a space uses.** Give Work and Personal separate Chromium profiles to keep their cookies and extensions apart. Give Research the Work profile to share your work logins while keeping a separate set of tabs.
- **Keep the pages you come back to.** Pin a page or put it in a folder above your temporary tabs. Closing a pinned page leaves its saved entry in place. Drag two eligible tabs together to read them side by side.
- **Find your next review.** The Pull Requests folder uses your GitHub sign-in. **Your PRs** opens first. Expand **Review requested** when you’re ready. Click the sliders to group by repository or include assigned PRs. You can also preview a link from another app and choose which space opens it.

Starting in Beta 2, Dandy offers **From Arc**, **From Chrome** and **Start fresh** on first launch. If you already use Dandy, choose **Space options → Import from Chrome or Arc** to preview a local profile before adding it. [See what transfers](docs/BROWSER_IMPORT.md).

## Try browsing from a chat

1. Open Dandy and select a space. Press **⌘,** to open **Settings**, then choose **Model access**.
2. Under **Page actions**, select **Browse in assistant tabs**. Click **Connect** beside your locally installed **Codex** or **Claude Code**. To change the mode later, choose a new setting and click **Update access** beside that assistant.
3. Start a new chat and ask: **“Open the Python tutorial at https://docs.python.org/3/tutorial/ and tell me which chapter covers errors and exceptions.”** Leave Dandy running with that space selected. You can keep using your current tab.

The browser includes a local Model Context Protocol (MCP) server. It exposes headings, table rows and accessible controls so the assistant can find a button by name, enter a search term or read a result. Assistant tabs use the paired profile’s sign-ins. For a question about the page you already have open, you can grant read-only access instead. Access expires after seven days and can be revoked immediately in Settings. [Setup and permissions](docs/MODEL_CLIENT_SETUP.md) · [Results and misses across 20 websites](docs/WEBSITE_AGENT_BENCHMARK.md) · [Signed-in agent comparison](docs/SIGNED_IN_COMPARISON.md)

## Build and contribute

This repository contains Dandy’s sidebar, workspace model and assistant integration in [personal/](personal/). The [patch series](patches/) connects them to a [pinned Chromium revision](chromium.lock.json). Chromium continues to own rendering, profiles, extensions and credential storage. [Architecture](docs/ARCHITECTURE.md) · [macOS build guide](docs/BUILD.md)

To run the offline tests from the repository root with Python 3.11 or newer:

```sh
python3 -m unittest discover -s tests -v
```

[Contributing](CONTRIBUTING.md) · [Privacy and data](docs/PRIVACY_AND_DATA.md) · [Report a security issue](SECURITY.md)

## License

The whole local browser is open source, including spaces, the GitHub PR folder, and the Codex and Claude Code tools. Local features work without a Dandy account. Dandy’s original code is licensed under the [Mozilla Public License 2.0](LICENSE). If you distribute a build with changes to MPL-covered files, make the covered source available to its recipients. Chromium and third-party components retain their respective licenses. [Source and third-party notices](NOTICE.md)

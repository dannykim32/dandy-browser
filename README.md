# Dandy Browser

Dandy is a Chromium browser for Apple Silicon Macs. It gives each project a space in the sidebar and lets Codex or Claude Code browse in a tab of its own. You can keep reading while your assistant looks something up using the sign-in for that space.

**Private beta.** The Apple Silicon build is signed and notarized. A fresh Finder install on a second Mac is pending. Updates are manual, and the beta has no production Safe Browsing service configured.

## A window for work and personal browsing

- **Choose which accounts a space uses.** Give Work and Personal separate Chromium profiles to keep their cookies and extensions apart. Give Research the Work profile to share your work logins while keeping a separate set of tabs.
- **Keep the pages you come back to.** Pin a page or put it in a folder above your temporary tabs. Closing a pinned page leaves its saved entry in place. Drag two eligible tabs together to read them side by side.
- **Find your next review.** The Pull Requests folder picks up PRs assigned to you or awaiting your review through your GitHub website sign-in. You can also preview a link from another app and choose which space opens it.

## Try browsing from a chat

1. Open Dandy and select a space. Press **⌘,** to open **Settings**, then choose **Model access**.
2. Under **Page actions**, select **Browse in assistant tabs**. Click **Connect** beside your locally installed **Codex** or **Claude Code**.
3. Start a new chat and ask **“Open the Python tutorial at https://docs.python.org/3/tutorial/ and tell me which chapter covers errors and exceptions.”** Leave Dandy running with that space selected. You can keep using your current tab.

The browser includes a local Model Context Protocol (MCP) server. It exposes headings, table rows and accessible controls so the assistant can find a button by name, enter a search term or read a result. Assistant tabs use the paired profile’s sign-ins. For a question about the page you already have open, you can grant read-only access instead. Access expires after seven days and can be revoked immediately in Settings.

## Source and license

This repository is being set up. Dandy keeps its sidebar, workspace model and assistant integration in an overlay on pinned Chromium source. The full source snapshot and build guide will accompany the beta.

Dandy’s original code uses the [BSD 3-Clause license](LICENSE), which permits commercial use and redistribution. Chromium and bundled third-party components retain their own licenses. [Third-party notices](NOTICE.md)

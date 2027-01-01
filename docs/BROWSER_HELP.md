# Dandy help

## How do I get started?

Type an address to start browsing. No browser account, import or assistant is required. Choose “Take the tour” on New Tab or press ⌘T, type `>tour` and press Return. The tour shows how to pin a page, find a tab and change a Space color. Opening it changes no settings.

## How do I reopen What’s new?

Press ⌘T, type `>whats new` and press Return. You can also find What’s new and the tour under Settings → Appearance.

## How do I turn occasional tips on or off?

Choose Customize Dandy on New Tab or press ⌘T and enter `>tips`. In Settings → Appearance, turn Show occasional tips on or off. It starts off. When enabled, What’s new appears in the sidebar for new release highlights. Open it or click × to dismiss those highlights across all Spaces on this Mac. Security warnings and update notices stay available either way.

## How do I keep the phishing list current?

In Settings → Privacy and resources, check the list’s age. Turn on “Update the phishing list automatically” to get signed updates between releases. Turning off automatic app updates pauses list downloads. Google Safe Browsing is a separate choice.

## Does Dandy have Google Safe Browsing?

Google Safe Browsing site checks are off by default. In Settings → Privacy and resources → Google Safe Browsing site checks, read the notice, enable the switch and restart Dandy. Look for “Lists loaded”. This choice covers all profiles, including Incognito, and respects each profile’s Safe Browsing setting. Turning it off stops new relay requests immediately.

## What does Google Safe Browsing send?

Dandy downloads threat lists. For a possible match, Dandy sends short hash prefixes through its Cloudflare relay for confirmation by Google. A prefix can reveal a site. The relay sees IP addresses and timing. These checks exclude full addresses, cookies, credentials, form contents and files. A failed lookup can leave a page unchecked.

## Does Dandy scan downloads?

Dandy has no live download verdicts. Google Safe Browsing site checks can warn about a destination, but they do not establish that a downloaded file is safe.

## Local phishing protection

Dandy checks exact hostnames against a separate local phishing list. Check its age in Settings → Privacy and resources. Automatic signed list updates are optional and off by default. Turning off automatic app updates also pauses these list updates.

## Check for updates

Open Settings → About Dandy → Check for updates to check for a new browser version. You can also choose Check for updates from Space options (…).

## Report a problem

Choose Settings → About Dandy → Report a problem on GitHub. Review the report before posting publicly. Omit private URLs, sign-ins, page content and screenshots with personal details.

## Find a tab or search open tabs

Press ⇧⌘A to find a tab or search open tabs and pins in this Space by title, site or folder. Select a result and press Return to switch to it or ⌥Return for a split view.

## Where are my downloads?

Press ⇧⌘J or choose Downloads at the bottom right of the sidebar. The shortcut works with the sidebar hidden.

## Search or edit the address

Press ⌘T for an empty search field or ⌘L to copy or edit the current address. Type > for commands. History and bookmark matches come from this profile. Online search suggestions are optional under Settings → Privacy and resources.

## Open a new window

Press ⌘N to open a second window in the same Space. Both share tabs, pins and folders. Each window selects its own page. Two views of one page have separate forms and scroll positions. Switching away can lose an unsaved draft. With two main windows open, ⌘N reveals an existing one.

## Blank window or quick lookup

Press ⌃⌘N for independent tabs with the same sign-ins, ⌥⌘N for a quick lookup or ⇧⌘N for Incognito. Press ⌘O in a quick lookup to open the result in a Space.

## Duplicate or move a tab

Right-click a tab and choose Duplicate to keep an independent copy, or Move to for a Space or folder. Press ⌘D to pin a page. Closing a pinned tab keeps its link.

## Space color and icon

Open Settings → Appearance → Space color or Space icon. Press ⌘S to show or hide the sidebar. Press Control and a number from 1 to 9 to switch Spaces by position.

## Split tabs

Press ⇧⌘A, find the tab to show beside this page and press ⌥Return to split the view. You can also drag one tab onto the middle of another in the sidebar.

## Why are GitHub pull requests missing?

“PR list may be incomplete” means Dandy is showing saved results while it retries GitHub. Hover over the message for details. If you see “Sign in for work PRs”, complete your organization’s sign-in and refresh the folder. Check the date filter in Pull request settings if older PRs are missing.

## Find settings

Press ⌘, to open Settings and search by name. The home page links to appearance, model access, privacy and resources, imports and About Dandy.

## Separate sign-ins

Spaces sharing a profile share sign-ins. Use separate profiles for separate accounts. Choose New space in Space options (…) to review the profile choice.

## Connect Codex or Claude Code

Open Settings → Model access in the Space you want to share. Choose Page actions, click Connect beside your assistant and start a new chat. Browse in assistant tabs lets the assistant work in that Space in the background. Review access here and choose Revoke to end it early.

## Can an assistant browse Incognito?

Dandy’s model connection works in a regular profile. It cannot use Incognito tabs. Current-page access needs the paired Space selected. Assistant tabs can stay in the background while that Space remains open.

## Python for model access

The connector needs Python 3.9 or newer and a local assistant app or CLI. If Python is missing, open Settings → Model access → Setup requirements for this Mac. Follow the Python download link, install it, reopen Dandy and retry Connect. Everyday browsing works without Python.

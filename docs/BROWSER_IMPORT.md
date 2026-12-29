# Bring your setup to Dandy on macOS

Moving from Safari or Firefox? [Bring your bookmarks](#bookmarks-from-safari-or-firefox).

## Move from Chrome or Arc on macOS

The development build adds **Settings → Profile and Spaces → Import from Chrome or Arc**. You can open Settings with **⌘,**.

The importer is available starting in Beta 2. Several releases share a Chromium version. Check the Dandy release tag when downloading.

1. Quit Chrome or Arc with **⌘Q** while the tabs you want are still open. Closing windows first can remove them from the saved session.
2. On a fresh install, click **From Arc** or **From Chrome** under **Welcome to Dandy** in the sidebar. To skip setup, click **Start fresh**. On an upgrade or anytime later, open **Space options (…) → Import from Chrome or Arc…** and choose the browser. You can also press **⌘T**, type **>Import from Chrome or Arc** and press Return.
3. Choose one local profile. For Arc, look for the Space names beside the profile. Check **Include recent history** only if you want that browsing history copied.
4. Click **Preview**. Check the Space names, counts and warnings. Cancel here to make no changes. If a source was busy, quit it and preview again.
5. Click **Import**, then **Open first Space**. Find the other Spaces in the sidebar. Repeat for each separate profile you want to bring over.

**If Beta 2 stays on Personal after “Your Spaces are ready”**, click the imported Space at the bottom of the sidebar. Only five shortcuts fit there. Right-click **+** to see the full list. Check that list before importing again, since each import creates a separate profile.

After importing, quit Dandy with **⌘Q**, reopen the same app and check the imported Spaces before retiring the source browser.

Each import creates a new Chromium profile, even on a repeat import. Dandy never merges the import into an existing Work or Personal profile. Arc Spaces that shared a profile still share sign-ins with each other after you sign in again. Importing a different profile keeps its accounts separate.

## Where things go

| Source | Destination |
| --- | --- |
| Chrome profile | One Space. Pins stay pinned. Other tabs become saved links under **Open tabs**, grouped by window and tab group where available. |
| Arc local sidebar | Spaces in stored order for that profile. Includes nested and empty folders, collapsed state when available, aliases, pins and a copy of profile Favorites in each Space. Unpinned tabs become saved links under **Open tabs**. Dandy approximates recognized colors. |
| Local and account bookmarks | A folder named for the import in the new profile’s bookmark manager. Account bookmarks have their own subfolder. |
| Compatible preferences | Home page and home button, bookmark bar visibility, font sizes, language lists, spellcheck, keyboard link navigation and Do Not Track, when present and allowed by the destination. |
| Startup pages and Chrome Web Store extensions | Saved links under **Startup pages** and **Reinstall extensions** in the first Space. Open store links to review permissions and install each extension yourself. |
| Site icons | Dandy looks up saved links and bookmarks in the selected profile’s local Favicons database, even when history is off. A missing or busy database does not block import. |
| Optional history | Up to 25,000 visible URLs from the last 90 days, with titles, counts and the most recent visit per URL. This does not recreate every visit. |

For existing imports, there’s no need to import again. In a Space, choose **… → Fetch missing icons from sites** to check visible saved links as their folders open. Dandy asks eligible HTTPS sites for `/favicon.ico` directly, without cookies, page paths, queries or redirects. A site can see your IP address. This option starts off. **Stop fetching icons from sites** cancels pending requests and keeps cached icons. Sites without a usable icon stay blank.

Dandy imports up to 512 icons (8 MiB total) from the first 4,096 distinct eligible URLs, prioritizing the sidebar. Imported and downloaded icons use Chromium’s profile-local favicon cache and can expire. A live page can replace the cached icon.

Open tabs are saved without loading their sites. Dandy does not resume back/forward history, unsaved forms, active tabs or split layouts. Favorites can diverge after import. Arc archives, Easels, Boosts, live providers, custom icons, exact themes, keyboard mappings and custom search engines stay behind.

## GitHub pull requests

Arc stores the last set of results alongside the live folder definition. The import review offers **Use live GitHub PRs in those Spaces** only when it finds Arc’s GitHub provider marker. This is off by default. If you enable it, sign in to GitHub in the new profile. Dandy checks GitHub for open pull requests you authored, were assigned, or were asked to review. It does not import Arc’s login or hidden-item list.

The original links remain available in **Saved PRs from Arc**, collapsed by default. Custom folder names get a saved-copy suffix. A merged PR may still appear if you expand that saved copy. Only the live list reflects current status.

For imports from Beta 2 or 3, right-click a folder containing only saved GitHub PR links and choose **Use live GitHub PRs and keep saved links**. The original folder collapses. **Pull Requests** becomes **Saved pull requests** and custom titles stay intact. This command is available when the Space has no live folder. Mixed folders are left alone. You can also add the live folder directly from Space options.

## Privacy and limits

Dandy reads the selected local files on this Mac. It does not sign into the source browser, copy its profile directory, or transfer cookies, site storage, permissions, autofill, payments, extension code or extension data. Sign in again where needed. Use your password manager separately. If you use Password Manager’s CSV import, treat the CSV as plaintext and remove it securely afterward.

The picker looks for standard Default and numbered profiles in the stable Chrome and Arc locations under macOS Application Support. Arc requires a readable local sidebar with a recognized profile mapping. Chrome uses only the newest session snapshot. If that snapshot is encrypted or incomplete, Dandy can still recover pins stored separately. It never falls back to a stale session. A profile with only encrypted bookmark stores requires a separate HTML export and import. Only HTTP and HTTPS links without embedded usernames or passwords transfer. URLs and titles can still contain sensitive information.

The importer bounds individual JSON and session files at 32 MiB. The preview reports skipped entries it encounters, not a count of every unsupported feature. Only confirm if the preview matches your expectations. Keep the original browser until you verify the result. The importer does not offer a one-click rollback.

## Bookmarks from Safari or Firefox

You can bring over bookmarks and their folders. They appear in the bookmark manager for the current profile. This route leaves your Spaces, pins, saved passwords and sign-ins alone.

1. Export **bookmarks only**. In [Safari](https://support.apple.com/guide/safari/ibrwebf10132/mac), choose **File → Export Browsing Data to File** if available. If you get a ZIP, extract it and look for the bookmarks HTML file. In Firefox, use **Export Bookmarks to HTML** in the Library.
2. In Dandy, select the Space whose profile should receive the bookmarks. Press **⌘L**, enter `chrome://bookmarks/` and press Return.
3. Open **Organize** (the three dots in the bookmark manager), choose **Import bookmarks** and select the HTML file. Keep any other exported data private.
4. Check a folder and a few links before moving on. To keep a page in the sidebar, open it and press **⌘D**.

We verified that a sample HTML file with two links in a folder survived a restart. We haven’t checked every Safari or Firefox export format.

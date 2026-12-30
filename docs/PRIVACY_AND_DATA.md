# Browser data in this experimental build

This describes the project-owned features in the source snapshot. It is not a claim that Chromium, visited websites, Google services or installed extensions make no network requests. Check the exact configuration and release notes of any future signed build before relying on it.

## Beta 13 address and assistant controls

Regular address suggestions use the current profile’s history and bookmarks, including visits from other Spaces sharing that profile. Separate profiles isolate them. Remote suggestions are off by default. Enabling them lets the default provider receive text while you type. The tab finder and command list stay local.

The installed assistant can search bundled help and Settings names offline. Reading actual values and editing the paired Space require a separate per-assistant choice in Model access. The assistant’s provider receives tool results through your chat. A local grant keeps up to ten outstanding edits with a timestamp, setting, old value, new value and undo identifier. Revoke the connection to clear its history. See [settings access levels](MODEL_CLIENT_SETUP.md#dandy-help-and-settings-in-beta-13).

## Downloads

To find a downloaded file, click the **Downloads** arrow in the bottom-right corner of the sidebar, press **⇧⌘J**, or type `>downloads` in the command bar. You can search by filename and show the file in Finder. Download history belongs to the current profile. Spaces that use the same profile share that history. Removing an entry from the history leaves the file on disk.

## Privacy and resources

Open **Settings → Privacy and resources**. The panel reads Chromium preferences. Opening it leaves them alone. Third-party cookie blocking, search suggestions and preloading apply to this profile, including other Spaces sharing it. Memory Saver applies across profiles in this installation. Managed settings still follow browser policy.

From the [Beta 12 development build](BETA_12.md), profiles block third-party cookies and disable search suggestions, page preloading and hyperlink audit pings by default. Explicit choices and managed policies take precedence. Upgrades inherit the new defaults for preferences without stored choices. Beta 11 has the previous defaults.

If an embedded sign-in breaks, first try a site exception under **Third-party cookies**. Re-enable **Suggest searches as you type** for remote suggestions or **Preload pages** for speculative loading. Local history and bookmarks remain available without remote suggestions. There is no Dandy toggle for hyperlink audit pings. A page can still use JavaScript, tracking pixels or other requests. Dandy does not send a Global Privacy Control signal by default. IP addresses, accounts and fingerprinting can still identify visitors.

**Memory Saver** can unload inactive tabs that must reload when revisited. In assistant tabs, one-off text lookups can also release a new, untouched tab when the connector requests it. Normal browsing and other agent tabs stay open. A closed lookup can still appear in browsing history. See [one-off lookups](MODEL_CLIENT_SETUP.md#one-off-lookups).

## More controls in Settings

Press **⌘,** or use **⌘T** and `>settings`. Opening a page leaves your preferences unchanged.

- **Third-party cookies** controls cross-site cookies. Blocking them can prevent an embedded service from recognizing you across sites. It can also affect embedded sign-ins. Add a site exception if needed. Blocking cookies alone does not prevent fingerprinting or first-party tracking.
- **Privacy and security** manages permissions and browsing data.
- **Performance** controls Memory Saver and page preloading. Preloading can contact sites before you visit them.

## Spaces and saved pages

The browser stores space names, colors, icons and their profile mapping in Chromium's local browser state. Folder structure, saved URLs and page titles live in the owning profile's preferences. Chromium continues to own website cookies, passwords, history and extension storage. Spaces with separate profiles have separate website sign-ins; spaces you deliberately configure to share a profile also share those sign-ins. Removing a space from the interface is not a verified secure erase of its data on disk.

## Saved site icons

By default Dandy looks in the current profile’s favicon cache. During a Chrome or Arc import it also looks up icons for the selected saved URLs and bookmarks in the source profile, even if you skip history. Import itself makes no icon requests.

**Space options → Fetch missing icons from sites** lets Dandy request `/favicon.ico` from eligible HTTPS sites as saved entries appear. The site sees your IP address and the request time. Dandy sends no cookies, saved paths, queries or referrers, follows no redirects and uses no third-party icon service. The setting starts off in each Space. Choose **Stop fetching icons from sites** to cancel pending requests. Icons remain in Chromium’s favicon cache, shared by Spaces using that profile.

## Smart tab names

The optional [smart tab names](SMART_TAB_NAMES.md) setting is saved per Space. On eligible active web pages Dandy checks the title, address and main heading locally. Suggestions can reveal heading text in the sidebar when screen sharing. They stay in memory with the document and do not overwrite saved titles. This feature makes no network calls, skips private browsing and works without a model connection.

## Optional site breach notices (development build)

**Space options → Site breach notices…** starts off. Turning it on applies to the regular profile, including its other Spaces. The sidebar shows a small **Site security notice** button only on a match. Open it to see the domain. A visit alone cannot tell Dandy if you have an account or if your data was exposed.

When you enable it, at profile startup and daily while running, Dandy downloads the same [public catalog from Have I Been Pwned](https://haveibeenpwned.com/API/v3#AllBreaches) for everyone. The service sees your IP address, timing and a Dandy identifier. The request omits cookies, referrers and all browsing data. Only the explicit **View public reports** button opens the [public catalog](https://haveibeenpwned.com/PwnedWebsites) as a normal web page. It does not include the matched site in the link. Report data is filtered from [Have I Been Pwned](https://haveibeenpwned.com/) under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).

The check compares verified reports added in the last 14 days with domains visited locally in the last 90 days, excluding Incognito, imported history and 404s. It skips sensitive reports, spam lists, malware collections, unverified reports and ambiguous domains. It does not inspect forms, page text, accounts or passwords. Reports can be incomplete or delayed. No notice is no guarantee of safety.

Matches stay in memory. Dismissing the last notice saves the time you finished reviewing, without saving matched sites. Deleting history clears pending notices. Turning the feature off cancels checks and removes the review time.

## Optional browser import

The [Chrome and Arc importer](BROWSER_IMPORT.md) reads local profile metadata for the picker. Preview reads the selected profile and, for Arc, the shared sidebar file. Only confirmed imports create a destination profile. Recent history is opt-in. Saved URLs, titles and history can be sensitive. Credentials, cookies, site storage and model permissions do not transfer.

## GitHub pull-request folder

Adding the GitHub folder enables it for that space. Using the signed-in website session in that space's regular Chromium profile, the browser visits GitHub search pages for open pull requests you authored, are assigned to, or have been asked to review. GitHub receives ordinary website requests and cookies. The browser reads page metadata and PR links; it does not require a personal access token or read cookies into a separate project credential store.

The folder checks at startup, on manual refresh and about every five minutes while enabled. After a failed or unexpectedly small search it can retry once after a minute. Further failures return to the five-minute schedule. It caches the GitHub account name and up to 300 PR links, titles, numbers and author/status fields in that profile's preferences. Disabling the folder stops refreshes but currently leaves the last cached snapshot on disk. A detected sign-out clears the displayed account and cached results. GitHub search may be incomplete, so verify important work on GitHub.

Dandy keeps the last list when GitHub reports incomplete results. If at least two PRs disappear and that removes half the list or an entire repository with multiple PRs, Dandy waits for another complete search to confirm the same omissions. Changing the activity filter intentionally skips this comparison.

After a search, including one with a sudden drop, Dandy can also load up to five missing PR pages in that profile to confirm their status. GitHub receives those requests like regular page visits and may mark items read. Only tabs opened by this folder in the current session are eligible. Disabling the folder stops tracking them.

## Beta updates on macOS

Beta 1 and 2 require manual installation. Update-enabled builds check a signed feed on GitHub about every six hours and can download a newer signed ZIP in the background. GitHub and its download providers receive ordinary network metadata such as the IP address and user agent. Sparkle's optional system profile reporting is disabled. Dandy does not send tabs, page contents, cookies or Space names in the feed request. **Space options → Turn off automatic updates** stops future scheduled checks and downloads. An already staged update can still install on quit.

## Optional local model connection

In Model access settings, clicking **Connect** for Codex or Claude Code registers a local MCP server with that host and grants seven days of access in the chosen Space under the selected mode. In current-page mode the active tab is the target. A connected host can read text, links, accessible labels and tables visible to the signed-in user. In current-page mode, selecting another page in that Space changes what the host can read. Selecting a different Space pauses current-page access. Page actions defaults to reading. Choosing an open site permits link and button actions on its exact origin. **Browse in assistant tabs** lets the connected chat open background HTTP or HTTPS pages using the paired profile’s sign-ins, read content, fill ordinary text fields and activate controls there. In Beta 14, assistant tabs can keep working when you switch to another regular Space. They stay in the authorized Space. Switching Spaces does not grant access to the new Space or revoke the original grant. Only the most recent task tab on that connection is targeted. In Beta 10 development builds, direct addresses can reuse an untouched assistant tab. Earlier destinations can remain in history. Page previews send up to 1,024 bytes of text or up to 4,096 bytes for plain text and JSON, plus controls and metadata. A cross-origin server redirect can report the destination origin to help identify sign-in requirements. Ordinary links can be opened directly by reference without sending the full destination URL as a tool argument. An action can submit a form or change site data. **Update access** applies a new mode to the chosen assistant and keeps its original expiry. **Revoke** in Model access ends a pairing immediately. Closing Settings leaves the pairing active.

The installed adapter and its profile binding live under the macOS user’s Application Support directory. The browser stores the grant in the profile and advertises its current local socket and bearer token in an owner-only directory. A process already running with the same macOS user’s file access could use this credential. Code running in a website receives no connector credential. The connector uses local Unix sockets. The chosen model provider may receive and retain the content its host reads according to that host’s settings.

One-time connections use a fresh panel and require approval of the connecting client. Their separate permissions cover page reads, actions on the selected site, switching live tabs, space and folder metadata, and bookmark searches. Closing the panel ends that connection. Both modes omit editable values and embedded frames. Chromium retains ownership of credentials and cookies. [Client setup and permissions](MODEL_CLIENT_SETUP.md).

### Citation addresses

In the Beta 18 development build, an assistant with page access can request citation addresses from the approved document. The two citation tools run inside Dandy without contacting the destination. Only requests for citations return these addresses. Normal link navigation still uses a temporary reference. The assistant can separately choose to open a link, which contacts the site.

Dandy recognizes selected HTTPS paths for X and Twitter posts, GitHub issues, pull requests and discussions, Reddit comments, LinkedIn posts, Stack Overflow questions, Wikipedia articles, MDN and Python documentation, and BBC News articles. It drops query strings and fragments. It withholds other formats, embedded credentials, nonstandard ports, escaped path characters and paths that resemble tokens or account actions. Some genuine sources will be omitted.

**A recognized link can still be private.** For example, the owner and repository name of a private GitHub issue can reach the assistant. Dandy cannot determine who else has access or detect every secret embedded in a path. Only grant page access to content you are comfortable sharing with the assistant and its provider. This filter applies to citation fields. It does not redact text already visible on a page, links supplied in chat, or separately authorized tab and bookmark metadata.

## Automatic phishing list updates

Beta 17 offers optional updates from **dannykim32.github.io** on GitHub Pages. Dandy makes no list request until you opt in. Beta 16 uses only the snapshot included with the app.

- **Off until you turn it on** under **Settings → Privacy and resources**. One choice covers every profile on this device. It also pauses while automatic app updates are off.
- **What is sent.** The first request normally follows opt-in by one to six minutes. After that Dandy asks for the same file, `https://dannykim32.github.io/dandy-lists/hosts.txt`, about once a day with a fixed application name. It has no cookies, referrer, account, app version, installation identifier, sites or history.
- **What the server sees.** Your IP address and the time. Regular requests can suggest when that address uses Dandy.
- **What comes back.** The same signed list for everyone. Dandy checks the signature, then compares sites on your device.
- **What is stored.** The signed list, the highest accepted version, the server you agreed to, and the last and next check times. Turning updates off stops requests. The downloaded list stays in use until it expires.
- **If the server changes** in a later release, Dandy asks again.

## Optional Google site checks in development

The [Beta 18 candidate](BETA_18_SITE_CHECKS.md) has a separate switch under **Settings → Privacy and resources → Google Safe Browsing site checks**. It is off by default. If you turn it on and restart, Dandy uses a relay operated by the Dandy project on Cloudflare at **dandy-site-checks.dannykim32.workers.dev**. The choice applies across profiles in this installation, including Incognito. It respects each profile’s Safe Browsing setting. Changing the relay origin requires a new opt-in.

Turning the switch off stops new relay requests immediately. Requests already sent cannot be recalled. Local database files can remain on disk. Automatic app updates and signed phishing-list downloads are independent controls.

The browser requests list updates and, for possible matches, sends short hash prefixes to the relay for confirmation by Google. The relay can see IP addresses and timing. A prefix can sometimes reveal the site. These requests exclude full addresses, cookies, credentials, form contents and files. The relay does not store requests in an application database. Hosting providers may process network metadata. These statements concern Dandy's relay only. Other Chromium features have their own settings and network behavior.

In a [fresh-profile test](BETA_18_SITE_CHECKS.md#first-run-background-traffic), Chromium also contacted accounts.google.com, clients2.google.com, edgedl.me.gvt1.com and update.googleapis.com. Opening Dandy can involve Google services even when Google site checks are off. A custom build or environment with a separate Google API key can use Chromium’s direct list updates.

## Online protection and extensions

The [offline phishing check](BETA_13.md#offline-phishing-warnings) compares main-frame destinations to an exact-host list locally, including in Incognito. The check sends no URL, hostname, hash or input to a list provider. In [Beta 15 development builds](BETA_15.md), **Settings → Privacy and resources** shows when the list was collected and whether it is still in use. Opening Settings makes no request. [Automatic list updates](#automatic-phishing-list-updates) are off by default. The check does not inspect passwords or compare sign-ins. Opening the optional Welcome tour makes no remote requests. The browser neither stores tour completion preferences nor reports tour usage to Dandy.

Beta 17 does not offer the optional Google checks. The Beta 18 candidate keeps the Google key on the server. A slow initial list download or a failed confirmation can leave a page unchecked. Live download verdicts remain unavailable.

Websites and extensions can access information under ordinary Chromium navigation and permissions. Review extension permissions before installing. The project does not operate a new account, sync or telemetry service for the features above; this does not establish absence of upstream Chromium traffic or third-party collection.

Do not send browser profiles, credentials, private page contents or PR lists in public issue reports. See [private reporting guidance](../SECURITY.md).

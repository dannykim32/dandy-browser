# Dandy Browser for Windows · privacy notice

This notice covers Dandy Browser 1.0.x for Windows 11 x64, including Microsoft Store previews. Updated January 1, 2027.

Dandy stores your browser profile on this PC. You can start fresh, leave your existing browser as the default and decide later whether to import anything. The Windows beta has no assistant connection. The [Mac privacy guide](https://github.com/dannykim32/dandy-browser/blob/codex/dandy-beta-1/docs/PRIVACY_AND_DATA.md) covers that feature separately.

## What stays on the PC

Dandy has no account system. It uses a local Chromium profile to remember settings, history, cookies, site storage, saved logins you choose to keep, bookmarks, download records, tab titles, pins and folders. Access to those files is subject to Windows account permissions. Chromium manages saved credentials using the operating system's credential protection. People with access to your unlocked session may see your browsing activity. Protect your account and lock your PC when you step away.

Spaces that share a profile also share sign-ins, history and some other data. A Space name alone does not isolate accounts. Optional imports read selected browser data and local icon caches and make local copies. Originals remain in the source browser. Optional smart tab names use page titles, addresses and headings locally. Names can reveal private information when screen sharing.

## When information leaves your device

- Visiting a site sends requests to that site and services it uses. They may receive your IP address, requested URL, cookies, device information, information you submit and other data according to your permissions and their own policies. Searches go to the selected provider. Remote suggestions can send text as you type. Preloading may contact a site before you open it.
- Chromium components can make background requests, including to Google services. Installed extensions may send data to their providers according to their permissions. Microsoft handles Store installation and servicing, subject to Microsoft's privacy terms.
- Adding a GitHub pull request folder makes GitHub requests through the relevant signed-in profile. Dandy caches results locally. Fetching missing icons, if enabled, contacts eligible sites directly. Optional breach notices download a shared catalog from Have I Been Pwned and compare domains with local browsing history on this device.
- In the 1.0.2.0 preview, Dandy checks the exact hostname locally against a built-in phishing list. **Settings → About Dandy → Download signed list updates** is off by default. Enabling it permits periodic HTTPS requests for the same file for all profiles at [dannykim32.github.io](https://dannykim32.github.io/dandy-lists/hosts.txt). GitHub can see your IP address and request timing. These list requests contain no browsing history or visited addresses. Turning it off stops future checks for updates. A saved list can remain in use until it expires, 30 days after collection. This setting is independent of Store app updates. If every list has expired, local checks stop blocking reported hosts. Windows does not use the Mac Google site-check relay.
- Windows 1.0.0.0 and 1.0.1.0 do not include Dandy’s Mac phishing list, list downloads or optional Google site checks. Do not rely on these previews for malicious site or download warnings.
- A support request sends what you choose to share to the relevant service and project maintainers. GitHub issues are public. Never include personal data or private browsing content.

## Your choices

Use Settings to inspect browsing data, choose a search engine, manage site permissions and control privacy features. Use History, Downloads, the password manager and extension controls to view or remove entries. Disable optional features to stop future requests. Clearing local data cannot retract information already sent. Sites and service providers control their own retention. Normal local data persists until cleared, expired, evicted or removed with the profile. Closing private windows leaves downloaded files and saved bookmarks. Removing a download record does not delete the file.

**Update in place through Microsoft Store.** Export data you need before uninstalling. Removing the Windows package can erase its browser profiles. For help, [open a support request](https://github.com/dannykim32/dandy-browser/issues/new/choose) without personal information. For a privacy concern, [request private contact](https://github.com/dannykim32/dandy-browser/issues/new?title=Private%20contact%20requested) with the title alone. For security problems, follow the [private reporting instructions](https://github.com/dannykim32/dandy-browser/security/policy).

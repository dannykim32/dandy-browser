# Security reports

Dandy is an experimental browser. Update-enabled macOS builds check a signed feed when automatic updates are on. Microsoft Store builds receive Windows updates through the Store. See [engine maintenance](docs/ENGINE_MAINTENANCE.md) for the difference between shipped and candidate fixes. Check the [latest release notes](https://github.com/dannykim32/dandy-browser/releases) before testing. Older previews do not receive backported fixes.

Please do not post exploit details, credentials, private pages or browser profiles in a public issue. Use [Security → Report a vulnerability](https://github.com/dannykim32/dandy-browser/security/advisories/new) for a private report. If that option is unavailable, open a public issue titled **Private security contact requested** without technical details so the maintainer can arrange a private channel.

Include the affected source commit or app version, macOS or Windows version, a minimal reproduction and the impact. Use a disposable profile and public or fictional data when possible.

The project retains Chromium's process, profile, extension and credential ownership, but this fork does not claim identical Google Chrome service protection or security response times. [Distribution limits](docs/DISTRIBUTION.md) describe release checks and remaining gaps. Beta 19 offers opt-in Google site checks. Do not rely on Dandy for malicious website or download warnings.

Mac Beta 19 and the Windows 1.0.2.0 candidate check exact hostnames locally against [two overlapping phishing lists](docs/BETA_13.md#offline-phishing-warnings). New, unlisted and short-lived threats can be missed. Lists expire after 30 days. If neither list is usable, this check stops blocking sites.

Dandy offers [signed list updates](docs/SITE_PROTECTION.md) from **dannykim32.github.io**. They are off by default. On Mac they pause when automatic app updates are off. On Windows the list preference is independent of Microsoft Store app servicing. Windows 1.0.0.0 and 1.0.1.0 lack these checks. The Google relay is Mac-only. Dandy verifies each file against a pinned weekly or recovery public key. A compromised host can withhold updates. A compromised signing key requires a browser update to revoke it. [Privacy and controls](docs/PRIVACY_AND_DATA.md#automatic-phishing-list-updates) describe what GitHub sees. [Options for wider protection](docs/PROTECTION_OPTIONS.md) records what Google documents today.

[Beta 19](docs/BETA_18_SITE_CHECKS.md) offers optional Google Safe Browsing v5 website checks through Dandy’s Cloudflare Worker at **dandy-site-checks.dannykim32.workers.dev**. They start only after opt-in and restart. They apply across profiles, including Incognito, subject to each profile’s Safe Browsing setting. See [what the relay sees](docs/PRIVACY_AND_DATA.md#optional-google-site-checks). Google can miss threats or flag safe sites incorrectly. [Advisory provided by Google](https://developers.google.com/safe-browsing/v4/advisory). Live download verdicts remain unavailable.

## Chromium patch review

The read-only **Chromium release watch** workflow checks the Apple silicon Stable feed daily when GitHub Actions is enabled on the default branch. Before a release or if the workflow is unavailable, run `python3 scripts/check_upstream_release.py --include-staged` locally. Exit 2 calls for review even during a partial rollout. Exit 1 means the check was inconclusive. A current pin does not establish that the released app is current or that all advisories have been addressed.

Review [Chrome release notes](https://chromereleases.googleblog.com/) against the shipping browser and source pin. Prioritize applicable active exploitation and critical fixes without waiting for an unrelated feature release. Rebuild, verify and sign a new release and test the previous version's upgrade path. The watch cannot change the source pin, publish a release or contact browser users.

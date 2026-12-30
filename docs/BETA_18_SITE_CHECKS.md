# Google site checks in Beta 18 development

**Staging only.** No public relay is pinned. The build hides the extra switch until a release pins an HTTPS origin. Beta 17 users still have the independent local phishing list and its optional signed updates.

## How it works

With a configured build, choose **Settings → Privacy and resources → Google Safe Browsing site checks**, then restart. Consent is for all profiles in this installation, including Incognito, and for the exact relay origin. The setting does not turn on Chromium protection for a profile where it was disabled. A different relay origin requires fresh consent. Turning off stops new relay requests immediately. A request already sent cannot be recalled. Restart returns Chromium to its usual database configuration.

Chromium 160 defaults to Safe Browsing v4. Its experimental v5 desktop request includes seven lists. The project key got HTTP 404 for the batch containing `mwb-4b`. The public catalog supports three applicable desktop website lists. With consent, Dandy uses Chromium's native v5 database, matching, caching and interstitials for `se-4b`, `mw-4b` and `uws-4b`. This does not add coverage for malicious binaries, abusive extensions, billing lists, real-time full-address checks or download verdicts.

After a local match, Chromium asks for confirmation using four-byte prefixes. The [relay](../services/site-checks/README.md) keeps the API key outside the app. The relay operator can see IP addresses, request times and prefixes. Some sites can be inferred. Google's lists can miss dangerous sites and mistakenly flag safe ones. [Advisory provided by Google](https://developers.google.com/safe-browsing/v4/advisory). Dandy's independent exact-host warning has separate wording.

A new database starts downloading immediately. Initial browsing checks can wait up to three seconds for the first lists to leave time for confirmation within Chromium's five-second budget. Slow or offline checks can miss a threat. A failed update can leave older data in use. The Settings panel reports initialization or failure. This feature cannot guarantee safety.

## Evidence from the build Mac

- With the project development key, Google returned 200 for list discovery, 404 for the unmodified v5 batch, and 200 for the three-list batch. The separate download endpoint rejected an empty access probe with 403. No file was submitted.
- The patched browser used a temporary loopback HTTPS relay and no browser API key. The relay read the development credential locally and called the real v5 service. No public Worker was deployed.
- Before the startup fix, Google's harmless phishing page loaded on an empty database. After the fix three fresh runs showed a warning on first navigation. In the last run the initial list response was 4,232,789 bytes and the subsequent versioned refresh returned 238 bytes. Warm phishing, macOS malware, Incognito and restart checks showed the Google advisory. The ordinary test index opened.
- Switching off kept the relay request count unchanged through more navigations and a restart. A saved choice for another origin appeared off. With the relay unreachable, Settings reported failure, the normal page loaded and Dandy's own warning remained independent.
- These tests used disposable profiles. They do not validate hosting-provider behavior, public quota, traffic under load, or live file reputation.

The unconfigured distribution build passed 6 organization checks, 188 session cases and 307 headless browser cases (325 phases). The offline suite passed 227 Python tests and the work-portal test. Eight additional relay tests passed and the Wrangler dry run found the rate limiter binding. The seven foreground-only Mac checks and the public-host checks are still outstanding.

## Activation and release checks

1. Complete the [server setup](../services/site-checks/README.md). Confirm the deployment is eligible for noncommercial use, has appropriate quotas and no request capture, and the owner accepts the hosting arrangement. Verify a fresh list and a versioned refresh against the public endpoint. Recheck the initial response fits the 5 MiB client limit.
2. Pin the exact dedicated HTTPS origin in `personal/google_site_checks.h`. Do not ship a loopback endpoint, test certificate exception or Google key. Name the operator and host in the privacy and security documents. Check the Google attribution and limitations in Settings and each relevant warning. Review [Google's terms](https://developers.google.com/safe-browsing/terms) and [usage rules](https://developers.google.com/safe-browsing/reference/Appropriate.Usage).
3. Rebuild the browser and all native tests. Use the following probe on the appropriate build. The second invocation contacts the named endpoint and [Google test pages](https://testsafebrowsing.appspot.com/).

```sh
node experiments/google-site-checks.mjs "$CHROMIUM_SRC" "$DANDY_APP" --unpinned
node experiments/google-site-checks.mjs "$CHROMIUM_SRC" "$DANDY_APP" "$RELAY_ORIGIN"
```

4. Check aggregate request counts before consent, after opt-in, after withdrawal, and after restart. Verify a different origin requires fresh consent, and check outages and throttling without collecting browsing data. Run the full release gates, including foreground UI, clean install, upgrade and the signed artifact. Do not promote from a local rehearsal alone.

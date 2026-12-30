# Optional Google site checks in the Beta 18 candidate

**Off by default.** Choose **Settings → Privacy and resources → Google Safe Browsing site checks** or press **⌘T** and type `>safe browsing`. Read the notice, turn on the switch and restart Dandy. Look for **Lists loaded** on the same page. Beta 17 only has the independent local phishing list and its optional signed updates.

## What changes

- Dandy requests three Google lists covering phishing, malware and unwanted software. It checks addresses locally first. For a possible match, it asks Google to confirm using four-byte hash prefixes. A prefix can sometimes identify the site.
- The Dandy project operates the [relay](../services/site-checks/README.md) on Cloudflare at **dandy-site-checks.dannykim32.workers.dev**. The relay can see the connecting IP address, time and prefixes. It keeps the Google API key outside the app. [Privacy and data flows](PRIVACY_AND_DATA.md#optional-google-site-checks-in-development)
- Consent applies across profiles in this installation, including Incognito. A profile with Safe Browsing disabled keeps that choice. Changing the relay origin requires fresh consent. Turning off the switch stops new relay requests immediately. Requests already sent cannot be recalled. Restarting restores Chromium's usual database configuration.
- These checks do not provide live file verdicts, malicious binary lists, extension reputation, billing lists or real-time full-address checks. Google can miss threats or flag safe sites by mistake. [Advisory provided by Google](https://developers.google.com/safe-browsing/v4/advisory). Dandy's own exact-host warning is separate.

## Implementation

Chromium 160 defaults to v4. Its experimental desktop v5 batch includes seven lists. Google returned HTTP 404 for the batch containing `mwb-4b`. With consent, Dandy uses Chromium's v5 database, matching, caching and warning pages with `se-4b`, `mw-4b` and `uws-4b`. A positive confirmation is cached for at most 30 minutes.

An empty database starts downloading immediately. The initial check can wait up to three seconds for lists, leaving time for confirmation within Chromium's five-second budget. Pages can open unchecked during a slow start or an outage. Older data may remain in use after an update failure. Settings shows initialization and failure states.

## Public endpoint checks on December 29, 2026

The Apple Silicon build used disposable profiles and the public Worker. No local proxy, custom trust certificate or browser API key was needed.

| Check | Observed result |
| --- | --- |
| Fresh profile and consent for a different relay | Zero requests to the pinned relay or direct Google Safe Browsing endpoint in both runs |
| First list download | HTTP 200 with all three lists, 4,233,354 bytes in the direct probe, below the 5 MiB limit |
| First navigation, malware and Incognito | Google's harmless phishing and macOS malware fixtures displayed the warning with attribution. The ordinary index opened |
| Clean control | No exact match for `example.org/`. Dandy's separate local warning had no Google attribution |
| Warm restart | The warning still appeared. Chromium accepted the versioned refresh with HTTP 200 and a response below 1 KiB |
| Withdrawal and another restart | Zero relay requests in each run, including navigation to a test fixture |
| Safe Browsing disabled in the only profile | Settings explained the profile choice. Zero relay requests despite installation-wide consent |
| Relay DNS failure | Settings reported a failed check. The ordinary test page still opened |

The live probe reads browser-process request starts in a disposable profile and deletes its temporary network log. It uses Chromium's accelerated initial-update test flag only on warm startup. It does not measure sustained traffic or verify account-level quotas, key restrictions or hosting logs.

## First-run background traffic

In a fresh profile, Chromium’s legacy updater attempted a direct v4 threat-list fetch even without a configured Google key. The keyless Mac build now leaves that timer idle when the relay is off. The browser also avoids direct hash lookups if retained lists match after opt-out and restart. Local phishing checks continue. Builds with a separately configured Google key retain Chromium’s own update behavior.

Run `node experiments/first-run-network.mjs "$src" "$app" 370` with the source directory and staged app bundle. The default run covers Chromium’s five-minute initial timer. Use `25 --fast` for a shorter regression check. The test checks browser-process HTTP request starts in an empty headless profile, including both Google’s direct host and Dandy’s relay. It prints host counts and removes the temporary log. It cannot observe Sparkle or other macOS processes.

## Assistant and upgrade checks

The installed assistant reads [current task help](BROWSER_HELP.md) instead of historical release notes. Safe Browsing is a manual setting. Check the packaged guide in a fresh assistant session after upgrading.

Use a Mac with both local CLIs installed. These checks use disposable homes. The first uses Python 3.11 or newer to read the host configuration. The second connects both clients from Settings in the previous app, checks the upgraded app twice, and compares the local adapters, binding, displayed access and expiry, and tool restrictions. Neither invokes a model or reads a vault.

    python3 experiments/connector-upgrade.py "$previous" "$app"
    node experiments/paired-upgrade.mjs "$src" "$previous" "$app"

## Reproduce and release

Run this with the built app and the pinned Chromium checkout. It contacts the public relay and [Google's harmless test pages](https://testsafebrowsing.appspot.com/).

```sh
node --test services/site-checks/worker.test.mjs
node experiments/google-site-checks.mjs "$CHROMIUM_SRC" "$DANDY_APP" https://dandy-site-checks.dannykim32.workers.dev
```

For a build with an empty origin, pass `--unpinned` instead of the URL to verify that the switch is hidden.

Before release, confirm the [operator checklist](../services/site-checks/README.md), [Google's terms](https://developers.google.com/safe-browsing/terms) and [usage rules](https://developers.google.com/safe-browsing/reference/Appropriate.Usage). Run the full regression suite, visible Mac checks, signed install and upgrade checks. The separate download service rejected an empty access probe with HTTP 403. No file was submitted.

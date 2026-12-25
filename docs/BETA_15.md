# Beta 15 development notes

Not released. The native changes have not been compiled yet.

## See whether phishing checks are current

**Settings → Privacy and resources** has a **Local phishing checks** row. It shows the date Dandy's list was collected and one of three states.

| State | Meaning |
| --- | --- |
| Active | The list is under 14 days old |
| Outdated but still in use | The list is 14 to 30 days old. Listed sites are still blocked |
| Unavailable | No usable list. Sites open without this check |

This is the same decision used when a page opens. The check covers the exact site address of a page you open and any redirect. It does not cover embedded content or downloads, and an unlisted site can still be dangerous. Production Google Safe Browsing remains unconfigured.

The test address `https://site-warning.dandy.test/` now says it is a test. It works even when the list is unavailable.

## New assistant connections are named `dandy`

New connections to Codex and Claude Code are named `dandy`. A connection from an early preview keeps the name `personal_chromium` when you reconnect, so tool rules written for that name still apply. [Changing the name yourself](MODEL_CLIENT_SETUP.md#change-an-old-connection-name) is optional.

## For maintainers

Refreshing the list stops at a provider redirect without contacting its target, limits total download time and replaces the snapshot only after the complete new file is checked.

Signed list updates between releases exist as a [development-only design](SITE_PROTECTION.md). They are not compiled into the browser by default. [Protection options](PROTECTION_OPTIONS.md) compares them with Google's services.

## Checks for a Chromium build machine

Use a personally controlled Mac with disk space and memory for a Chromium build, and disposable profiles. From the repository root, after [setting up the checkout](BUILD.md):

```sh
python3 scripts/chromium.py configure
source_dir="${CHROMIUM_WORKSPACE:-$PWD/.chromium}/src"
.tools/depot_tools/autoninja -C "$source_dir/out/Personal" chrome workspace_browser_tests
"$source_dir/out/Personal/workspace_browser_tests" \
  '--gtest_filter=SiteProtection*:BrowserSecurityTest.*' \
  --test-launcher-jobs=1 --test-launcher-retry-limit=0
.tools/depot_tools/gn check "$source_dir/out/Personal" '//personal:*'
python3 scripts/site_protection.py
```

Then check by hand:

1. **Cold start.** With a new profile, open the test address as the first page. It must warn.
2. **Settings.** Compare the date with the snapshot. Read the row with VoiceOver, open its details with the keyboard, and narrow the window.
3. **Offline.** Turn off networking and restart. The row and the test address must behave the same.
4. **Expiry.** In a disposable virtual machine, set the clock 20 and 31 days after the collection date. Expect Outdated, then Unavailable with sites still opening.
5. **Upgrade.** Upgrade a copy of a Beta 14 test profile. Confirm its bookmark, cookie and Spaces remain.
6. **Connector.** In a disposable macOS account, connect once with no registration and once with an old one. The first must add `dandy`. The second must leave `personal_chromium` and its tool rules unchanged. Open a page with each, then restart Dandy and repeat.
7. **Default build.** Confirm the updater is absent: `strings` on the framework must not find `dandy-site-protection-dev-url`.

Run the full [beta qualification](../CONTRIBUTING.md#repeatable-beta-checks) before any release decision.

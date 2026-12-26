# Beta 15 development notes

Release candidate for Apple Silicon Macs. The release build uses the bundled list. The separate development build also exercises signed list updates.

## Verification on December 25, 2026

Both configurations at [the pre-release test revision `68e64b2`](https://github.com/dannykim32/dandy-browser/commit/68e64b29107c057df750e01018eb237e09653a8b) compiled against Chromium 159.0.8154.113 on Apple Silicon and passed the GN check for `//personal:*`. The default build passed 15 site protection tests and the development build passed 16. Both passed the three browser security tests.

The default build passed all 494 native cases (6 organization, 190 session, 291 headless browser and 7 foreground browser). These counts include the focused default tests. All 190 offline tests and 34 local publishing rehearsal steps passed.

With the channel empty, the default app had no update switch, list directory or development URL switch string. In a staged development app, disabling automatic app updates in the sidebar immediately paused list updates in the open Settings page. Re-enabling resumed them. Space toggled the switch and its accessible name, description and checked state were exposed. The exact VoiceOver announcement still needs listening verification.

The loopback server recorded no requests in ten minutes before opt-in. With updates on, the first successful check in the restart test took 70 seconds. Settings updated without a reload. Another ten minutes after relaunch produced no repeat request. In separate profiles, opting out kept the downloaded list after restart, and an unreachable server left the bundled list active.

An expired test bundle and a [full-size synthetic saved list](SITE_PROTECTION.md#the-first-page-after-a-cold-start) blocked the first page in five fresh profiles and after all five restarts. The file was uncached on first launch. With no saved list, the expired build correctly showed **Unavailable** even though the built-in test address still warned. A full machine restart and sleep across a list expiry remain separate checks.

## See whether phishing checks are current

**Settings → Privacy and resources** has a **Local phishing checks** row. It shows the date Dandy's list was collected and one of three states.

| State | Meaning |
| --- | --- |
| Active | The list is under 14 days old |
| Outdated but still in use | The list is 14 to 30 days old. Listed sites are still blocked |
| Unavailable | No usable list. Sites open without this check |

This is the same decision used when a page opens, and the row updates by itself while Settings stays open. The check covers the exact site address of a page you open and any redirect. It does not cover embedded content or downloads, and an unlisted site can still be dangerous. Production Google Safe Browsing remains unconfigured.

The test address `https://site-warning.dandy.test/` now says it is a test. It works even when the list is unavailable.

## New assistant connections are named `dandy`

New connections to Codex and Claude Code are named `dandy`. A connection from an early preview keeps the name `personal_chromium` when you reconnect, so tool rules written for that name still apply. [Changing the name yourself](MODEL_CLIENT_SETUP.md#change-an-old-connection-name) is optional.

## For maintainers

Refreshing the list stops at a provider redirect without contacting its target, limits total download time and replaces the snapshot only after the complete new file is checked.

[Automatic list updates](#automatic-list-updates) are built but switched off. [Protection options](PROTECTION_OPTIONS.md) compares them with Google's services.

## Automatic list updates

Dandy can now refresh its phishing list between app releases. The code is always included but does nothing, because no server or key is pinned. Settings shows no new control until both are.

Once enabled, **Settings → Privacy and resources → Update the phishing list automatically** starts off. It names the server and what that server can see. It pauses while automatic app updates are off. [Design](SITE_PROTECTION.md) · [Publishing and open decisions](PUBLISHING_LISTS.md)

## Checks for a Chromium build machine

Use a personally controlled Mac with disk space and memory for a Chromium build, and disposable profiles. Run from the repository root after [setting up the checkout](BUILD.md). The two builds answer different questions, so run both.

### A. Default build

This is the configuration people would receive.

```sh
python3 scripts/chromium.py configure
source_dir="${CHROMIUM_WORKSPACE:-$PWD/.chromium}/src"
.tools/depot_tools/autoninja -C "$source_dir/out/Personal" chrome workspace_browser_tests
"$source_dir/out/Personal/workspace_browser_tests" \
  '--gtest_filter=SiteProtection*:BrowserSecurityTest.*' \
  --test-launcher-jobs=1 --test-launcher-retry-limit=0
(cd "$source_dir" && "$OLDPWD/.tools/depot_tools/gn" check out/Personal '//personal:*')
```

Expect 15 `SiteProtection` tests. Also confirm that `//personal:sidebar`, `//personal:updates` and `//personal:site_protection_settings` pass the GN check, because the app updater moved to its own target.

1. **Updates off.** Settings must show no automatic update switch, and `Dandy Site Protection` must not appear in the profile folder. `grep -r dandy-site-protection-dev-url "$source_dir/out/Personal/Dandy.app"` must find nothing. In this component build, also search the `.dylib` files beside the app.
2. **Test address first.** With a new profile, open `https://site-warning.dandy.test/` as the first page. It must warn.
3. **Settings.** Compare the date with the snapshot. Read the row with VoiceOver, open its details with the keyboard, and narrow the window.
4. **Settings left open.** In a disposable virtual machine, set the clock a minute before 14 days after collection and open the row. Without reloading, expect Active, then Outdated. Repeat at 30 days for Unavailable. The test address must still warn afterward.
5. **Sleep.** Leave the row open, sleep the machine across a limit and wake it. The row must be right shortly after.
6. **Offline.** Turn off networking and restart. The row and test address must behave the same.
7. **Upgrade.** Upgrade a copy of a Beta 14 test profile. Confirm its bookmark, cookie and Spaces remain.
8. **Connector.** In a disposable macOS account, connect once with no registration and once with an old one. The first must add `dandy`. The second must leave `personal_chromium` and its tool rules unchanged. Open a page with each, then restart Dandy and repeat.

### B. Development updates build

This exercises the flag, the two switches and the browser's startup wiring. Use a separate output directory and never distribute it.

```sh
mkdir -p "$source_dir/out/ProtectionDev"
cp "$source_dir/out/Personal/args.gn" "$source_dir/out/ProtectionDev/args.gn"
echo 'dandy_site_protection_dev_updates = true' >> "$source_dir/out/ProtectionDev/args.gn"
(cd "$source_dir" && "$OLDPWD/.tools/depot_tools/gn" gen out/ProtectionDev)
(cd "$source_dir" && "$OLDPWD/.tools/depot_tools/gn" check out/ProtectionDev '//personal:*')
.tools/depot_tools/autoninja -C "$source_dir/out/ProtectionDev" chrome workspace_browser_tests
"$source_dir/out/ProtectionDev/workspace_browser_tests" \
  '--gtest_filter=SiteProtection*:BrowserSecurityTest.*' \
  --test-launcher-jobs=1 --test-launcher-retry-limit=0
```

Expect 16 `SiteProtection` tests. The extra one, `SiteProtectionStartupTest`, starts the browser with a saved signed list and a site from it as the first page.

**Cold start with an expired bundle.** Use a disposable virtual machine whose clock is at least 30 days after the bundled list's collection date. The fixture is made for that clock.

```sh
profile="$(mktemp -d)"
switches="$(python3 scripts/site_protection_fixture.py "$profile")"
"$source_dir/out/ProtectionDev/Dandy.app/Contents/MacOS/Dandy" \
  --user-data-dir="$profile" ${=switches} \
  --enable-logging=stderr --vmodule=site_protection=1 https://reported.example.org/
```

`${=switches}` is zsh syntax. The host is synthetic. A block shows Dandy's warning, and a miss shows a DNS error.

| Record | Expected |
| --- | --- |
| Was the first page blocked? | Yes, every time |
| The logged wait and its reason | `saved list read`, well under 2000 ms |
| Does Settings say Active with the fixture's date? | Yes |
| After quitting and restarting with the same command, was the first page blocked? | Yes |

Repeat five times, including once right after the machine restarts, when the disk cache is empty. Any `limit reached` means the first page was not checked against the saved list. Use the longest wait to [set the limit](SITE_PROTECTION.md#the-first-page-after-a-cold-start). Then open an ordinary site first and confirm the delay is not noticeable.

**The setting, against a local server.** Follow [Development use](SITE_PROTECTION.md#development-use) with a new profile, and watch the server's log.

| Step | Expected |
| --- | --- |
| Open Settings → Privacy and resources | The switch is off and names `127.0.0.1`. The server has no requests |
| Leave Dandy open for 10 minutes | Still no requests |
| Turn it on | One request within six minutes, then **Last checked** with today's date, without a reload |
| Quit and reopen, then wait 10 minutes | No second request |
| Stop the server, use a new profile and turn it on | **No check has succeeded yet**, and the bundled list stays in use |
| Turn it off, then restart | No requests. The downloaded list is still in use |
| Use VoiceOver and the keyboard on the switch | It reads its name, details and state, and Space toggles it |

**App-update preference.** This needs a build staged with Sparkle and the development flag, kept off any release. Turn on list updates, then choose **Space options → Turn off automatic updates**. An open Settings page must change to **Paused** at once, and back when updates are turned on again. Without such a build, the native test covers the rule but not Sparkle itself.

Run the full [beta qualification](../CONTRIBUTING.md#repeatable-beta-checks) before any release decision.

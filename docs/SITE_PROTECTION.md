# Site protection design

Beta 17 can refresh its local phishing list between browser releases. [The channel](../personal/site_protection_channel.inc) pins `https://dannykim32.github.io/dandy-lists/hosts.txt` and two public verification keys. **Downloads are off by default.** Dandy uses the bundled snapshot without contacting the list host until someone opts in. [Publishing lists](PUBLISHING_LISTS.md) covers signing and recovery.

## Terms

- **Bundled list.** Compiled into the app from `personal/reported_hosts.inc`.
- **Update.** One signed data file in the format below.
- **Floor.** The highest update version this installation has accepted.
- **Channel.** The one address updates come from, and the public keys that may sign them.

## Asking first

Updates are off until someone turns them on under **Settings → Privacy and resources**. The setting covers the whole installation, because one download serves every profile and Space.

| State | When | Requests |
| --- | --- | --- |
| Hidden | This build has no channel | None |
| Off | Nobody turned updates on, or the server has changed since | None |
| Paused | Turned on, but automatic app updates are off | None |
| On | Turned on, and app updates are automatic or not part of this build | About one a day |

Turning updates on saves the **name of the server** shown beside the switch, not just "yes". An app that moves to another server therefore has to ask again. [`AutomaticState()`](../personal/site_protection_policy.cc) decides, and the updater asks it again before every request.

Turning updates off, or turning off automatic app updates, also cancels a request in progress. A list already on disk stays in use until it expires. It works offline, and dropping it would only reduce protection.

Browsers started with `--headless`, `--test-type` or `--enable-automation` never use the channel, as with app updates.

## Choosing a list

[`site_protection_list.cc`](../personal/site_protection_list.cc) makes the decision. Navigation checks and **Settings → Privacy and resources** both ask it, each time.

| Question | Limit | Where |
| --- | --- | --- |
| Can this snapshot ship in a release? | Under 7 days old | `scripts/site_protection.py` |
| Is the list in use current? | Under 14 days old: active. 14 to 30 days: outdated, still used | `HealthAt()` |
| Can the list block anything? | Under 30 days old, and no more than 1 day in the future | `HealthAt()` |

A verified update is used when it was collected later than a usable bundled list, or when the bundled list is unusable. Otherwise the bundled list is used. If neither is usable, sites open normally and Settings says the check is unavailable.

An open Settings page follows the answer without a reload. The browser sends a new status when a list is installed and at the next date limit. It also looks again at least hourly, which covers a changed computer clock.

`site-warning.dandy.test` is handled separately. It always shows the warning, so it cannot show that real checks are active. Settings can.

## Replacing one update with another

A genuine update replaces the current one only if both are true. The same function decides this for the saved file and for memory.

1. Its version is higher.
2. Its data was collected no earlier than the current list's, or the current list is no longer usable.

So a higher version made from older data cannot displace a fresher list. It is ignored without being saved or raising the floor. To correct a mistake, publish a higher version with the **same or a later** collection time.

## Trust boundaries for updates

| Input | Trusted for |
| --- | --- |
| Public keys compiled into the app | Deciding who may sign updates |
| The server, network and any mirror | Nothing. They can withhold an update or delay it up to its expiry |
| The saved copy on disk | Nothing. It passes every check again at each start |
| List providers | Naming hosts, within the bounds below. A match also needs both providers |

Someone who can already change files or launch options in the user's account is outside this design.

Sparkle's key signs app updates. It is not reused here. A list key would be used far more often, probably on a different machine, and losing it must not put app updates at risk.

## File format, version 1

ASCII header lines in a fixed order, then the notices, then the table. At most 2 MiB.

```text
signature: <key id> <128 hex digits>
DANDY-SITE-PROTECTION 1
version: <integer>
collected: <Unix seconds>
expires: <Unix seconds, at most 30 days after collected>
count: <100 to 50000>
source: <provider> <SHA-256 of its feed> <https URL>
source: <provider> <SHA-256 of its feed> <https URL>
notices: <byte length, at most 65536>
<license notices><count sorted unique 32-digit SHA-256 prefixes, one per line>
```

The Ed25519 signature covers every byte after the first line, including the format name and number. A signature for this format therefore cannot be replayed as another format. Chromium's `crypto::sign` verifies it in the browser. The scheduled Mac job uses CryptoKit to sign. Manual recovery uses OpenSSL. The key ID only selects among compiled-in keys. Nothing after the first line is read until the signature passes. It is data, never code or markup, and the notices are escaped before display.

## Failure cases

| Case | Result |
| --- | --- |
| Offline | No request. Try again in 30 to 60 minutes |
| Turned off or paused during a request | Cancel it. Keep the current list and plan nothing |
| Timeout, redirect, error status, oversized or altered file | Keep the current list. Wait 15 minutes, doubling to 12 hours, with 30% jitter |
| Older version replayed | Rejected by the floor |
| Higher version, older data | Ignored while the current list is usable. Ask again the next day |
| List file cannot be saved | Keep the current list in memory and on disk |
| Floor cannot be saved, or the browser stops just before it | The update counts as installed. Replacing the list file is the single commit point, and the floor is repaired from it at the next read. An older version stays out meanwhile, because the saved list is compared too |
| Floor not saved, and the list file is later lost | The older floor applies, so a version between the two could be accepted until its data expires |
| Saved copy damaged | Use the bundled list. The same version can be downloaded again |
| Update expires | Use the bundled list if usable, otherwise report unavailable |
| Computer clock wrong by more than the limits | Report unavailable |

Only one copy is saved. The bundled list is the second line of recovery.

## Requests and privacy

About one request a day for the whole browser, 24 to 28 hours after the last one. The time of the next request is saved, so restarting Dandy does not repeat it. The wait includes time asleep. The first request comes one to six minutes after starting or turning updates on. With no usable saved list, Dandy also asks that soon after each start.

The request is a fixed URL and a fixed application name. It has no cookies, referrer, cache validator, app version or installation identifier. The updater has no access to navigation data, so it cannot send any. Navigation checks read memory only.

**The host serving the file still sees the client's IP address and the time of the request.** Daily requests let it estimate when that address runs Dandy. Settings says so beside the switch, before anyone turns it on.

Three values are kept in local browser state: the agreed server, the last successful check and the next planned one. None of them is sent.

## Key rotation and recovery

- **Planned rotation.** Ship an app with the old and new public keys. Sign with the new key once enough people have that app. Remove the old key in a later release.
- **Stolen key.** Ship an app without that key. The spare key cannot help until then. Its saved lists stop verifying and its floor is ignored, so a thief cannot block the replacement by signing a huge version number. Until people update the app, the thief can add blocks for hosts or hide new ones. Public suffixes and shared hosting roots stay exempt.
- **Lost key.** Sign with the spare key, which installed apps already accept. Without a spare, they fall back to the bundled list as updates expire, and a new app is needed.
- **Bad list.** Publish a higher version with a corrected table and the same or a later collection time. Running browsers that are online ask within about a day. The [publishing steps](PUBLISHING_LISTS.md#correct-a-mistake-or-recover-from-key-loss) cover this.

## Development use

Build with `dandy_site_protection_dev_updates = true` as in the [development build instructions](BETA_15.md#b-development-updates-build). Keep this flag out of `config/`. From the repository root, use one terminal to serve a synthetic signed list and start a separate, empty profile. The fixture deletes its temporary private key before the server starts.

```sh
source_dir="${CHROMIUM_WORKSPACE:-$PWD/.chromium}/src"
qa="$(mktemp -d)"
switches="$(python3 scripts/site_protection_fixture.py "$qa/feed" --days-old 0)"
python3 -m http.server 8000 --bind 127.0.0.1 \
  --directory "$qa/feed/Dandy Site Protection Development" &
server_pid=$!
run_dandy() {
  "$source_dir/out/ProtectionDev/Dandy.app/Contents/MacOS/Dandy" \
    --user-data-dir="$qa/$1" --no-first-run --use-mock-keychain \
    --dandy-site-protection-dev-url=http://127.0.0.1:8000/list "${switches##* }"
}
run_dandy online
```

Check that the server started successfully. Keep this shell open so the public key and profile path stay the same. Quit the test browser and repeat `run_dandy online` for the restart check. After quitting again, run `kill "$server_pid"` to stop the server and `run_dandy offline` for the fresh-profile failure check. After the last quit, remove only the disposable directory printed by `echo "$qa"`.

Only loopback addresses are accepted. Turn on **Update the phishing list automatically** in Settings. The first download follows one to six minutes later. A list already saved in the profile is used without turning anything on.

## The first page after a cold start

Reading the saved update starts with the first page of the session. Until the read finishes, Dandy holds web pages in the main frame before contacting the site, then checks them against the list it now has.

- A page the bundled list already blocks is blocked at once. Dandy's own pages, IP addresses and embedded frames do not wait.
- The wait ends after two seconds even if the read has not finished. The page then opens, checked against the bundled list only. The limit covers the whole read, so it does not restart for each page or redirect.
- A list that arrives after the limit protects later pages. Pages already open are not checked again.
- The read runs at high priority. Chromium holds back low-priority file work until startup is over, which would have used up the limit.

On December 25, 2026, a disposable Apple Silicon build used a bundled list dated 40 days earlier and a signed 5,600-host synthetic update (187,693 bytes). All ten first navigations to the synthetic host were blocked. Settings showed the saved list's date each time. Every wait ended with `saved list read`.

| Saved list at launch | Waits in milliseconds, in profile order |
| --- | --- |
| Five new profiles, 0 of 12 file pages resident | 86, 70, 78, 75, 69 |
| Same profiles after relaunch, 12 of 12 resident | 86, 82, 77, 82, 88 |

A separate control used a locally served, unlisted hostname. All ten navigations loaded the page normally. Holds ranged from 67 to 78 ms on the first launch and 79 to 105 ms after relaunch. No run reached the two-second limit.

The test cloned the file on APFS and checked residency with `mincore` before each launch. This measures the navigation hold on a running Mac. The OS and disk could still have other cached data. A first launch after reboot remains to be measured.

Builds without a channel never hold a page.

## Licensing

Both providers publish under the MIT license, checked December 25, 2026: [PhishDestroy](https://raw.githubusercontent.com/phishdestroy/destroylist/main/LICENSE) and [Phishing.Database](https://raw.githubusercontent.com/Phishing-Database/Phishing.Database/master/LICENSE). MIT permits redistribution when the notice is kept, so every update carries both notices. Neither repository states separate terms for its data. This is a reading of the licenses, not legal advice.

## Rollout checks

| # | Requirement | State |
| --- | --- | --- |
| 1 | The owner approves publishing, the host and who holds the keys | Approved for Beta 17. [Publishing guide](PUBLISHING_LISTS.md) |
| 2 | Production keys exist outside the repository, with a tested spare | Owner verified the weekly key and tested the recovery key on an encrypted disk image |
| 3 | Native tests pass, including cold start, offline and upgrade | Setting, schedule, offline fallback and startup passed. The signed app passed a local upgrade rehearsal. Verify list behavior on the public upgrade path separately. |
| 4 | The first-page wait is measured on a cold disk with an expired bundled list | Uncached file measured. **Open** after reboot |
| 5 | A setting turns updates off, and app-update choices are respected | Passed with a staged Sparkle build |
| 6 | Privacy documentation names the host and what it can see | [Published host disclosure](PRIVACY_AND_DATA.md#automatic-phishing-list-updates) |
| 7 | Publishing is rehearsed: refresh, review, sign, publish, correct a mistake | Rehearsed locally. Version 1 published. First unattended refresh pending |

# Site protection design

How Dandy decides which phishing list to use, and how a list could be refreshed without a browser release. The second part is **development only**. Released builds use the bundled list and contact nobody for it.

## Terms

- **Bundled list.** Compiled into the app from `personal/reported_hosts.inc`.
- **Update.** One signed data file in the format below.
- **Floor.** The highest update version this installation has accepted.

## Choosing a list

[`site_protection_list.cc`](../personal/site_protection_list.cc) makes the decision. Navigation checks and **Settings → Privacy and resources** both ask it, each time.

| Question | Limit | Where |
| --- | --- | --- |
| Can this snapshot ship in a release? | Under 7 days old | `scripts/site_protection.py` |
| Is the list in use current? | Under 14 days old: active. 14 to 30 days: outdated, still used | `HealthAt()` |
| Can the list block anything? | Under 30 days old, and no more than 1 day in the future | `HealthAt()` |

A verified update is used when it was collected later than a usable bundled list, or when the bundled list is unusable. Otherwise the bundled list is used. If neither is usable, sites open normally and Settings says the check is unavailable.

`site-warning.dandy.test` is handled separately. It always shows the warning, so it cannot show that real checks are active. Settings can.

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

The Ed25519 signature covers every byte after the first line, including the format name and number. A signature for this format therefore cannot be replayed as another format. Chromium's `crypto::sign` verifies it in the browser and OpenSSL signs it in `scripts/site_protection_feed.py`. The key ID only selects among compiled-in keys. Nothing after the first line is read until the signature passes. It is data, never code or markup, and the notices are escaped before display.

## Failure cases

| Case | Result |
| --- | --- |
| Offline | No request. Try again in 30 to 60 minutes |
| Timeout, redirect, error status, oversized or altered file | Keep the current list. Wait 15 minutes, doubling to 12 hours, with 30% jitter |
| Older version replayed | Rejected by the floor |
| Browser stops while saving | Each file is replaced atomically. The list is saved before the floor, so stopping between them still leaves a loadable list |
| Saved copy damaged | Use the bundled list. The same version can be downloaded again |
| Update expires | Use the bundled list if usable, otherwise report unavailable |
| Computer clock wrong by more than the limits | Report unavailable |

Only one copy is saved. The bundled list is the second line of recovery.

## Requests and privacy

One request for the whole browser per day, spread over four hours, and not repeated at restart if the current list is under a day old. The request is a fixed URL and a fixed application name. It has no cookies, referrer, cache validator, app version or installation identifier. The updater has no access to navigation data, so it cannot send any. Navigation checks read memory only.

**The host serving the file still sees the client's IP address and the time of the request.** Daily requests let it estimate when that address runs Dandy. Any release must say so.

## Key rotation and recovery

- **Planned rotation.** Ship an app with the old and new public keys. Sign with the new key once enough people have that app. Remove the old key in a later release.
- **Stolen key.** Ship an app without that key. Its saved lists stop verifying and its floor is ignored, so a thief cannot block the replacement by signing a huge version number. Until people update the app, the thief can add blocks for hosts or hide new ones. Public suffixes and shared hosting roots stay exempt.
- **Lost key.** Installed apps fall back to the bundled list as updates expire. Ship an app with a new key.
- **Bad list.** Publish a higher version with a corrected table. Clients receive it within about a day.

## Development use

Build with `dandy_site_protection_dev_updates = true` in a local `args.gn`. No file in `config/` may set it, and a test checks that. Then pass both switches:

```sh
openssl genpkey -algorithm ed25519 -out "$HOME/dandy-test-key.pem"
public="$(openssl pkey -in "$HOME/dandy-test-key.pem" -pubout -outform DER | tail -c 32 | xxd -p -c 32)"
python3 scripts/site_protection_feed.py build "$TMPDIR/dandy-list" --first --version 1 \
  --key-id development --private-key "$HOME/dandy-test-key.pem" --public-key "$public"
python3 -m http.server 8000 --bind 127.0.0.1 --directory "$TMPDIR"
# In another terminal:
Dandy.app/Contents/MacOS/Dandy --user-data-dir="$(mktemp -d)" \
  --dandy-site-protection-dev-url=http://127.0.0.1:8000/dandy-list \
  --dandy-site-protection-dev-key="$public"
```

Only loopback addresses are accepted. The first download happens one to six minutes after the first page opens.

## Licensing

Both providers publish under the MIT license, checked December 25, 2026: [PhishDestroy](https://raw.githubusercontent.com/phishdestroy/destroylist/main/LICENSE) and [Phishing.Database](https://raw.githubusercontent.com/Phishing-Database/Phishing.Database/master/LICENSE). MIT permits redistribution when the notice is kept, so every update carries both notices. Neither repository states separate terms for its data. This is a reading of the licenses, not legal advice.

## Before this can ship

1. The owner decides whether to publish updates at all, where they are hosted and who holds the key.
2. A production key exists outside the repository, with a tested backup.
3. Native tests pass on a Chromium build, including cold start, offline and upgrade.
4. A setting turns updates off, and turning off automatic app updates is respected.
5. Privacy documentation names the host and what it can see.
6. Publishing is rehearsed: refresh, review, sign, publish, correct a mistake.

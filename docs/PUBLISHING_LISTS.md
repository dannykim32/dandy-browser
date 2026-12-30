# Publishing phishing lists

For maintainers. [The Pages site](https://github.com/dannykim32/dandy-lists/tree/pages) serves the signed list at `https://dannykim32.github.io/dandy-lists/hosts.txt`. The Beta 17 candidate [pins the URL and two public keys](../personal/site_protection_channel.inc). Only users who opt in receive updates. [How the browser uses a list](SITE_PROTECTION.md)

## Rehearse

```sh
python3 scripts/site_protection_publish.py rehearse
```

Use Python 3.11 or newer, OpenSSL 3 or 4 and a C++ compiler. It makes throwaway keys and invented hosts, serves them on this machine and runs the browser's own rules for accepting and saving lists. It covers a first release, a refresh, a correction, a spare key, a stolen key, a misbehaving host and an expired list. It stops at the first step that does not behave as documented. The offline tests run it too.

It does not cover Chromium's networking or signature library. The native tests do.

## Set up on the personal signing Mac

Follow the [personal Mac installation guide](WEEKLY_MAC.md) once. The [installer](../scripts/weekly_mac.py) uses the personal GitHub CLI interactively to create the dedicated public site, grant one deploy key and enable Pages. Its background job has no GitHub CLI login dependency. The [publisher](../scripts/weekly_lists.py) uses an isolated Git directory, a fixed repository, the `pages` branch and [GitHub’s published SSH host key](https://docs.github.com/en/authentication/keeping-your-account-and-data-secure/githubs-ssh-key-fingerprints). It pushes only the README, .nojekyll and hosts.txt. GitHub account access alone cannot produce an accepted signature.

## Daily refresh

The [calendar job](https://developer.apple.com/library/archive/documentation/MacOSX/Conceptual/BPSystemStartup/Chapters/ScheduledJobs.html) and its failure handling are described in [the guide](WEEKLY_MAC.md#after-installation). There is no routine manual release step. After 24 hours the job checks for changes every six hours. Both providers must change since the previous release. An unchanged feed triggers an alert at seven days. The signing key identifier stays `weekly`. The scheduled job never accepts a change above the manual review threshold. It checks the local signature and compares the local, Git and deployed copies before signing a new version. An interrupted push retries only the exact signed bytes. It will not force-push or reset the version on a missing repository.

## Correct a mistake or recover from key loss

Stop the schedule first. Confirm the bad host, add it to [the exceptions file](../config/site_protection_exceptions.txt) with a date and link, and update the frozen copy under `~/.dandy-list-publisher/config/` as well. Notify the provider. For a manual correction use a clean clone of the site's `pages` branch, and a browser checkout containing the reviewed public channel pins. Compare the remote, live and installed versions. Resolve any pending upload first. Use the offline recovery key only during supervised recovery.

```sh
site=../dandy-lists
git -C "$site" pull --ff-only
python3 scripts/site_protection_publish.py prepare --site "$site" --candidate "$TMPDIR/list.inc"
# Review the counts and collection time before signing.
python3 scripts/site_protection_publish.py publish --site "$site" --candidate "$TMPDIR/list.inc" \
  --key-id recovery --private-key "/Volumes/Dandy Backup/dandy-recovery/recovery.pem"
git -C "$site" add -- hosts.txt
git -C "$site" commit -m "Correct phishing list" -- hosts.txt
git -C "$site" push origin HEAD:pages
python3 scripts/site_protection_publish.py status
```

Verify that Pages serves those exact bytes before replacing the publisher's `site/hosts.txt` with the verified file and re-enabling. If the weekly key is lost, keep signing manually with the spare until an app release pins the replacement. If stolen, revoke it in a new browser release. An automatic refresh never revokes a key.

## If something goes wrong

| Problem | Do this |
| --- | --- |
| A release is missed | Lists show as outdated after 14 days and expire after 30. Browsers then use the bundled list if it is newer. The daily **Chromium release watch** fails once a list is 7 days old |
| The daily-use key is lost | Release with the spare key. Pin a new spare in the next app |
| A key is stolen | Ship an app without it. Until people update, a thief who can also change what the host serves can hide new hosts or block chosen ones. They cannot run code or see browsing |
| The host is down or closes | Browsers keep their list until it expires. Moving needs an app release, and people are asked to agree to the new host |

## Recommendation

### Hosting: GitHub Pages, in its own repository

- **Cost and upkeep.** Free, with no server to run.
- **Privacy.** GitHub already receives app-update requests, so no new company sees users' IP addresses. [GitHub logs them for Pages visits](https://docs.github.com/en/pages/getting-started-with-github-pages/what-is-github-pages).
- **Capacity.** The current list is about 188 KB, or 106 KB compressed. The [soft limit of 100 GB a month](https://docs.github.com/en/pages/getting-started-with-github-pages/github-pages-limits) allows roughly 17,000 daily users without compression.
- **Choose the address once.** Adding a custom domain to the site later makes the `github.io` address redirect, which stops updates in installed apps.
- **Separate repository.** Permission to publish lists then gives no access to the browser's source, and list history stays out of it.

| Alternative | Why not first |
| --- | --- |
| `raw.githubusercontent.com`, as the app feed uses | GitHub [tightened its anonymous limits](https://github.blog/changelog/2025-05-08-updated-rate-limits-for-unauthenticated-requests/) in 2025 and publishes no figure on that page. People behind one shared address could be refused |
| GitHub release assets | Downloads redirect to another host, and Dandy refuses redirects |
| Own domain in front of any host | Allows a move without an app release or new agreement. Adds a renewal that must never lapse. Worth it if a suitable domain is already kept for Dandy |
| Object storage or a CDN | An extra account, and possibly a bill, for no benefit at this size |

### Keys: one for use, one spare

The [Swift helper](../scripts/weekly_signer.swift) creates the weekly Ed25519 key in the login Keychain without syncing it. It signs locally without requiring a weekly passphrase prompt. The encrypted recovery PEM stays on a separate volume. The [deploy key](https://docs.github.com/en/authentication/connecting-to-github-with-ssh/managing-deploy-keys) is an independent, unencrypted SSH credential in the owner's private folder. It grants write access only to the dedicated repository. Keep FileVault on. Someone controlling the logged-in account could invoke the signer and push a bad list. Revoke the deploy key and replace the affected public signing key in the browser if that occurs.

The scheduler runs a private copy of reviewed sources, never code pulled from the site. Apply reviewed changes to that copy while the job is stopped, retaining its local state and keys. Test with `enable` after changes. Rebuilding the signing helper can require authorizing the new executable in Keychain.

## Maintenance plan

| # | Decision | Plan |
| --- | --- | --- |
| 1 | Publish updates at all? | Weekly after first publication |
| 2 | Host | GitHub Pages in a separate repository |
| 3 | Own domain | Only if one is already maintained |
| 4 | Who holds the key and the spare | Weekly key on the personal signing Mac, spare on offline storage |
| 5 | How often to publish | At most once a day on the personal Mac when both sources change. Short-lived phishing sites can still be missed. |
| 6 | Off by default, or ask on first run? | Off by default. Users opt in from Settings |

## Checking the release channel

1. Confirm the URL and public keys against the signing Mac handoff. The installer is for a new site. Never rerun setup or regenerate keys for a browser release.
2. Keep `test_production_channel_has_only_the_reviewed_pins` in sync with reviewed changes. Disclose the host in [Privacy and data](PRIVACY_AND_DATA.md) and [Security](../SECURITY.md).
3. Run `python3 scripts/site_protection_publish.py status` to verify the live list. This command only reads. Run the offline suite and the native `SiteProtection*:BrowserSecurityTest.*` tests.
4. Use a disposable Sparkle-enabled copy with a unique bundle ID and profile. Check the [Beta 17 results](BETA_17.md) against the live URL before release. Confirm no requests before opt-in, successful verification, persistence after restart, pause and opt-out. The [Beta 15 notes](BETA_15.md#automatic-list-updates) describe the earlier unconfigured build and the separate loopback fixture.

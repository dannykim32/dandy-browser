# Publishing phishing lists

For maintainers. **Nothing is published today, and no production key exists.** The address and keys in [`site_protection_channel.inc`](../personal/site_protection_channel.inc) are empty, which keeps updates off in every build. [How the browser uses a list](SITE_PROTECTION.md)

## Rehearse

```sh
python3 scripts/site_protection_publish.py rehearse
```

Use Python 3.11 or newer, OpenSSL 3 or 4 and a C++ compiler. It makes throwaway keys and invented hosts, serves them on this machine and runs the browser's own rules for accepting and saving lists. It covers a first release, a refresh, a correction, a spare key, a stolen key, a misbehaving host and an expired list. It stops at the first step that does not behave as documented. The offline tests run it too.

It does not cover Chromium's networking or signature library. The native tests do.

## Set up on the personal signing Mac

The proposed site is `https://dannykim32.github.io/dandy-lists/hosts.txt` in the separate `dandy-lists` repository. Confirm the final Pages address before shipping. Changing it requires an app update. Browser downloads stay opt-in. The commands below create local files only.

Use Terminal in the browser repository. Confirm `openssl version` reports OpenSSL 3 or 4. Choose two independent passphrases. Enter them at OpenSSL's prompts. Keep private files and passphrases off GitHub, chat, shell history and cloud sync. Use an encrypted removable volume with file ownership enabled for the recovery key. Replace `Dandy Backup` below with its mounted name.

```sh
weekly="$HOME/.dandy-list-signing"
spare="/Volumes/Dandy Backup/dandy-recovery"
python3 scripts/prepare_list_channel.py generate weekly "$weekly"
python3 scripts/prepare_list_channel.py check weekly "$weekly"
python3 scripts/prepare_list_channel.py generate recovery "$spare"
```

Eject and remount the recovery drive. Test the saved key directly from the drive. The test signs a random challenge that cannot be used as a list. If public export was interrupted after generating a private key, use `export` in place of `generate` in the same command.

```sh
python3 scripts/prepare_list_channel.py check recovery "$spare"
```

Only the two **.pub** files should travel. When ready for the activation review, run the following on a dedicated branch with the two public files. This creates a new local site directory and edits the browser's channel configuration. It does not deploy either.

```sh
python3 scripts/prepare_list_channel.py configure \
  https://dannykim32.github.io/dandy-lists/hosts.txt \
  "$weekly/weekly.pub" "$spare/recovery.pub" ../dandy-lists
git diff -- personal/site_protection_channel.inc
```

Eject the recovery drive and store it separately. For the initial list, use the two commands below with `--first`, skipping the pull. Initialize the separate site repository, review and commit only `.nojekyll`, `README.md` and `hosts.txt`. Confirm the deployed URL serves the exact file without redirects. Complete [the activation checks](#turning-it-on) before releasing a browser with these pins.

## Weekly release

`site` is a local copy of the repository that serves the list.

```sh
git -C ../dandy-lists pull --ff-only
python3 scripts/site_protection_publish.py prepare --site ../dandy-lists --candidate "$TMPDIR/list.inc"
```

This contacts both providers and prints how many hosts were added and removed. It signs nothing. If the change looks ordinary:

```sh
python3 scripts/site_protection_publish.py publish --site ../dandy-lists --candidate "$TMPDIR/list.inc" \
  --key-id weekly --private-key "$HOME/.dandy-list-signing/weekly.pem"
git -C ../dandy-lists add -- hosts.txt
git -C ../dandy-lists commit -m "Update list" -- hosts.txt && git -C ../dandy-lists push
python3 scripts/site_protection_publish.py status
```

`publish` picks the next version, signs, checks the result as a browser would and replaces one local file. It refuses a key that is not pinned, data older than the published list, a damaged published list, and a change to more than half of the hosts unless you pass `--accept-change`. For the very first release, pass `--first` to both commands.

The push is the only step that reaches users. `status` downloads the public file and checks it.

## Correct a mistake

1. Confirm the report. Add the exact host to [`site_protection_exceptions.txt`](../config/site_protection_exceptions.txt) with a date and link.
2. Run the weekly release now. The host is left out of this and every later list, including the one bundled with the app.
3. Tell the provider.

Running browsers receive the correction within about a day. Never republish an old file. Browsers refuse it.

The same file already protects widely used sign-in hosts from a provider mistake. It matches exact names only.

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

1. Create two Ed25519 keys on the signing Mac, each protected by its own passphrase. Neither is the app-update key.
2. Keep the first there for weekly releases. Keep the second only on offline storage somewhere else.
3. Pin both public keys. The spare then works at once, without an app release.
4. Before launch, sign a test file with the spare **from its backup** and verify it. An untested backup may not work.
5. Replace a key only when it is lost, exposed or the person holding it changes.

Do not put a key in GitHub Actions at launch. Signing in CI would remove the weekly task, but anyone who took over the GitHub account could then publish and sign. Today they would need the signing Mac too.

## Maintenance plan

| # | Decision | Plan |
| --- | --- | --- |
| 1 | Publish updates at all? | Weekly after activation checks |
| 2 | Host | GitHub Pages in a separate repository |
| 3 | Own domain | Only if one is already maintained |
| 4 | Who holds the key and the spare | Weekly key on the personal signing Mac, spare on offline storage |
| 5 | How often to publish | Weekly by hand. **Phishing sites are often short-lived, so weekly lists will miss many.** Daily would protect better but needs automatic signing |
| 6 | Off by default, or ask on first run? | Off by default. Users opt in from Settings |

## Turning it on

After those decisions, in one reviewed change:

1. Fill in the address and both public keys. A half-filled file stops the tests and release staging.
2. Update `test_no_channel_is_pinned`, name the host in [Privacy and data](PRIVACY_AND_DATA.md), and update [SECURITY.md](../SECURITY.md).
3. Publish the first list, then run `status`.
4. Build, run the native tests and the checks in [Beta 15 notes](BETA_15.md#automatic-list-updates), and test a release build against the real host before shipping it.

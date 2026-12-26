# Shipped release check

For maintainers. This checks the build people receive. The other daily checks look at the source checkout, which can be newer than any signed release. Refreshing the list in source does not change an installed app.

```sh
python3 scripts/check_shipped_release.py
```

It needs Python 3.11 or later and no sign-in. It reads the update feed, the matching GitHub release and tag, two text files at the tagged commit, and Chrome's Stable data for Apple Silicon. It changes nothing.

**It compares public records. It does not verify signatures or download the app.** [`verify_signed_artifact.py`](../scripts/verify_signed_artifact.py) checks a signed build.

## What to do

| Exit | Meaning | Do this |
| --- | --- | --- |
| 0 | Nothing needs attention | Nothing |
| 1 | A check could not run: timeout, server error, request limit or unreadable checkout | Run it again later. This says nothing about the release. If it repeats, open the named service yourself |
| 2 | A person should review something. A check that could not run is also listed | Follow the table below |
| 3 | Public records are missing, malformed or disagree | Do not just retry. Compare `beta.xml` on the `updates` branch with the release page. People may be unable to update. Correct it on the signing Mac |

| Review message | Do this |
| --- | --- |
| Shipped list is outdated | Refresh the list and ship a signed release before the date shown |
| Shipped list has expired | The same, now. The bundled list no longer blocks anything |
| Shipped list is dated in the future | Check this computer's clock first |
| Newer Stable in early rollout | Read the [release notes](https://chromereleases.googleblog.com/). Do not wait for full rollout if a security fix applies |
| Behind fully rolled Stable | Read the release notes, update the engine and ship |

A version number alone does not show whether a security fix is missing.

## List ages

| Age | Meaning | Checked by |
| --- | --- | --- |
| 7 days | Source list is too old to put in a release | `scripts/site_protection.py` |
| 14 days | Dandy calls its list outdated and still uses it | This check |
| 30 days | Dandy stops using its list | This check |

Each limit takes effect at that exact age. The check covers the list bundled with the offered build. It cannot see older versions people still run. If [separate list updates](SITE_PROTECTION.md) are turned on later, an installed app may have a newer list than this reports.

The 12 characters in a download's name identify the commit it was built from. The public tag can point to a different commit, so the check does not compare them.

## Sample

Run on December 26, 2026 (UTC). Exit 2, in about one second.

```text
Dandy shipped release check, 2026-12-26 05:32:56 UTC
Compares public records only. It does not verify signatures or download the app.

Offered build:       8154.113.16 (v0.1.0-beta.16)
Tag commit:          516e821298554482cbe31c6ce005e81d30f4d427
Shipped engine:      159.0.8154.113
Shipped list:        active, collected 2026-12-24 06:13:47 UTC
  Age:               1 days 23 hours
  Outdated from:     2027-01-07 06:13:47 UTC
  Stops working:     2027-01-23 06:13:47 UTC
Checkout engine:     159.0.8154.113 (same as shipped)
Checkout list:       collected 2026-12-24 06:13:47 UTC (same as shipped)
Stable, full:        159.0.8154.113
Stable, any rollout: 160.0.8195.44

REVIEW NEEDED: Stable 160.0.8195.44 is in early rollout. Read its release notes for security fixes before waiting for full rollout.
A version number alone does not show whether a security fix is missing.
```

## Daily check

Enabled in [Chromium release watch](../.github/workflows/chromium-watch.yml). This final step runs daily and on manual runs, even if an earlier check fails. Cancelling the job skips it.

```yaml
      - name: Check the release people receive
        if: ${{ !cancelled() }}
        env:
          GITHUB_TOKEN: ${{ github.token }}
        run: python3 scripts/check_shipped_release.py
```

The job's `contents: read` permission is enough. The token is optional and goes only to `api.github.com`. It avoids the low request limit GitHub shares among anonymous callers. The check stops itself after about 90 seconds, within the job's three-minute limit.

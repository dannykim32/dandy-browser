# Building a standalone app

After [fetching the pinned checkout](BUILD.md), start with a clean source commit. Using the default Chromium workspace, run:

```sh
python3 scripts/chromium.py configure --configuration distribution
python3 scripts/chromium.py build --configuration distribution --jobs 4 --record-provenance
app=".chromium/src/out/${DANDY_DISTRIBUTION_OUT:-Distribution}/Dandy.app"
python3 scripts/release.py inspect --bundle "$app"
python3 scripts/release.py stage --bundle "$app" --stage .build/releases/candidate
python3 scripts/release.py kit --stage .build/releases/candidate
```

For each distributed MPL build, supply the matching source to recipients. Before sharing the ZIP, verify that a recipient can obtain the commit recorded in `Contents/Resources/personal-build.json`, or include an archive of that source and its license alongside the ZIP. A private development checkout alone does not provide recipients access. The previously signed build from `04192a181e92` carries its original BSD notices.

The distribution build compiles the app and Chromium’s macOS signing helpers. It records the source and dependency inputs and the digests of both outputs. Staging checks those digests, the app identity and the Mach-O contents before adding the project license, notices and connector resources to a new unsigned staging directory. The portable kit contains the unsigned app and signing tools. Source archives require a Git checkout at the intended commit for the provenance steps.

On the signing Mac, use the instructions in the kit, the maintainer's Developer ID Application identity and an Apple notary Keychain profile. After sealing, the independent [artifact verifier](../scripts/verify_signed_artifact.py) takes the final ZIP, release metadata, checksums, expected source commit and expected team ID. For the drag-to-Applications installer, follow the [disk image guide](../scripts/dmg/README.md) with the verified app and sign, notarize and staple the outer DMG. From a downloaded copy, verify quarantine installation through Finder, Gatekeeper, first launch and restart. Open `chrome://credits` in the final app and verify the generated third-party notices. [Licenses](../NOTICE.md) · [Current release status](RELEASE_STATUS.md)

## Update-enabled releases

The stage command above makes a manual-only build. The official beta uses [Sparkle 2.11.0](https://github.com/sparkle-project/Sparkle/releases/tag/2.11.0). On the build Mac, replace that stage command with the following and then run the normal kit command. Use the next beta number for later releases.

```sh
sdk=".build/Sparkle-2.11.0.tar.xz"
curl -fL "https://github.com/sparkle-project/Sparkle/releases/download/2.11.0/Sparkle-2.11.0.tar.xz" -o "$sdk"
DANDY_SPARKLE_ARCHIVE="$sdk" python3 -m unittest discover -s tests -p test_dandy_updates.py
python3 scripts/release.py stage --bundle "$app" --stage .build/releases/candidate --beta 3 --sparkle-archive "$sdk"
```

The stage and signing tools check a pinned archive digest before extracting the framework or tools. The build number appends the beta sequence to Chromium’s macOS build number, so two betas based on the same Chromium revision still sort correctly. Keep it higher than the previous release. A fork must change the bundle identity, signing account, feed and release URLs in the distribution tools before using this workflow.

1. On the signing Mac, follow the kit instructions. For Beta 3, Sparkle creates or reuses a dedicated local Ed25519 Keychain entry. Back up that key securely outside the repository and compare the public key in each subsequent receipt with the first release. Losing the key can require a manual upgrade. The Developer ID signature and notarization are still required for each build.
2. Sealing produces the signed app ZIP and **beta.xml**. Check the ZIP with the independent verifier. Test a signed older build against the candidate in an isolated Mac account before enabling delivery. Confirm restart, data retention, canceled quit, failed download, wrong signing key, stale build and manual recovery. Never downgrade a migrated profile.
3. Publish the exact ZIP at the GitHub release tag used by the feed alongside the initial-install DMG, source and checksums. Download it anonymously and verify the checksum. Publish the unmodified **beta.xml** last at the root of the dedicated **updates** branch. Do not reformat it. Confirm the public feed matches byte for byte and the update installs from the public URL. The scripts do not publish either artifact.
4. For a bad rollout, stop advertising the build and issue a higher fixed build. Removing a feed item cannot recall downloads. A working updater does not fetch or rebuild new Chromium revisions for maintainers.

To keep a second build cache, export `DANDY_DISTRIBUTION_OUT=Release2` before configuring. Use the same name for building, testing and staging. This selects a separate subdirectory of `src/out` and configuration stamp. Both builds use the checked-in distribution arguments and the same source checks.

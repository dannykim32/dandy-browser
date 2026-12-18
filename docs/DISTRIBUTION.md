# Building a standalone app

After [fetching the pinned checkout](BUILD.md), start with a clean source commit. Using the default Chromium workspace, run:

```sh
python3 scripts/chromium.py configure --configuration distribution
python3 scripts/chromium.py build --configuration distribution --jobs 4 --record-provenance
app=".chromium/src/out/Distribution/Dandy.app"
python3 scripts/release.py inspect --bundle "$app"
python3 scripts/release.py stage --bundle "$app" --stage .build/releases/candidate
python3 scripts/release.py kit --stage .build/releases/candidate
```

For each distributed MPL build, supply the matching source to recipients. Before sharing the ZIP, verify that a recipient can obtain the commit recorded in `Contents/Resources/personal-build.json`, or include an archive of that source and its license alongside the ZIP. A private development checkout alone does not provide recipients access. The previously signed build from `04192a181e92` carries its original BSD notices.

The distribution build compiles the app and Chromium’s macOS signing helpers. It records the source and dependency inputs and the digests of both outputs. Staging checks those digests, the app identity and the Mach-O contents before adding the project license, notices and connector resources to a new unsigned staging directory. The portable kit contains the unsigned app and signing tools. Source archives require a Git checkout at the intended commit for the provenance steps.

On the signing Mac, use the instructions in the kit, the maintainer's Developer ID Application identity and an Apple notary Keychain profile. After sealing, the independent [artifact verifier](../scripts/verify_signed_artifact.py) takes the final ZIP, release metadata, checksums, expected source commit and expected team ID. For the drag-to-Applications installer, follow the [disk image guide](../scripts/dmg/README.md) with the verified app and sign, notarize and staple the outer DMG. From a downloaded copy, verify quarantine installation through Finder, Gatekeeper, first launch and restart. Open `chrome://credits` in the final app and verify the generated third-party notices. [Licenses](../NOTICE.md) · [Current release status](RELEASE_STATUS.md)

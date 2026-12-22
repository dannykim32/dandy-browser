# Finder installer

Use this optional step with a verified, stapled Dandy.app extracted from the signed ZIP. The ZIP remains independently distributable. Build with the macOS developer tools and an isolated Python environment.

```sh
python3 -m venv .build/dmg-tools
.build/dmg-tools/bin/python -m pip install dmgbuild==2.0.0 ds_store==1.3.4 mac_alias==2.2.4
.build/dmg-tools/bin/python scripts/dmg/build.py /path/to/Dandy.app .build/Dandy-unsigned.dmg
```

The builder checks the sealed app before and after mounting, the image checksum, Finder background and icon locations, and the Applications link. Keep the unsigned image private. The outer image needs a separate Developer ID signature and notarization. On the signing Mac, supply the same Developer ID Application identity and notarytool Keychain profile used for the app. Use a new output filename for each version.

```sh
set -eu
DMG=".build/Dandy-Browser-${VERSION:?set VERSION to the release tag}-mac-arm64.dmg"
# Exclusive creation prevents signing a stale file on a repeated run.
python3 - "$DMG" <<'COPY'
import shutil, sys
with open(".build/Dandy-unsigned.dmg", "rb") as src, open(sys.argv[1], "xb") as dst:
    shutil.copyfileobj(src, dst)
COPY
codesign --timestamp --sign "$IDENTITY" "$DMG"
codesign --verify --strict "$DMG"
xcrun notarytool submit "$DMG" --keychain-profile "$NOTARY_PROFILE" --wait
# Continue only after the status is Accepted.
xcrun stapler staple "$DMG"
xcrun stapler validate "$DMG"
spctl --assess --type open --context context:primary-signature -vv "$DMG"
shasum -a 256 "$DMG"
```

Check the signed download on a clean Mac. Open the disk image, drag Dandy onto Applications, eject Install Dandy and launch the installed copy. Share the final DMG with the matching source and checksum. Finder presents the drag gesture but does not require it.

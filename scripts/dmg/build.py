#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Wrap a verified Dandy app in a Finder disk image. The outer image is unsigned."""
import argparse
from pathlib import Path
import plistlib
import subprocess
import tempfile

from dmgbuild import build_dmg
from ds_store import DSStore

LOCATIONS = {"Dandy.app": (161, 198), "Applications": (479, 198)}
BACKGROUND = Path(__file__).resolve().with_name("background.swift")


def verify_app(app):
    info = plistlib.loads((app / "Contents/Info.plist").read_bytes())
    if app.name != "Dandy.app" or info.get("CFBundleIdentifier") != "io.github.dannykim32.PersonalChromium":
        raise ValueError("Expected the Dandy release app")
    subprocess.run(["codesign", "--verify", "--deep", "--strict", app], check=True)
    subprocess.run(["xcrun", "stapler", "validate", app], check=True)
    subprocess.run(["spctl", "--assess", "--type", "execute", app], check=True)


def verify_image(image, mount):
    subprocess.run(["hdiutil", "verify", image], check=True, stdout=subprocess.DEVNULL)
    subprocess.run(["hdiutil", "attach", "-readonly", "-nobrowse", "-noautoopen",
                    "-mountpoint", mount, image], check=True)
    try:
        if (mount / "Applications").readlink() != Path("/Applications"):
            raise ValueError("Incorrect Applications link")
        verify_app(mount / "Dandy.app")
        with DSStore.open(str(mount / ".DS_Store"), "r") as store:
            if not store["."]["icvp"].get("backgroundImageAlias"):
                raise ValueError("Missing Finder background")
            for name, position in LOCATIONS.items():
                if tuple(store[name]["Iloc"]) != position:
                    raise ValueError(f"Unexpected icon position for {name}")
    finally:
        subprocess.run(["hdiutil", "detach", mount], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    app = args.app.resolve(strict=True)
    output = args.output.absolute()
    if output.suffix != ".dmg" or output.exists() or output.is_symlink():
        parser.error("Choose a new .dmg output path")
    verify_app(app)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        root = Path(tmp)
        subprocess.run(["swift", BACKGROUND], cwd=root, check=True)
        image = root / "Dandy.dmg"
        build_dmg(str(image), "Install Dandy", settings={
            "files": [str(app)], "symlinks": {"Applications": "/Applications"},
            # Hiding the extension sets FinderInfo on the sealed bundle.
            "icon_locations": LOCATIONS,
            "window_rect": ((180, 160), (640, 352)), "icon_size": 112,
            "text_size": 14, "background": str(root / "Install.png"),
            "icon": str(app / "Contents/Resources/app.icns"),
        })
        verify_image(image, root / "mounted")
        image.rename(output)
    print(f"Verified layout and app. Sign and notarize the outer image before sharing: {output}")


if __name__ == "__main__":
    main()

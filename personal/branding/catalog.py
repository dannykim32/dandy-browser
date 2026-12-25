# SPDX-License-Identifier: MPL-2.0
"""Compile the shared app, alert helper and document badge icons with Xcode."""

import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def compile_icons(output):
    source = Path(__file__).resolve().parent
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as path:
        base = Path(path)
        catalog = base / "Dandy.xcassets"
        app = catalog / "AppIcon.appiconset"
        badge = catalog / "Icon.iconset"
        app.mkdir(parents=True)
        badge.mkdir()
        subprocess.run(["xcrun", "swift", "render.swift", str(app)], cwd=source, check=True)
        info = {"author": "xcode", "version": 1}
        images = []
        for size in (16, 32, 128, 256, 512):
            for scale in (1, 2):
                images.append({"filename": f"app-{size * scale}.png", "idiom": "mac",
                               "scale": f"{scale}x", "size": f"{size}x{size}"})
        (catalog / "Contents.json").write_text(json.dumps({"info": info}))
        (app / "Contents.json").write_text(json.dumps({"images": images, "info": info}))
        for suffix, size in (("", 256), ("@2x", 512)):
            shutil.copyfile(app / f"app-{size}.png", badge / f"icon_256x256{suffix}.png")
        subprocess.run(["xcrun", "actool", "--compile", base, "--platform", "macosx",
                        "--minimum-deployment-target", "12.0", "--app-icon", "AppIcon",
                        "--output-partial-info-plist", base / "Info.plist", catalog], check=True)
        shutil.copyfile(base / "AppIcon.icns", output / "app.icns")
        shutil.copyfile(base / "Assets.car", output / "Assets.car")


if __name__ == "__main__":
    compile_icons(Path(sys.argv[1]))

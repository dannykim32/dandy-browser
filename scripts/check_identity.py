#!/usr/bin/env python3
"""Check the identity patch using three source files, without a Chromium checkout."""

import argparse
import base64
import json
from pathlib import Path
import plistlib
import shutil
import subprocess
import sys
import tempfile
import urllib.request

from chromium import APP_NAME, BUNDLE_ID, DATA_DIRECTORY, ROOT, SetupError


FILES = (
    "chrome/app/theme/chromium/BRANDING",
    "chrome/app/app-Info.plist",
    "components/os_crypt/common/keychain_password_mac.mm",
)
PATCH = ROOT / "patches/0001-personal-chromium-identity.patch"
RENAME = ROOT / "patches/0041-dandy-browser-name.patch"
MAX_TRANSFER_PER_FILE = 256 * 1024


def download(destination, revision):
    total = 0
    for name in FILES:
        url = f"https://chromium.googlesource.com/chromium/src/+/{revision}/{name}?format=TEXT"
        with urllib.request.urlopen(url, timeout=30) as response:
            data = response.read(MAX_TRANSFER_PER_FILE + 1)
        if len(data) > MAX_TRANSFER_PER_FILE:
            raise SetupError(f"{name} exceeds the small-download limit.")
        target = destination / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(base64.b64decode(data.strip(), validate=True))
        total += len(data)
    (destination / "commit.json").write_text(json.dumps({"commit": revision}) + "\n")
    print(f"Downloaded {total:,} bytes of source-file responses. No Chromium checkout.")


def verify(source, revision):
    metadata = source / "commit.json"
    if not metadata.exists() or json.loads(metadata.read_text()).get("commit") != revision:
        raise SetupError("Source snapshots must have commit.json matching chromium.lock.json.")
    with tempfile.TemporaryDirectory(prefix="chromium-identity-") as temporary:
        target = Path(temporary)
        for name in FILES:
            (target / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source / name, target / name)
        # git apply works outside a repository; this never touches the user's source tree.
        for args in (("--check",), ()):
            subprocess.run(["git", "apply", *args, str(PATCH)], cwd=target, check=True)
        rename_branding = ["--include=" + FILES[0], str(RENAME)]
        subprocess.run(["git", "apply", *rename_branding], cwd=target, check=True)
        branding = dict(line.split("=", 1) for line in (target / FILES[0]).read_text().splitlines())
        with (target / FILES[1]).open("rb") as stream:
            plist = plistlib.load(stream)
        storage = (target / FILES[2]).read_text()
        expected = {
            "product name": all(branding.get(key) == APP_NAME
                                for key in ("PRODUCT_FULLNAME", "PRODUCT_SHORTNAME")),
            "bundle ID": branding.get("MAC_BUNDLE_ID") == BUNDLE_ID,
            "profile directory": plist.get("CrProductDirName") == DATA_DIRECTORY,
            "Keychain service": 'kDefaultServiceName[] = "Personal Chromium Safe Storage";' in storage,
            "Keychain account": 'kDefaultAccountName[] = "Personal Chromium";' in storage,
        }
        failed = [name for name, valid in expected.items() if not valid]
        if failed:
            raise SetupError("Incorrect patched identity: " + ", ".join(failed))
        subprocess.run(["git", "apply", "--reverse", *rename_branding], cwd=target, check=True)
        subprocess.run(["git", "apply", "--reverse", str(PATCH)], cwd=target, check=True)
        if any((source / name).read_bytes() != (target / name).read_bytes() for name in FILES):
            raise SetupError("Reversing the patch did not restore the original source bytes.")
    print(f"Identity patch verified against source snapshots for {revision}.")
    print("App name, bundle ID, profile directory, Keychain names, and exact reversal passed.")
    print("Compilation and runtime behavior still require the full macOS build.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--source-dir", type=Path, help="Existing snapshots and commit.json; no network")
    mode.add_argument("--download", action="store_true", help="Fetch only the three small pinned source files")
    args = parser.parse_args()
    revision = json.loads((ROOT / "chromium.lock.json").read_text())["chromium"]["revision"]
    try:
        if args.download:
            with tempfile.TemporaryDirectory(prefix="chromium-snapshots-") as temporary:
                source = Path(temporary)
                download(source, revision)
                verify(source, revision)
        else:
            source = args.source_dir or ROOT / ".tools/identity-source" / revision
            verify(source, revision)
        return 0
    except (SetupError, OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())

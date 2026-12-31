#!/usr/bin/env python3
# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
"""Build an offline Windows x64 test kit from verified MSIX and preview files."""
import argparse
import hashlib
import json
import shutil
from pathlib import Path
import tempfile
import zipfile

import verify_msix

HERE = Path(__file__).resolve().parent
CHECKS = ("profile_directory", "windows_desktop", "organization_model",
          "organization_undo", "site_protection_list")
LAUNCH = r"""@echo off
setlocal DisableDelayedExpansion
set "source=%~dp0kit.zip"
set "target=%LOCALAPPDATA%\DandyRun%RANDOM%-%RANDOM%"
echo Checking @BUILD@ ...
powershell.exe -NoProfile -NonInteractive -Command "$ErrorActionPreference='Stop'; if ((Get-FileHash -Algorithm SHA256 -LiteralPath $env:source).Hash -ne '@ARCHIVE@') { throw 'Kit digest mismatch' }; if(Test-Path $env:target) { throw 'Choose a new folder' }; Add-Type -AssemblyName System.IO.Compression.FileSystem; [IO.Compression.ZipFile]::ExtractToDirectory($env:source,$env:target)"
if errorlevel 1 goto failed
call "%target%\regression.cmd"
if errorlevel 1 goto failed
echo VERIFIED @BUILD@
if /i not "%~1"=="--no-pause" pause
exit /b 0
:failed
echo FAIL @BUILD@
if /i not "%~1"=="--no-pause" pause
exit /b 1
"""


def digest(path):
    sha = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            sha.update(block)
    return sha.hexdigest()


def create(package, layout, identity, version, sha256, preview, preview_sha256, output):
    if output.exists():
        raise ValueError("Use a new test kit directory")
    verify_msix.verify(package, layout, identity, version, sha256)
    if digest(preview) != preview_sha256.lower():
        raise ValueError("Preview digest mismatch")
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        folder = Path(tmp) / "kit"
        folder.mkdir()
        archive = folder / "kit.zip"
        with (zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=1) as kit,
              zipfile.ZipFile(preview) as test,
              zipfile.ZipFile(package) as app):
            if len(test.namelist()) != len(set(test.namelist())):
                raise ValueError("Duplicate preview entries")
            for name in app.namelist():
                if name.startswith("Dandy/"):
                    with (app.open(name) as source, test.open(name) as reference,
                          kit.open(name, "w") as dest):
                        for block in iter(lambda: source.read(1024 * 1024), b""):
                            if block != reference.read(len(block)):
                                raise ValueError(f"Preview runtime mismatch: {name}")
                            dest.write(block)
                        if reference.read(1):
                            raise ValueError(f"Preview runtime mismatch: {name}")
                elif name.startswith("licenses/") or name in ("NOTICE.md", "LICENSE"):
                    with app.open(name) as source, kit.open(name, "w") as dest:
                        shutil.copyfileobj(source, dest)
            for check in CHECKS:
                member = f"Checks/x64/{check}_test.exe"
                kit.writestr(member, test.read(member))
            for name, src in (("Checks/Run-Checks.cmd", "run-checks.cmd"),
                              ("Checks/Prepare-Sandbox.cmd", "preview-sandbox.cmd"),
                              ("regression.cmd", "regression.cmd"), ("regression.html", "regression.html")):
                kit.writestr(name, (HERE / src).read_text().replace("\n", "\r\n").encode("ascii"))
        script = LAUNCH.replace("@BUILD@", sha256[:12]).replace("@ARCHIVE@", digest(archive))
        (folder / "run.cmd").write_bytes(script.replace("\n", "\r\n").encode("ascii"))
        folder.rename(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    parser.add_argument("layout", type=Path)
    parser.add_argument("preview", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--store-identity", type=Path, required=True)
    parser.add_argument("--version", required=True)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--preview-sha256", required=True)
    args = parser.parse_args()
    create(args.package, args.layout, json.loads(args.store_identity.read_text(encoding="utf-8-sig")),
           args.version, args.sha256, args.preview, args.preview_sha256, args.output)

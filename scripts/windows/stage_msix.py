#!/usr/bin/env python3
# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
"""Turn a digest-verified x64 preview into inputs for the Windows SDK."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import string
import subprocess
import tempfile
from xml.sax.saxutils import escape, quoteattr
import zipfile

import package_preview as preview

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
LAB = ("Dandy.BrowserLab", "CN=Dandy Browser Disposable QA", "Dandy Browser Lab", "Dandy QA")
# Do not ship developer graphics layers, debugger tools, or privileged services.
EXCLUDED = {
    "VkICD_mock_icd.dll", "VkLayer_khronos_validation.dll", "dbgcore.dll",
    "dbghelp.dll", "msdia140.dll", "elevated_tracing_service.exe", "elevation_service.exe",
}
# Review newly introduced executables before including them in an installer.
BINARIES = {
    "chrome.dll", "chrome.exe", "chrome_elf.dll", "chrome_proxy.exe",
    "chrome_pwa_launcher.exe", "chrome_renderer.dll", "chrome_wer.dll",
    "d3dcompiler_47.dll", "dxcompiler.dll", "eventlog_provider.dll", "libEGL.dll",
    "libGLESv2.dll", "notification_helper.exe", "vk_swiftshader.dll", "vulkan-1.dll",
}
ASSETS = {"Store": 50, "Small": 44, "Tile": 150}


def manifest(identity, version):
    name, publisher, display, vendor = identity
    if not all(isinstance(s, str) for s in identity):
        raise ValueError("Invalid identity text")
    if (not re.fullmatch(r"[A-Za-z0-9.-]{3,50}", name)
            or not publisher.startswith("CN=") or not publisher[3:].strip()):
        raise ValueError("Invalid package identity")
    if any(not s.strip() or not s.isprintable() for s in identity):
        raise ValueError("Invalid identity text")
    if (not re.fullmatch(r"[1-9][0-9]{0,4}(\.(0|[1-9][0-9]{0,4})){2}\.0", version)
            or max(map(int, version.split("."))) > 65535):
        raise ValueError("Use a Windows Store version such as 1.0.1.0")
    template = string.Template((HERE / "msix_manifest.xml").read_text())
    return template.substitute(name=quoteattr(name), publisher=quoteattr(publisher),
                               display=escape(display), title=quoteattr(display),
                               vendor=escape(vendor), version=quoteattr(version))


def select_payload(names, chromium):
    allowed = set(preview.NOTICES) | {"licenses/credits.html"}
    runtime = set()
    seen = set()
    for name in names:
        if name.casefold() in seen:
            raise ValueError(f"Duplicate member: {name}")
        seen.add(name.casefold())
        if not name.startswith("Dandy/"):
            continue
        path = Path(name[6:])
        if (not re.fullmatch(r"[A-Za-z0-9._/-]+", name) or
                path.as_posix() != name[6:] or str(path.parent) not in preview.RUNTIME_DIRS
                or path.suffix not in preview.EXTENSIONS or path.is_absolute()):
            raise ValueError(f"Unexpected runtime member: {name}")
        if path.as_posix() in EXCLUDED:
            continue
        if path.suffix in {".dll", ".exe"} and path.as_posix() not in BINARIES:
            raise ValueError(f"Review new Windows binary: {name}")
        runtime.add(path.as_posix())
    if not allowed.issubset(names) or not (preview.STANDALONE_REQUIRED | BINARIES).issubset(runtime):
        raise ValueError("Missing notices or standalone runtime")
    if f"{chromium}.manifest" not in runtime:
        raise ValueError("Mismatched build")
    return sorted(allowed | {"Dandy/" + n for n in runtime})


def stage(source, digest, destination, identity, version):
    xml = manifest(identity, version)
    if destination.exists():
        raise ValueError("Use a fresh output directory")
    pin = json.loads((ROOT / "chromium.lock.json").read_text())["chromium"]
    with source.open("rb") as stream:
        sha = hashlib.sha256()
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            sha.update(block)
        if sha.hexdigest() != digest:
            raise ValueError("Preview digest mismatch")
        with zipfile.ZipFile(stream) as bundle:
            meta = json.loads(bundle.read("build.json"))
            if meta != {"arch": "x64", "channel": "unsigned-private-preview",
                        "chromium_version": pin["version"], "chromium_revision": pin["revision"]}:
                raise ValueError("Expected the pinned x64 standalone preview")
            members = select_payload(bundle.namelist(), pin["version"])
            preview.verify_machines(stream, "x64")
            with tempfile.TemporaryDirectory(dir=destination.parent) as folder:
                root = Path(folder) / "Layout"
                assets = root / "Assets"
                assets.mkdir(parents=True)
                for name in members:
                    target = root / name
                    target.parent.mkdir(parents=True, exist_ok=True)
                    with bundle.open(name) as src, target.open("xb") as dst:
                        shutil.copyfileobj(src, dst, 1024 * 1024)
                (root / "AppxManifest.xml").write_text(xml, encoding="utf-8")
                for name, size in ASSETS.items():
                    subprocess.run(["sips", "-z", str(size), str(size),
                                    ROOT / "personal/branding/dandy-256.png",
                                    "--out", assets / f"{name}.png"], check=True,
                                   stdout=subprocess.DEVNULL)
                root.rename(destination)


def store_identity(data):
    keys = ("Name", "Publisher", "DisplayName", "PublisherDisplayName")
    if not isinstance(data, dict) or set(data) != set(keys):
        raise ValueError("Expected the four public Partner Center fields")
    values = tuple(data[k] for k in keys)
    if not all(isinstance(value, str) for value in values):
        raise ValueError("Invalid Partner Center field")
    if any(values[i].casefold() == LAB[i].casefold() for i in (0, 1)):
        raise ValueError("Do not reuse a lab identity for a Store build")
    return values


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--version", required=True)
    parser.add_argument("--store-identity", type=Path, help="Partner Center identity JSON")
    args = parser.parse_args()
    identity = LAB
    if args.store_identity:
        identity = store_identity(json.loads(args.store_identity.read_text(encoding="utf-8-sig")))
    stage(args.source, args.sha256, args.destination, identity, args.version)

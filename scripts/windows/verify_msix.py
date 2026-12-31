#!/usr/bin/env python3
# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
"""Compare a returned unsigned Store package with the original, local layout."""

import argparse
import hashlib
import json
from pathlib import Path
import zipfile

import stage_msix


def verify(package, layout, identity, version, digest):
    expected = stage_msix.manifest(stage_msix.store_identity(identity), version).encode("utf-8")
    if (layout / "AppxManifest.xml").read_bytes() != expected:
        raise ValueError("Layout does not match the intended Store identity and version")
    files = {p.relative_to(layout).as_posix() for p in layout.rglob("*") if p.is_file()}
    with package.open("rb") as stream:
        sha = hashlib.sha256()
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            sha.update(block)
        if sha.hexdigest() != digest.lower():
            raise ValueError("Package transfer digest mismatch")
        with zipfile.ZipFile(stream) as bundle:
            names = bundle.namelist()
            if (len(names) != len(set(names)) or
                    set(names) != files | {"AppxBlockMap.xml", "[Content_Types].xml"}):
                raise ValueError("Unexpected, missing or duplicate package entries")
            for name in sorted(files):
                original = layout / name
                if original.stat().st_size != bundle.getinfo(name).file_size:
                    raise ValueError(f"Size mismatch for {name}")
                with bundle.open(name) as archived, original.open("rb") as local:
                    for block in iter(lambda: archived.read(1024 * 1024), b""):
                        if block != local.read(len(block)):
                            raise ValueError(f"Payload mismatch for {name}")
    return len(files)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    parser.add_argument("layout", type=Path)
    parser.add_argument("--store-identity", type=Path, required=True)
    parser.add_argument("--version", required=True)
    parser.add_argument("--sha256", required=True, help="Digest printed on the Windows packager")
    args = parser.parse_args()
    try:
        data = json.loads(args.store_identity.read_text(encoding="utf-8-sig"))
        count = verify(args.package, args.layout, data, args.version, args.sha256)
    except (ValueError, OSError, zipfile.BadZipFile) as exc:
        parser.exit(1, f"Store package verification failed: {exc}\n")
    print(f"Verified {data['Name']} {args.version} and {count} staged files. Unsigned.")

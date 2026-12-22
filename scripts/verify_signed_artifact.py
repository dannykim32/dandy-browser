#!/usr/bin/env python3
"""Independently inspect a returned macOS release ZIP before distribution.

The expected source commit and Developer ID team are supplied by the reviewer,
not read from the returned release.json. A quarantined Finder installation and
browser workflow check are still separate release gates.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import posixpath
import re
import stat
import subprocess
import sys
import tempfile
import zipfile

import dandy_updates
from chromium import APP_NAME, BUNDLE_ID, ROOT, SetupError
from release import archive_name, inspect_bundle, run, verify_signed


def validate_record(record, checksum_text, archive, expected_source, expected_team):
    if not isinstance(record, dict):
        raise SetupError("Release record must be an object")
    if not re.fullmatch(r"[0-9a-f]{40}", expected_source):
        raise SetupError("Expected source must be a full lowercase Git commit")
    if not re.fullmatch(r"[A-Z0-9]{10}", expected_team):
        raise SetupError("Expected team must be a ten-character Developer ID team ID")
    lock = json.loads((ROOT / "chromium.lock.json").read_text())
    version = lock["chromium"]["version"]
    revision = lock["chromium"]["revision"]
    expected_name = archive_name(version, expected_source)
    if archive.name != expected_name or record.get("archive") != expected_name:
        raise SetupError("Archive name does not match the expected source/version")
    if (record.get("source_commit") != expected_source or
            record.get("chromium_revision") != revision or
            record.get("version") != version or
            record.get("bundle_id") != BUNDLE_ID):
        raise SetupError("Release record does not match the expected source or app")
    if any(record.get(key) is not True for key in ("signed", "notarized", "sealed")):
        raise SetupError("Release record is not signed, notarized and sealed")
    identity = record.get("signing_identity")
    if (not isinstance(identity, str) or
            not identity.startswith("Developer ID Application: ") or
            not identity.endswith(f" ({expected_team})")):
        raise SetupError("Release record does not name the expected signing team")
    if not isinstance(record.get("notarization_id"), str) or not record["notarization_id"]:
        raise SetupError("Release record has no accepted notarization ID")
    line = checksum_text.rstrip("\n")
    match = re.fullmatch(r"([0-9a-f]{64})  ([^\r\n]+)", line)
    if not match or match[2] != expected_name or record.get("sha256") != match[1]:
        raise SetupError("SHA256SUMS does not match the release record and archive")
    with archive.open("rb") as stream:
        actual = hashlib.file_digest(stream, "sha256").hexdigest()
    if actual != match[1]:
        raise SetupError("Archive SHA-256 does not match the release receipt")
    return actual


def preflight_archive(archive):
    """Reject paths and symlink targets that escape the one expected app root."""
    app_root = APP_NAME + ".app"
    seen = set()
    has_info = False
    has_executable = False
    unpacked_bytes = 0
    with zipfile.ZipFile(archive) as packed:
        if len(packed.infolist()) > 10000:
            raise SetupError("ZIP has too many entries")
        for item in packed.infolist():
            name = item.filename.rstrip("/")
            parts = PurePosixPath(name).parts
            if (not name or name.startswith("/") or "\\" in name or "\x00" in name or
                    any(part in ("", ".", "..") for part in name.split("/")) or
                    posixpath.normpath(name) != name or
                    parts[0] not in (app_root, "__MACOSX") or name in seen):
                raise SetupError("Unsafe or duplicate ZIP entry: " + repr(name))
            seen.add(name)
            unpacked_bytes += item.file_size
            if unpacked_bytes > 4 * 1024**3:
                raise SetupError("ZIP exceeds the release extraction limit")
            has_info |= name == app_root + "/Contents/Info.plist"
            has_executable |= name == app_root + "/Contents/MacOS/" + APP_NAME
            mode = item.external_attr >> 16
            if stat.S_ISLNK(mode):
                target_bytes = packed.read(item)
                if len(target_bytes) > 4096:
                    raise SetupError("Oversized ZIP symlink target")
                target = os.fsdecode(target_bytes)
                resolved = posixpath.normpath(posixpath.join(posixpath.dirname(name), target))
                if (posixpath.isabs(target) or "\\" in target or "\x00" in target or
                        not (resolved == app_root or resolved.startswith(app_root + "/"))):
                    raise SetupError("ZIP symlink escapes app: " + repr(name))
    if not has_info or not has_executable:
        raise SetupError("ZIP does not contain the expected browser app")


def verify_embedded_build(app, record):
    path = app / "Contents/Resources/personal-build.json"
    embedded = json.loads(path.read_text())
    if not isinstance(embedded, dict):
        raise SetupError("Signed app build provenance is malformed")
    pairs = (("source_commit", "source_commit"),
             ("chromium_revision", "chromium_revision"),
             ("input_digest", "build_input_digest"),
             ("bundle_sha256", "compiled_bundle_sha256"))
    if any(embedded.get(local) != record.get(external) for local, external in pairs):
        raise SetupError("Signed app build provenance differs from release record")
    if embedded.get("source_dirty") is not False or embedded.get("configuration") != "distribution":
        raise SetupError("Signed app was not recorded from clean distribution inputs")


def verify_team(app, expected_team):
    details = subprocess.run(
        ["codesign", "--display", "--verbose=4", str(app)],
        check=True, capture_output=True, text=True).stderr
    team = re.search(r"^TeamIdentifier=(.+)$", details, re.M)
    if not team or team[1] != expected_team:
        raise SetupError("Signed app has a different Developer ID team")


def verify_artifact(archive, checksums, manifest, expected_source, expected_team):
    record = json.loads(manifest.read_text())
    digest = validate_record(record, checksums.read_text(), archive,
                             expected_source, expected_team)
    preflight_archive(archive)
    with tempfile.TemporaryDirectory(prefix="personal-release-accept-") as directory:
        root = Path(directory)
        run("ditto", "-x", "-k", archive, root)
        app = root / (APP_NAME + ".app")
        if not app.is_dir() or any(p.name not in (app.name, "__MACOSX") for p in root.iterdir()):
            raise SetupError("Extracted archive does not contain one expected app")
        report = inspect_bundle(app)
        if report["version"] != record["version"] or report["mach_o_count"] != record.get("mach_o_count"):
            raise SetupError("Signed app version or Mach-O count differs from release record")
        if "updates" in record:
            dandy_updates.verify_configuration(app, record["updates"])
        verify_embedded_build(app, record)
        verify_signed(app)
        verify_team(app, expected_team)
        run("xcrun", "stapler", "validate", app)
        run("spctl", "--assess", "--type", "execute", "--verbose=2", app)
    return {"archive": archive.name, "sha256": digest,
            "source_commit": expected_source, "version": record["version"],
            "team_id": expected_team, "mach_o_count": record["mach_o_count"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, required=True)
    parser.add_argument("--checksums", type=Path, required=True)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--expected-source", required=True)
    parser.add_argument("--expected-team", required=True)
    args = parser.parse_args()
    try:
        report = verify_artifact(args.archive, args.checksums, args.manifest,
                                 args.expected_source, args.expected_team)
        print(json.dumps(report, indent=2))
        return 0
    except (SetupError, OSError, ValueError, KeyError, json.JSONDecodeError,
            zipfile.BadZipFile, subprocess.CalledProcessError) as error:
        print("Signed-artifact verification stopped: " + str(error), file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())

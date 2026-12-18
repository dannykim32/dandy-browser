#!/usr/bin/env python3
"""Rehearse patch application and exact reversal at pinned or adjacent versions.

Reads patched upstream files from Gitiles or a local Chromium Git object store.
Compile and test the complete revisions separately.
"""
import argparse
import base64
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import subprocess
import tempfile
import urllib.error
import urllib.parse
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
BASE = "https://chromium.googlesource.com/chromium/src"
LIMIT = 4 * 1024 * 1024


def fetch(url):
    with urllib.request.urlopen(url, timeout=45) as response:
        data = response.read(LIMIT + 1)
    if len(data) > LIMIT:
        raise ValueError("Source-file response exceeds limit")
    return data


def revision(version, source_dir=None):
    if not re.fullmatch(r"\d+\.\d+\.\d+\.\d+", version):
        raise ValueError("Expected a numeric Chromium version")
    if source_dir is not None:
        return subprocess.check_output(
            ["git", "rev-parse", "--verify", f"refs/tags/{version}^{{commit}}"],
            cwd=source_dir, text=True).strip()
    data = fetch(f"{BASE}/+/refs/tags/{version}?format=JSON")
    return json.loads(data.removeprefix(b")]}'\n"))["commit"]


def initial_paths(patches):
    """Map each touched path to whether the first diff expects it to exist."""
    paths = {}
    for old, new in re.findall(rb"^--- (a/[^\n]+|/dev/null)\n\+\+\+ (b/[^\n]+|/dev/null)$",
                               patches, re.M):
        for header, exists in ((old, True), (new, False)):
            if header == b"/dev/null":
                continue
            name = header[2:].decode()
            path = PurePosixPath(name)
            if path.is_absolute() or ".." in path.parts or str(path) != name:
                raise ValueError(f"Invalid source path in patch: {name!r}")
            paths.setdefault(name, exists)
    return paths


def upstream_blob(commit, name, source_dir, exists):
    if source_dir is None:
        url = f"{BASE}/+/{commit}/{urllib.parse.quote(name)}?format=TEXT"
        try:
            data = fetch(url)
        except urllib.error.HTTPError as exc:
            if not exists and exc.code == 404:
                return None
            raise
        if exists:
            return base64.b64decode(data, validate=True)
    elif exists:
        return subprocess.run(["git", "cat-file", "blob", f"{commit}:{name}"],
                              cwd=source_dir, check=True, capture_output=True).stdout
    else:
        entry = subprocess.check_output(["git", "--literal-pathspecs", "ls-tree",
                                         "-z", commit, "--", name], cwd=source_dir)
        if not entry:
            return None
    raise ValueError(f"Patch adds {name}, which already exists upstream")


def check(version, commit, series, source_dir=None):
    patches = b"".join(series.values())
    paths = initial_paths(patches)
    with tempfile.TemporaryDirectory(prefix="chromium-update-port-") as directory:
        root = Path(directory)
        # TMPDIR may be inside another repository. Keep git apply rooted here.
        subprocess.run(["git", "init", "--quiet"], cwd=root, check=True)
        # An empty-file addition or a binary diff can lack unified headers.
        # Refuse to rehearse paths whose starting state we cannot establish.
        stats = subprocess.run(["git", "apply", "--numstat", "-z", "-"], input=patches,
                               cwd=root, capture_output=True)
        if stats.returncode:
            return {"version": version, "revision": commit, "passed": False, "commands": [],
                    "source_error": stats.stderr.decode(errors="replace")}
        changed = {row.split(b"\t", 2)[2].decode() for row in stats.stdout.split(b"\0") if row}
        unseen = changed.difference(paths)
        if unseen:
            return {"version": version, "revision": commit, "passed": False, "commands": [],
                    "source_error": f"Missing unified diff headers for {', '.join(sorted(unseen))}"}

        def download(name):
            try:
                data = upstream_blob(commit, name, source_dir, paths[name])
            except (OSError, ValueError, subprocess.CalledProcessError) as exc:
                raise ValueError(f"Could not read {name} at {commit}: {exc}") from exc
            if data is None:
                return name, None
            path = root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
            return name, hashlib.sha256(data).hexdigest()
        with ThreadPoolExecutor(max_workers=6) as pool:
            try:
                original = dict(pool.map(download, paths))
            except ValueError as exc:
                return {"version": version, "revision": commit, "passed": False,
                        "source_error": str(exc), "commands": []}
        commands = []
        # Match the checkout's combined apply and reverse preflight. Undo in
        # reverse patch order: git may leave a new file behind when an addition
        # and a later edit are reversed as one stream.
        steps = [(None, arguments, patches) for arguments in (("--check",), (), ("--reverse", "--check"))]
        steps.extend((name, ("--reverse",), series[name]) for name in reversed(series))
        for name, arguments, data in steps:
            result = subprocess.run(["git", "apply", *arguments, "-"], input=data,
                                    cwd=root, capture_output=True)
            commands.append({"patch": name, "arguments": list(arguments), "exit": result.returncode,
                             "diagnostics": result.stderr.decode(errors="replace")})
            if result.returncode:
                return {"version": version, "revision": commit, "passed": False,
                        "commands": commands}

        def restored(name, digest):
            path = root / name
            if digest is None:
                return not path.exists() and not path.is_symlink()
            return path.is_file() and hashlib.sha256(path.read_bytes()).hexdigest() == digest

        exact = all(restored(name, digest) for name, digest in original.items())
        existing = sum(paths.values())
        return {"version": version, "revision": commit, "passed": exact,
                "file_count": existing, "new_file_count": len(paths) - existing,
                "exact_reversal": exact, "commands": commands}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--from-version", help="Check this prior version and the pinned target")
    mode.add_argument("--pinned-only", action="store_true",
                      help="Check the complete patch series against the locked revision only")
    parser.add_argument("--report", type=Path, required=True)
    parser.add_argument("--source-dir", type=Path,
                        help="Read blobs from this Chromium checkout at the selected commits")
    args = parser.parse_args()
    lock = json.loads((ROOT / "chromium.lock.json").read_text())["chromium"]
    series = {p.name: p.read_bytes() for p in sorted((ROOT / "patches").glob("*.patch"))}
    results = []
    if args.from_version:
        prior = revision(args.from_version, args.source_dir)
        current = revision(lock["version"], args.source_dir)
        if current != lock["revision"]:
            raise ValueError("Upstream target tag does not match the lockfile")
        results.append(check(args.from_version, prior, series, args.source_dir))
    results.append(check(lock["version"], lock["revision"], series, args.source_dir))
    report = {"kind": "source-port-only", "patch_count": len(series),
              "patch_sha256": hashlib.sha256(b"".join(series.values())).hexdigest(), "results": results,
              "full_two_revision_build_rehearsal": False}
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))
    return 0 if all(result["passed"] for result in results) else 1


if __name__ == "__main__":
    raise SystemExit(main())

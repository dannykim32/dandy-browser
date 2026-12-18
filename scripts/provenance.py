"""Verify exported browser inputs and bind a standalone bundle to their build.

This detects local source/configuration drift. It is not a hermetic-build or
remote-attestation claim. Git dependency pins come from gclient's sync metadata;
non-Git toolchain packages remain governed by Chromium's pinned hooks/DEPS.
"""

import ast
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

RECORD_NAME = "personal-build.json"
_MAX_DEPENDENCY_CHECKS = 8


class IntegrityError(ValueError):
    pass


def _git(directory, *args, env=None, data=None):
    options = dict(os.environ if env is None else env)
    options["GIT_OPTIONAL_LOCKS"] = "0"
    return subprocess.run(
        ["git", "-c", "core.fsmonitor=false", "-C", str(directory), *args],
        input=data, env=options, capture_output=True, check=True,
    ).stdout


def _sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def _files(directory):
    files = {}
    for path in directory.rglob("*"):
        if path.is_symlink():
            raise IntegrityError("Source symlink is unsupported: " + str(path))
        if path.is_file():
            files[path.relative_to(directory).as_posix()] = _sha(path)
    return files


def _digest(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True).encode()).hexdigest()


def verify_tracked_source(src, patches):
    """Compare the working tree with HEAD plus precisely the exported patches.

    Both the index and new Git objects live in a temporary directory. The real
    checkout/index/object store is left intact, including unrelated experiments.
    """
    with tempfile.TemporaryDirectory(prefix="personal-source-check-") as temporary:
        temporary = Path(temporary)
        objects = Path(_git(src, "rev-parse", "--git-path", "objects").decode().strip())
        if not objects.is_absolute():
            objects = src / objects
        (temporary / "objects").mkdir()
        env = dict(os.environ, GIT_INDEX_FILE=str(temporary / "index"),
                   GIT_OBJECT_DIRECTORY=str(temporary / "objects"),
                   GIT_ALTERNATE_OBJECT_DIRECTORIES=str(objects.resolve()))
        index = Path(_git(src, "rev-parse", "--git-path", "index").decode().strip())
        if not index.is_absolute():
            index = src / index
        if index.is_file():
            # Reuse upstream's stat cache, then reset all content to HEAD. A
            # fresh index would unnecessarily rehash the entire Chromium tree.
            shutil.copyfile(index, temporary / "index")
        _git(src, "read-tree", "-m", "HEAD", env=env)
        _git(src, "apply", "--cached", "-", env=env,
             data=b"".join(path.read_bytes() for path in patches))
        try:
            _git(src, "diff", "--exit-code", "--name-only", "--no-ext-diff",
                 "--no-textconv", "--ignore-submodules=all", env=env)
        except subprocess.CalledProcessError as error:
            names = error.stdout.decode(errors="replace").strip()
            raise IntegrityError("Unexported Chromium edits: " + names) from error
        extra = _git(src, "ls-files", "--others", "--exclude-standard", "-z", env=env)
        names = [name.decode(errors="replace") for name in extra.split(b"\0")
                 if name and not name.startswith(b"personal/")]
        if names:
            raise IntegrityError("Unexported Chromium files: " + ", ".join(names[:20]))


def _verify_dependency_worktree(relative, directory, dependencies):
    changes = _git(directory, "status", "--porcelain=v1", "-z",
                   "--untracked-files=no", "--ignore-submodules=none")
    for change in changes.split(b"\0"):
        if not change:
            continue
        path = change[3:]
        path_name = path.decode(errors="surrogateescape")
        child = relative + "/" + path_name
        # gclient can pin a nested repository beyond its parent's gitlink.
        # Only that worktree change is allowed; the child is audited separately.
        if change[:3] == b" M " and child in dependencies:
            entry = _git(directory, "ls-tree", "-z", "HEAD", "--", path_name)
            header, _, recorded_path = entry.partition(b"\t")
            if (header.startswith(b"160000 commit ") and
                    recorded_path == path + b"\0"):
                continue
        raise IntegrityError("Local edits in Git dependency: " + relative)


def _verify_git_dependency(relative, directory, expected, dependencies):
    if not (directory / ".git").exists():
        raise IntegrityError("Missing Git dependency: " + relative)
    actual = _git(directory, "rev-parse", "HEAD").decode().strip()
    if actual != expected:
        raise IntegrityError("Dependency revision differs from sync metadata: " + relative)
    if relative != "src":
        _verify_dependency_worktree(relative, directory, dependencies)
    return actual


def verify_dependencies(workspace):
    metadata = workspace / ".gclient_entries"
    if not metadata.is_file():
        raise IntegrityError("Missing dependency sync metadata")
    entries = None
    try:
        for node in ast.parse(metadata.read_text()).body:
            if isinstance(node, ast.Assign) and any(
                    isinstance(target, ast.Name) and target.id == "entries"
                    for target in node.targets):
                entries = ast.literal_eval(node.value)
    except (SyntaxError, ValueError, TypeError) as error:
        raise IntegrityError("Invalid dependency sync metadata") from error
    if not isinstance(entries, dict):
        raise IntegrityError("Invalid dependency sync metadata")
    dependencies = {}
    for relative, url in entries.items():
        if not isinstance(relative, str) or not isinstance(url, str):
            raise IntegrityError("Invalid dependency sync metadata entry")
        path = Path(relative)
        if path.is_absolute() or ".." in path.parts:
            raise IntegrityError("Unsafe dependency metadata path")
        directory = (workspace / path).resolve()
        if not directory.is_relative_to(workspace.resolve()):
            raise IntegrityError("Dependency path escapes the checkout")
        expected = url.rsplit("@", 1)[-1]
        if not re.fullmatch(r"[0-9a-f]{40}", expected):
            continue
        dependencies[relative] = (directory, expected)
    # Each repository check is read-only. Bound subprocess fanout and collect
    # in metadata order so results and the first reported failure stay stable.
    # Exiting the pool also joins outstanding checks before returning an error.
    with ThreadPoolExecutor(max_workers=_MAX_DEPENDENCY_CHECKS) as checks:
        pending = {
            relative: checks.submit(_verify_git_dependency, relative, directory,
                                    expected, dependencies)
            for relative, (directory, expected) in dependencies.items()
        }
        heads = {relative: future.result() for relative, future in pending.items()}
    return {"git_heads": heads, "sync_metadata_sha256": _sha(metadata)}


def audit_source(checkout):
    checkout.require_synced()
    verify_tracked_source(checkout.src, checkout.patches)
    owned = _files(checkout.root / "personal")
    if owned != _files(checkout.src / "personal"):
        raise IntegrityError("Installed personal source differs from the canonical overlay")
    args = checkout.src / checkout.out / "args.gn"
    if not args.is_file() or args.read_bytes() != checkout.config_file.read_bytes():
        raise IntegrityError("Generated build arguments differ from the checked-in configuration")
    tools = _git(checkout.depot, "rev-parse", "HEAD").decode().strip()
    if tools != checkout.lock["depot_tools"]["revision"]:
        raise IntegrityError("Build tools differ from their pinned revision")
    if _git(checkout.depot, "status", "--porcelain", "--untracked-files=no").strip():
        raise IntegrityError("Local edits in pinned build tools")
    inputs = {"personal": owned, "patches": _files(checkout.root / "patches"),
              "config": _files(checkout.root / "config"),
              "lock_sha256": _sha(checkout.root / "chromium.lock.json")}
    for name in ("chromium.py", "provenance.py"):
        inputs[name] = _sha(checkout.root / "scripts" / name)
    dependencies = verify_dependencies(checkout.workspace)
    return {"input_digest": _digest(inputs), "args_sha256": _sha(args),
            "chromium_revision": checkout.lock["chromium"]["revision"],
            "depot_tools_revision": tools, "overlay_files": len(owned),
            "dependencies": dependencies}


def bundle_digest(bundle):
    bundle = bundle.resolve()
    entries = {}
    for path in bundle.rglob("*"):
        name = path.relative_to(bundle).as_posix()
        if path.is_symlink():
            if not path.resolve().is_relative_to(bundle):
                raise IntegrityError("Bundle symlink escapes: " + name)
            entries[name] = {"link": os.readlink(path)}
        elif path.is_file():
            entries[name] = {"sha256": _sha(path), "executable": path.stat().st_mode & 0o111}
    return _digest(entries)


def project_commit(root):
    top = Path(_git(root, "rev-parse", "--show-toplevel").decode().strip()).resolve()
    if top != root.resolve():
        raise IntegrityError("Build project must be its own Git checkout")
    return {"source_commit": _git(root, "rev-parse", "HEAD").decode().strip(),
            "source_dirty": bool(_git(root, "status", "--porcelain").strip())}


def signing_helpers(bundle):
    directory = bundle.with_name(bundle.stem + " Packaging")
    if not (directory / "signing/build_props_config.py").is_file():
        raise IntegrityError("Missing built signing helpers; rebuild the distribution with chrome/installer/mac")
    return directory


def record_build(checkout, bundle, source):
    record = {"format_version": 2, "configuration": checkout.configuration,
              "built_at": datetime.now(timezone.utc).isoformat(), **project_commit(checkout.root),
              **source, "bundle_sha256": bundle_digest(bundle),
              "packaging_sha256": bundle_digest(signing_helpers(bundle))}
    path = bundle.parent / RECORD_NAME
    path.write_text(json.dumps(record, indent=2, sort_keys=True) + "\n")
    return record


def verify_build_record(checkout, bundle):
    path = bundle.parent / RECORD_NAME
    if not path.is_file():
        raise IntegrityError("Missing build provenance; rebuild the standalone app with current scripts")
    try:
        record = json.loads(path.read_text())
    except (ValueError, UnicodeError) as error:
        raise IntegrityError("Invalid build provenance") from error
    if not isinstance(record, dict):
        raise IntegrityError("Invalid build provenance")
    if record.get("format_version") != 2 or record.get("configuration") != "distribution":
        raise IntegrityError("Unsupported build provenance; rebuild the distribution with current scripts")
    commit = project_commit(checkout.root)
    if commit["source_dirty"] or record.get("source_dirty") or record.get("source_commit") != commit["source_commit"]:
        raise IntegrityError("Build provenance does not match a clean current source commit")
    current = audit_source(checkout)
    for key, value in current.items():
        if record.get(key) != value:
            raise IntegrityError("Build inputs changed since compilation: " + key)
    if record.get("bundle_sha256") != bundle_digest(bundle):
        raise IntegrityError("Bundle changed since its recorded build")
    if record.get("packaging_sha256") != bundle_digest(signing_helpers(bundle)):
        raise IntegrityError("Signing helpers changed since their recorded build")
    return record

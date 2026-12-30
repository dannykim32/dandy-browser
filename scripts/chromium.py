#!/usr/bin/env python3
"""Fetch, build, and launch our pinned Chromium baseline (Python standard library)."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import plistlib
import shlex
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET
import tempfile

from provenance import IntegrityError, audit_source, record_build


ROOT = Path(__file__).resolve().parents[1]
GIB = 1024**3
APP_NAME = "Dandy"
# These installed identities predate the display name. Changing them forks user data.
BUNDLE_ID = "io.github.dannykim32.PersonalChromium"
DATA_DIRECTORY = "PersonalChromium"
OUT = "out/Personal"


def settings_search_terms(grdp):
    # English suggestions for the native Settings search field. Labels can be
    # feature-gated at runtime, so never present these as installed controls.
    terms = set()
    for message in ET.parse(grdp).iter("message"):
        name = message.get("name", "")
        text = " ".join((message.text or "").split())
        if (name.startswith("IDS_SETTINGS_") and not len(message)
                and not any(word in name for word in ("ARIA", "SUBTITLE", "DESCRIPTION", "TOAST", "ERROR"))
                and 4 <= len(text) <= 70 and text[0].isalpha()
                and not any(ch in text for ch in ".$?!{}<>")):
            terms.add(text)
    return sorted(terms)


def install_model_client_resources(root, app, src=None):
    resources = app / "Contents/Resources"
    guides = ("BROWSER_HELP.md", "MODEL_CLIENT_SETUP.md", "PRIVACY_AND_DATA.md",
              "BROWSER_IMPORT.md", "SMART_TAB_NAMES.md")
    documents = {name: (root / "docs" / name).read_text(encoding="utf-8") for name in guides}
    script = (root / "scripts/model_bridge_mcp.py").read_text(encoding="utf-8")
    source = src if src is not None else Checkout(root).src
    labels = settings_search_terms(source / "chrome/app/settings_strings.grdp")
    marker = "HELP_DOCUMENTS = {}  # Dandy release guide"
    if script.count(marker) != 1:
        raise SetupError("Connector has no unique Dandy guide marker.")
    (resources / "personal_model_bridge_mcp.py").write_text(
        script.replace(marker, "HELP_DOCUMENTS = " + repr(documents) + "\nSETTINGS_TERMS = " + repr(labels)), encoding="utf-8")
    shutil.copy2(root / "docs/MODEL_CLIENT_SETUP.md", resources / "MODEL_ACCESS.md")


class SetupError(Exception):
    pass


def run(*args, cwd=None, env=None, capture=False):
    command = [str(arg) for arg in args]
    if not capture:
        print("+ " + shlex.join(command), flush=True)
    return subprocess.run(
        command, cwd=cwd, env=env, check=True, text=True,
        stdout=subprocess.PIPE if capture else None,
        stderr=subprocess.PIPE if capture else None,
    ).stdout


def git(directory, *args, capture=True):
    return run("git", "-C", directory, *args, capture=capture)


def require_clean(directory):
    if git(directory, "status", "--porcelain", "--untracked-files=normal").strip():
        raise SetupError(
            f"Local changes in {directory}. Preserve them before syncing. "
            "Use a fresh CHROMIUM_WORKSPACE for an update rehearsal."
        )


def require_revision(directory, revision):
    if git(directory, "rev-parse", "HEAD").strip() != revision:
        raise SetupError(f"{directory} is not at the revision in chromium.lock.json.")


class Checkout:
    target_os = "mac"

    def __init__(self, root=ROOT, workspace=None, configuration="development"):
        self.root = root.resolve()
        if configuration not in ("development", "distribution"):
            raise SetupError("Unknown build configuration.")
        self.configuration = configuration
        self.out = OUT
        if configuration == "distribution":
            # Moving a large GN output tree invalidates its cached commands.
            # Accept only a distinct leaf under src/out for parallel builds.
            leaf = os.environ.get("DANDY_DISTRIBUTION_OUT", "Distribution")
            if (not leaf.isascii() or not leaf.isalnum() or
                    leaf.lower() == Path(OUT).name.lower()):
                raise SetupError("Expected a distribution output name such as Distribution2")
            self.out = f"out/{leaf}"
        self.config_file = self.root / "config" / (
            "mac-arm64-distribution.gn" if configuration == "distribution" else "mac-arm64.gn")
        self.lock = json.loads((self.root / "chromium.lock.json").read_text())
        configured = workspace or os.environ.get("CHROMIUM_WORKSPACE")
        self.workspace = Path(configured).expanduser().resolve() if configured else self.root / ".chromium"
        if any(character.isspace() for character in str(self.workspace)):
            raise SetupError("CHROMIUM_WORKSPACE must have no spaces (Chromium requirement).")
        if self.workspace == self.root or self.workspace in self.root.parents:
            raise SetupError("CHROMIUM_WORKSPACE must be a dedicated checkout directory.")
        self.src = self.workspace / "src"
        self.depot = self.root / ".tools" / "depot_tools"
        self.patches = sorted((self.root / "patches").glob("*.patch"))
        if not self.patches:
            raise SetupError("No identity patch found in patches/.")
        self.env = dict(os.environ)
        self.env["PATH"] = str(self.depot) + os.pathsep + self.env.get("PATH", "")
        self.env["DEPOT_TOOLS_UPDATE"] = "0"
        self.env["DEPOT_TOOLS_METRICS"] = "0"

    def doctor(self):
        errors = []
        print(f"Host: {platform.system()} {platform.machine()}")
        print(f"Chromium: {self.lock['chromium']['version']}")
        print(f"Checkout: {self.workspace}")
        existing = self.workspace
        while not existing.exists():
            existing = existing.parent
        free = shutil.disk_usage(existing).free / GIB
        print(f"Free space on checkout volume: {free:.1f} GiB")
        print("Storage: allow room for source, dependencies, build output, and Xcode; monitor during fetch.")
        if platform.system() != "Darwin" or platform.machine() != "arm64":
            errors.append("This configuration targets an Apple Silicon Mac.")
        if shutil.which("git") is None:
            errors.append("Git is required.")
        remedy = "Check the selected full Xcode, its license and its macOS SDK."
        try:
            print(run("xcodebuild", "-version", capture=True).strip())
            print("macOS SDK: " + run("xcrun", "--sdk", "macosx", "--show-sdk-version", capture=True).strip())
            run("xcodebuild", "-license", "check", capture=True)
            # First-launch status can also report pending optional Xcode components.
            # Check that the selected tools can compile and link a native macOS program.
            with tempfile.TemporaryDirectory(prefix="chromium-xcode-") as directory:
                source = Path(directory) / "probe.m"
                source.write_text("#import <AppKit/AppKit.h>\n"
                                  "int main(void) { return NSAppKitVersionNumber <= 0; }\n")
                run("xcrun", "--sdk", "macosx", "clang", "-arch", "arm64", source,
                    "-framework", "AppKit", "-o", Path(directory) / "probe", capture=True)
                remedy = ("Install the Metal Toolchain in Xcode Settings > Components, "
                          "or run xcodebuild -downloadComponent MetalToolchain.")
                shader = Path(directory) / "probe.metal"
                air = shader.with_suffix(".air")
                shader.write_text("#include <metal_stdlib>\n"
                                  "kernel void probe(device uint* data [[buffer(0)]], "
                                  "uint i [[thread_position_in_grid]]) { data[i] = i; }\n")
                run("xcrun", "--sdk", "macosx", "metal", "-c", shader, "-o", air,
                    capture=True)
                run("xcrun", "--sdk", "macosx", "metallib", air, "-o",
                    shader.with_suffix(".metallib"), capture=True)
        except (subprocess.CalledProcessError, FileNotFoundError) as error:
            detail = (getattr(error, "stderr", "") or str(error)).strip()
            errors.append(f"Could not verify the macOS build tools. {remedy} Tool output: {detail}")
        for error in errors:
            print("BLOCKED: " + error)
        return not errors

    def ensure_tools(self):
        info = self.lock["depot_tools"]
        if not self.depot.exists():
            self.depot.parent.mkdir(parents=True, exist_ok=True)
            run("git", "init", self.depot)
            git(self.depot, "remote", "add", "origin", info["url"], capture=False)
        if git(self.depot, "remote", "get-url", "origin").strip() != info["url"]:
            raise SetupError("Unexpected depot_tools origin; refusing to modify it.")
        # depot_tools creates its own ignored tool caches, but tracked edits must be preserved.
        if git(self.depot, "status", "--porcelain", "--untracked-files=no").strip():
            raise SetupError("depot_tools has local changes; refusing to replace it.")
        try:
            current = git(self.depot, "rev-parse", "HEAD").strip()
        except subprocess.CalledProcessError:
            current = None
        if current != info["revision"]:
            git(self.depot, "fetch", "--depth=1", "origin", info["revision"], capture=False)
            git(self.depot, "checkout", "--detach", info["revision"], capture=False)
        require_revision(self.depot, info["revision"])
        # Pinned depot_tools skips its normal auto-update/bootstrap path. gclient
        # can run via vpython while GN/autoninja still lack their hermetic Python.
        run(self.depot / "ensure_bootstrap", env=self.env)

    def tool(self, name, *args):
        require_revision(self.depot, self.lock["depot_tools"]["revision"])
        return run(self.depot / name, *args, cwd=self.workspace, env=self.env)

    def verify_source(self):
        info = self.lock["chromium"]
        if not (self.src / ".git").exists():
            raise SetupError("Chromium source is missing. Run the fetch command first.")
        if git(self.src, "remote", "get-url", "origin").strip() != info["url"]:
            raise SetupError("Unexpected Chromium origin; refusing to modify this checkout.")
        require_revision(self.src, info["revision"])

    def fetch(self):
        """Download source and dependencies without executing build hooks."""
        if platform.system() != "Darwin" or platform.machine() != "arm64":
            raise SetupError("Fetch on the Apple Silicon Mac used for this build.")
        self.workspace.mkdir(parents=True, exist_ok=True)
        if self.src.exists():
            self.prepare_existing_source()
        # This is a conservative project guard, not an upstream disk-space guarantee.
        if not self.src.exists() and shutil.disk_usage(self.workspace).free < 100 * GIB:
            raise SetupError("Allow at least 100 GiB free before the initial fetch, or choose another CHROMIUM_WORKSPACE.")
        info = self.lock["chromium"]
        config = "solutions = " + repr([{
            "name": "src", "url": info["url"], "managed": False,
            "custom_deps": {}, "custom_vars": {},
        }]) + f"\ntarget_os = [{self.target_os!r}]\n"
        config_path = self.workspace / ".gclient"
        if config_path.exists() and config_path.read_text() != config:
            raise SetupError("Existing .gclient differs from our configuration; refusing to overwrite it.")
        self.ensure_tools()
        config_path.write_text(config)
        # Invalidate success before starting: interrupted downloads must never look complete.
        stamp = self.workspace / ".synced-revision"
        stamp.unlink(missing_ok=True)
        self.tool("gclient", "sync", "--nohooks", "--noprehooks", "--no-history", "--revision", f"src@{info['revision']}")
        self.verify_source()
        stamp.write_text(info["revision"] + "\n")
        print("Source and dependencies fetched. Next: configure (requires full Xcode).")

    def prepare_existing_source(self):
        """Resume an interrupted initial clone without overwriting a working tree."""
        info = self.lock["chromium"]
        if not (self.src / ".git").is_dir():
            raise SetupError("Existing source directory is not our Git checkout.")
        if git(self.src, "remote", "get-url", "origin").strip() != info["url"]:
            raise SetupError("Unexpected Chromium origin; refusing to modify this checkout.")
        try:
            git(self.src, "rev-parse", "--verify", "HEAD")
        except subprocess.CalledProcessError:
            if any(item.name != ".git" for item in self.src.iterdir()):
                raise SetupError("Incomplete clone contains files; preserve them before retrying.")
            git(self.src, "fetch", "--depth=1", "origin", info["revision"], capture=False)
            git(self.src, "checkout", "--detach", info["revision"], capture=False)
        self.verify_source()
        require_clean(self.src)

    def require_synced(self):
        self.verify_source()
        stamp = self.workspace / ".synced-revision"
        if not stamp.exists() or stamp.read_text().strip() != self.lock["chromium"]["revision"]:
            raise SetupError("Dependency sync is incomplete. Run fetch again before configuring.")

    def apply_patches(self):
        self.require_synced()
        series = [patch.read_bytes() for patch in self.patches]
        # Find the largest applied prefix, including overlapping patches. This
        # lets a configured checkout adopt new integration patches without a
        # reset. Check all remaining patches together before changing anything.
        applied = 0
        for count in range(len(series), 0, -1):
            result = subprocess.run(
                ["git", "-C", str(self.src), "apply", "--reverse", "--check", "-"],
                input=b"".join(series[:count]), stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            )
            if result.returncode == 0:
                applied = count
                break
        if applied == len(series):
            print("Patches already applied.")
            return
        if not applied:
            require_clean(self.src)
        combined = b"".join(series[applied:])
        subprocess.run(["git", "-C", str(self.src), "apply", "--check", "-"], input=combined, check=True)
        subprocess.run(["git", "-C", str(self.src), "apply", "-"], input=combined, check=True)
        print(f"Applied {len(self.patches)} patch(es).")

    def fingerprint(self):
        digest = hashlib.sha256()
        build_files = sorted(path for path in (self.root / "personal").rglob("*")
                             if path.is_file() and path.suffix in (".gn", ".gni"))
        for file in [self.root / "chromium.lock.json", self.config_file, *self.patches, *build_files]:
            digest.update(str(file.relative_to(self.root)).encode() + b"\0" + file.read_bytes())
        return digest.hexdigest()

    def configuration_stamp(self):
        suffix = "-distribution" if self.configuration == "distribution" else ""
        if suffix and self.out != "out/Distribution":
            suffix += "-" + Path(self.out).name
        return self.workspace / (".configured-fingerprint" + suffix)

    def verify_patches(self):
        # Later patches may intentionally modify earlier integration hooks.
        # Validate the reverse of the combined series without changing source.
        subprocess.run(
            ["git", "-C", str(self.src), "apply", "--reverse", "--check", "-"],
            input=b"".join(patch.read_bytes() for patch in self.patches),
            check=True,
        )

    def install_overlay(self):
        """Copy our owned sources, refusing to overwrite checkout experiments."""
        source = self.root / "personal"
        if not source.exists():
            return
        target = self.src / "personal"
        manifest_path = self.workspace / ".personal-overlay.json"
        previous = json.loads(manifest_path.read_text()) if manifest_path.exists() else {}
        desired = {}
        for path in source.rglob("*"):
            if path.is_symlink():
                raise SetupError(f"Overlay symlink is unsupported: {path}")
            if path.is_file():
                desired[path.relative_to(source).as_posix()] = path.read_bytes()
        # Validate every path and edit before changing any file.
        for name in set(previous) | set(desired):
            relative = Path(name)
            if relative.is_absolute() or ".." in relative.parts or not relative.parts:
                raise SetupError("Invalid overlay manifest path.")
            destination = target / relative
            if any(parent.is_symlink() for parent in [target, destination, *destination.parents]):
                raise SetupError(f"Overlay destination is a symlink: {destination}")
            if destination.exists():
                data = destination.read_bytes()
                if name not in previous:
                    raise SetupError(f"Unmanaged overlay file exists: {destination}")
                if hashlib.sha256(data).hexdigest() != previous[name] and data != desired.get(name):
                    raise SetupError(f"Overlay has local edits: {destination}")
        def atomic_write(path, data):
            path.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as stream:
                temporary = Path(stream.name)
                stream.write(data)
            try:
                os.replace(temporary, path)
            finally:
                temporary.unlink(missing_ok=True)
        for name, data in desired.items():
            destination = target / name
            if not destination.exists() or destination.read_bytes() != data:
                atomic_write(destination, data)
        for name in set(previous) - set(desired):
            (target / name).unlink(missing_ok=True)
        atomic_write(manifest_path, json.dumps({name: hashlib.sha256(data).hexdigest()
                                               for name, data in desired.items()}, sort_keys=True).encode())

    def configure(self):
        if not self.doctor():
            raise SetupError("Resolve the prerequisite errors before configuring.")
        self.require_synced()
        self.ensure_tools()
        stamp = self.configuration_stamp()
        stamp.unlink(missing_ok=True)
        self.apply_patches()
        self.install_overlay()
        self.tool("gclient", "runhooks")
        output = self.src / self.out
        output.mkdir(parents=True, exist_ok=True)
        args = self.config_file.read_text()
        target = output / "args.gn"
        if target.exists() and target.read_text() != args:
            raise SetupError(f"Preserve local changes in {target}; edit {self.config_file} to change the build.")
        target.write_text(args)
        run(self.depot / "gn", "gen", self.out, "--fail-on-unused-args", cwd=self.src, env=self.env)
        stamp.write_text(self.fingerprint() + "\n")

    def build(self, jobs, record_provenance=False):
        if record_provenance and self.configuration != "distribution":
            raise SetupError("Build provenance requires the distribution configuration.")
        self.require_synced()
        stamp = self.configuration_stamp()
        if not stamp.exists() or stamp.read_text().strip() != self.fingerprint():
            raise SetupError("Build configuration is missing or changed. Run configure first.")
        if not self.doctor():
            raise SetupError("Resolve the prerequisite errors before building.")
        # A manually reset source tree must not silently lose the identity patch.
        self.verify_patches()
        require_revision(self.depot, self.lock["depot_tools"]["revision"])
        self.install_overlay()
        before = audit_source(self) if record_provenance else None
        targets = ["chrome"]
        if self.configuration == "distribution":
            targets.append("chrome/installer/mac")
        run(self.depot / "autoninja", "-C", self.out, "-j", str(jobs), *targets, cwd=self.src, env=self.env)
        app = self.verify_app()
        if self.configuration == "development":
            install_model_client_resources(self.root, app, self.src)
        if record_provenance:
            self.verify_artwork(app)
            after = audit_source(self)
            if before != after:
                raise SetupError("Build inputs changed during compilation; no provenance recorded.")
            record_build(self, app, after)

    def verify_artwork(self, app):
        """Reject stale app or notification icons before recording a release."""
        info = plistlib.loads((app / "Contents/Info.plist").read_bytes())
        if (info.get("CFBundleIconFile") != "app.icns"
                or info.get("CFBundleIconName") != "AppIcon"):
            raise SetupError("Unexpected macOS icon configuration")
        generated = self.src / self.out / "gen/chrome/dandy"
        helpers = app / "Contents/Frameworks" / f"{APP_NAME} Framework.framework/Helpers"
        # Chromium 160 builds and signs a single notification helper. An old
        # second bundle left in the output would be outside its signing plan.
        if (helpers / f"{APP_NAME} Helper (Aperitif Alerts).app").exists():
            raise SetupError("Stale Aperitif Alerts helper in the Chromium 160 bundle")
        bundles = [app, helpers / f"{APP_NAME} Helper (Alerts).app"]
        for filename in ("app.icns", "Assets.car"):
            path = generated / filename
            if not path.is_file() or not path.stat().st_size:
                raise SetupError(f"Missing generated Dandy artwork: {filename}")
            expected = path.read_bytes()
            for bundle in bundles:
                asset = bundle / "Contents/Resources" / filename
                if not asset.is_file() or asset.read_bytes() != expected:
                    raise SetupError(f"Missing or stale Dandy artwork in {bundle.name}: {filename}")

    def verify_app(self):
        app = self.src / self.out / f"{APP_NAME}.app"
        info_path = app / "Contents/Info.plist"
        if not info_path.exists():
            raise SetupError("App bundle is missing. Complete the build first.")
        with info_path.open("rb") as stream:
            info = plistlib.load(stream)
        if info.get("CFBundleIdentifier") != BUNDLE_ID or info.get("CrProductDirName") != DATA_DIRECTORY:
            raise SetupError("Built app identity or default data directory is incorrect; refusing to launch.")
        return app

    def launch(self):
        app = self.verify_app()
        # The patched bundle sets the default data directory even when launched from Finder.
        # Do not add --no-sandbox, --use-mock-keychain, or copy an existing browser profile.
        run("open", "-n", app)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["doctor", "tools", "fetch", "patch", "configure", "build", "verify-source", "run"])
    parser.add_argument("--configuration", choices=["development", "distribution"], default="development")
    parser.add_argument("--jobs", type=int, default=4, help="Build concurrency (default: 4)")
    parser.add_argument("--record-provenance", action="store_true",
                        help="Audit standalone inputs before/after compilation and record the bundle digest")
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    try:
        checkout = Checkout(configuration=args.configuration)
        if args.command == "doctor":
            return 0 if checkout.doctor() else 1
        action = {"tools": checkout.ensure_tools, "fetch": checkout.fetch, "patch": checkout.apply_patches,
                  "configure": checkout.configure,
                  "build": lambda: checkout.build(args.jobs, args.record_provenance),
                  "verify-source": lambda: print(json.dumps(audit_source(checkout), indent=2, sort_keys=True)),
                  "run": checkout.launch}
        action[args.command]()
        return 0
    except (SetupError, IntegrityError, subprocess.CalledProcessError, OSError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        if isinstance(error, subprocess.CalledProcessError) and error.stderr:
            print(error.stderr.strip(), file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("Interrupted. Existing files were preserved.", file=sys.stderr)
        return 130


if __name__ == "__main__":
    sys.exit(main())

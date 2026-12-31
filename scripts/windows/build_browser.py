#!/usr/bin/env python3
# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
"""Mac-hosted, local-only developer builds. No installer, uploads or signing."""

import argparse
import hashlib
from pathlib import Path
import re
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
from chromium import Checkout, SetupError, require_revision, run  # noqa: E402

SDK = "10.0.28000.0"
TOOLCHAIN = "3bfcb536c8"  # build/vs_toolchain.py at the pinned revision
ARCHES = ("x64", "arm64")


def validate_sdk(archive, arch):
    if not re.fullmatch(r"[0-9a-f]{10}\.zip", archive.name) or not archive.is_file():
        raise SetupError("Provide the original local ZIP created by package_from_installed.py.")
    # Check the index only. Chromium handles installation and toolchain verification.
    with zipfile.ZipFile(archive) as bundle:
        entries = {name.replace("\\", "/").lower() for name in bundle.namelist()}
    if any(name.startswith("/") or ":" in name or ".." in name.split("/") for name in entries):
        raise SetupError("Unexpected path in SDK archive.")
    kits = "windows kits/10/"
    required = {kits + f"include/{SDK}/um/windows.h",
                kits + f"lib/{SDK}/um/{arch}/kernel32.lib",
                kits + f"bin/setenv.{arch}.json",
                kits + "debuggers/x64/dbghelp.dll"}
    if not required <= entries or not any(
            name.startswith("vc/tools/msvc/") and name.endswith("/atlmfc/include/atlbase.h")
            for name in entries):
        raise SetupError(f"Expected SDK {SDK}, debugging tools and {arch} C++/ATL tools.")


class WindowsCheckout(Checkout):
    target_os = "win"

    def __init__(self, arch, root=ROOT, *, standalone=False):
        if arch not in ARCHES:
            raise SetupError("Choose x64 or arm64.")
        # Never inherit CHROMIUM_WORKSPACE, even if the caller is in a Mac build shell.
        folder = root / ".build/windows/chromium"
        super().__init__(root=root, workspace=folder)
        if self.workspace != self.root / ".build/windows/chromium":
            raise SetupError("The Windows workspace must not redirect to another checkout.")
        if self.src.is_symlink():
            raise SetupError("Refusing to modify a linked source directory.")
        if standalone and arch != "x64":
            raise SetupError("The standalone Windows preview requires x64.")
        self.arch = arch
        self.variant = arch + ("-preview" if standalone else "")
        self.out = f"out/DandyWin{self.variant}"
        self.config_file = self.root / "config" / f"win-{self.variant}.gn"
        self.patches += sorted((self.root / "patches/windows").glob("*.patch"))
        if self.patches[-1].parent.name != "windows":
            raise SetupError("Missing Windows identity patch.")
        self.env.pop("CHROMIUM_WORKSPACE", None)
        self.env["DEPOT_TOOLS_WIN_TOOLCHAIN"] = "1"

    def configuration_stamp(self):
        return self.workspace / f".configured-win-{self.variant}"

    def set_sdk(self, archive):
        archive = archive.expanduser().resolve()
        if archive.is_relative_to(self.root) or archive.is_relative_to(self.workspace):
            raise SetupError("Keep the private Microsoft toolchain outside the repository.")
        validate_sdk(archive, self.arch)
        self.env["DEPOT_TOOLS_WIN_TOOLCHAIN_BASE_URL"] = str(archive.parent)
        self.env[f"GYP_MSVS_HASH_{TOOLCHAIN}"] = archive.stem

    def require_synced(self):
        super().require_synced()
        if "target_os = ['win']" not in (self.workspace / ".gclient").read_text().splitlines():
            raise SetupError("Expected a dedicated Windows sync.")
        if f"TOOLCHAIN_HASH = '{TOOLCHAIN}'" not in (self.src / "build/vs_toolchain.py").read_text():
            raise SetupError("Recheck the toolchain for the new Chromium revision.")

    def fingerprint(self):
        identity = super().fingerprint() + ":" + self.env[f"GYP_MSVS_HASH_{TOOLCHAIN}"]
        return hashlib.sha256(identity.encode()).hexdigest()

    def compile_target(self, target, jobs):
        self.require_synced()
        require_revision(self.depot, self.lock["depot_tools"]["revision"])
        if not self.configuration_stamp().exists() or (
                self.configuration_stamp().read_text().strip() != self.fingerprint()):
            raise SetupError("Run configure with this architecture and SDK first.")
        if (self.src / self.out / "args.gn").read_bytes() != self.config_file.read_bytes():
            raise SetupError("Unexpected GN overrides. Review the Windows build configuration.")
        self.verify_patches()
        self.install_overlay()
        # Each Blink generator starts its own pool sized to the host CPU.
        # Queue these actions one at a time before parallel C++ compilation.
        if jobs > 1:
            run(self.depot / "autoninja", "-C", self.out, "-j", "1",
                "third_party/blink/renderer/bindings:generate_bindings_all",
                cwd=self.src, env=self.env)
        targets = ["personal:organization", "personal:browser_import", "personal:sidebar"]
        if target == "browser":
            targets = ["chrome"]
        elif target == "tests":
            targets = ["personal:organization_prefs_tests", "personal:personal_session_unit_tests"]
        run(self.depot / "autoninja", "-C", self.out, "-j", str(jobs), *targets,
            cwd=self.src, env=self.env)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("step", choices=("doctor", "fetch", "configure", "components", "browser", "tests"))
    parser.add_argument("--arch", choices=ARCHES, default="x64")
    parser.add_argument("--standalone", action="store_true", help="Use the separate x64 preview output.")
    parser.add_argument("--sdk", type=Path, help="Private SDK package outside this checkout")
    parser.add_argument("-j", type=int, default=6)
    args = parser.parse_args()
    if args.j < 1:
        parser.error("Use at least one build job.")
    try:
        checkout = WindowsCheckout(args.arch, standalone=args.standalone)
        if args.step == "fetch":
            checkout.fetch()
            return 0
        if args.step == "doctor" and not checkout.doctor():
            return 1
        if not args.sdk:
            raise SetupError("Missing private SDK. See docs/WINDOWS.md.")
        checkout.set_sdk(args.sdk)
        if args.step == "doctor":
            print("SDK index and Mac prerequisites passed.")
        elif args.step == "configure":
            checkout.configure()
        else:
            checkout.compile_target(args.step, args.j)
        return 0
    except (OSError, SetupError, subprocess.CalledProcessError, zipfile.BadZipFile) as exc:
        print(f"Windows build stopped: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())

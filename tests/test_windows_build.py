#!/usr/bin/env python3
# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
"""Windows build checks using synthetic archives and the real, unmodified root."""

import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts/windows"))
import build_browser as win  # noqa: E402


def sdk_entries(arch):
    kits = "Windows Kits/10/"
    return [kits + f"Include/{win.SDK}/um/Windows.h",
            kits + f"Lib/{win.SDK}/um/{arch}/kernel32.lib",
            kits + f"bin/SetEnv.{arch}.json",
            kits + "Debuggers/x64/dbghelp.dll",
            "VC/Tools/MSVC/14.0/atlmfc/include/atlbase.h"]


class SdkArchiveTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.folder = Path(temporary.name).resolve()

    def package(self, entries, name="0123456789.zip"):
        archive = self.folder / name
        with zipfile.ZipFile(archive, "w") as bundle:
            for entry in entries:
                bundle.writestr(entry, b"")
        return archive

    def test_accepts_each_architecture_and_backslashes(self):
        for arch in win.ARCHES:
            with self.subTest(arch=arch):
                win.validate_sdk(self.package(sdk_entries(arch)), arch)
                entries = [name.replace("/", "\\") for name in sdk_entries(arch)]
                win.validate_sdk(self.package(entries), arch)

    def test_rejects_unsafe_paths(self):
        for path in ("../evil", "VC/../../evil", "..\\evil", "/evil", "\\evil", "C:\\evil"):
            with self.subTest(path=path):
                archive = self.package(sdk_entries("x64") + [path])
                with self.assertRaisesRegex(win.SetupError, "Unexpected path"):
                    win.validate_sdk(archive, "x64")

    def test_rejects_missing_entries_and_wrong_architecture(self):
        entries = sdk_entries("x64")
        for missing in entries:
            with self.subTest(missing=missing):
                archive = self.package([name for name in entries if name != missing])
                with self.assertRaisesRegex(win.SetupError, "Expected SDK"):
                    win.validate_sdk(archive, "x64")
        with self.assertRaisesRegex(win.SetupError, "Expected SDK"):
            win.validate_sdk(self.package(entries), "arm64")

    def test_sdk_change_invalidates_configuration_and_keeps_zip_local(self):
        checkout = win.WindowsCheckout("x64")
        first = self.package(sdk_entries("x64"))
        checkout.set_sdk(first)
        self.assertEqual(checkout.env["DEPOT_TOOLS_WIN_TOOLCHAIN_BASE_URL"], str(self.folder))
        self.assertEqual(checkout.env[f"GYP_MSVS_HASH_{win.TOOLCHAIN}"], first.stem)
        before = checkout.fingerprint()
        checkout.set_sdk(self.package(sdk_entries("x64"), "123456789a.zip"))
        self.assertNotEqual(before, checkout.fingerprint())
        with self.assertRaisesRegex(win.SetupError, "outside the repository"):
            checkout.set_sdk(win.ROOT / "0123456789.zip")

    def test_rejects_renamed_archive(self):
        with self.assertRaisesRegex(win.SetupError, "original local ZIP"):
            win.validate_sdk(self.package(sdk_entries("x64"), "toolchain.zip"), "x64")


class WindowsCheckoutTest(unittest.TestCase):
    def test_rejects_unknown_architecture(self):
        for arch in ("x86", "ARM64", ""):
            with self.subTest(arch=arch), self.assertRaisesRegex(win.SetupError, "Choose"):
                win.WindowsCheckout(arch)

    def test_local_only_native_targets(self):
        for arch in win.ARCHES:
            with self.subTest(arch=arch):
                checkout = win.WindowsCheckout(arch)
                args = checkout.config_file.read_text().splitlines()
                self.assertIn('target_os = "win"', args)
                self.assertIn(f'target_cpu = "{arch}"', args)
                self.assertIn('use_remoteexec = false', args)
                self.assertIn('is_chrome_branded = false', args)

    def test_ignores_inherited_mac_environment(self):
        inherited = {"CHROMIUM_WORKSPACE": "/tmp/dandy-mac-checkout",
                     "DEPOT_TOOLS_WIN_TOOLCHAIN": "0"}
        with mock.patch.dict(os.environ, inherited):
            for arch in win.ARCHES:
                with self.subTest(arch=arch):
                    checkout = win.WindowsCheckout(arch)
                    self.assertEqual(checkout.workspace, win.ROOT / ".build/windows/chromium")
                    self.assertEqual(checkout.out, f"out/DandyWin{arch}")
                    self.assertNotIn("CHROMIUM_WORKSPACE", checkout.env)
                    self.assertEqual(checkout.env["DEPOT_TOOLS_WIN_TOOLCHAIN"], "1")
            for key, value in inherited.items():
                self.assertEqual(os.environ[key], value)

    def test_windows_patches_stay_out_of_mac_checkout(self):
        mac = win.Checkout(root=win.ROOT, workspace=win.ROOT / ".chromium")
        windows = win.WindowsCheckout("x64")
        extra = sorted((win.ROOT / "patches/windows").glob("*.patch"))
        self.assertTrue(extra)
        self.assertTrue(all(patch.parent == win.ROOT / "patches" for patch in mac.patches))
        self.assertEqual(windows.patches, mac.patches + extra)


if __name__ == "__main__":
    unittest.main()

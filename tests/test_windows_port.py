# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
"""Offline checks. Set LLVM_MINGW to include both Windows targets."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT / "scripts/windows"


class WindowsPortTests(unittest.TestCase):
    def test_profile_directory(self):
        compiler = shutil.which("clang++") or shutil.which("g++")
        self.assertIsNotNone(compiler, "A C++20 compiler is required")
        subprocess.run([compiler, "-std=c++20", "-I", ROOT, "-fsyntax-only",
                        ROOT / "tests/profile_directory_test.cc"], check=True)

    @unittest.skipUnless(os.environ.get("LLVM_MINGW"), "LLVM_MINGW is optional")
    def test_windows_checks(self):
        toolchain = Path(os.environ["LLVM_MINGW"])
        with tempfile.TemporaryDirectory() as tmp:
            for arch, machine in (("x64", "x86_64"), ("arm64", "aarch64")):
                with self.subTest(arch=arch):
                    subprocess.run([sys.executable, TOOLS / "build_checks.py",
                                    "--llvm-mingw", toolchain, "--arch", arch,
                                    "--out", tmp], check=True)
                    files = list((Path(tmp) / arch).glob("*.exe"))
                    self.assertEqual(len(files), 5)
                    for binary in files:
                        info = subprocess.check_output(
                            [toolchain / "bin/llvm-readobj", "--coff-imports", binary],
                            text=True)
                        self.assertIn(f"Arch: {machine}", info.splitlines())
                        for line in info.splitlines():
                            if line.strip().startswith("Name:"):
                                dll = line.split()[-1].lower()
                                self.assertTrue(dll in {"kernel32.dll", "user32.dll"} or
                                                dll.startswith("api-ms-win-crt-"), dll)

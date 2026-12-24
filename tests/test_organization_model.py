"""Compile the production organization core without downloading Chromium."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class OrganizationModelTests(unittest.TestCase):
    def test_organization_contract(self):
        compiler = shutil.which("clang++") or shutil.which("g++")
        self.assertIsNotNone(compiler, "A C++20 compiler is required")
        with tempfile.TemporaryDirectory(prefix="personal-organization-") as directory:
            binary = Path(directory) / "organization_test"
            subprocess.run([compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
                            "-fsanitize=address,undefined", "-g", "-I", str(ROOT),
                            str(ROOT / "personal/organization_model.cc"),
                            str(ROOT / "personal/organization_drop.cc"),
                            str(ROOT / "tests/organization_model_test.cc"),
                            "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

"""Exercise the production sidebar Undo core under ASan/UBSan, offline."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
ROOT = Path(__file__).resolve().parents[1]
class OrganizationUndoTests(unittest.TestCase):
    def test_reversible_organization_contract(self):
        compiler = shutil.which("clang++") or shutil.which("g++")
        self.assertIsNotNone(compiler, "A C++20 compiler is required")
        with tempfile.TemporaryDirectory(prefix="personal-organization-undo-") as directory:
            binary = Path(directory) / "organization_undo_test"
            subprocess.run([compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
                            "-fsanitize=address,undefined", "-g", "-I", str(ROOT),
                            str(ROOT / "personal/organization_model.cc"),
                            str(ROOT / "personal/organization_undo.cc"),
                            str(ROOT / "tests/organization_undo_test.cc"),
                            "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

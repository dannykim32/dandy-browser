# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
import sys
import tempfile
import unittest
from pathlib import Path
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts/windows"))
import regression_kit as kit  # noqa: E402
import stage_msix  # noqa: E402


class WindowsRegression(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        self.output = root / "test kit"
        self.layout = root / "layout"
        self.package = root / "package.msix"
        self.preview = root / "test preview.zip"
        self.identity = dict(Name="Demo.Browser", Publisher="CN=Test",
                             DisplayName="Test", PublisherDisplayName="Example")
        self.version = "1.0.0.0"
        manifest = stage_msix.manifest(stage_msix.store_identity(self.identity), self.version)
        with zipfile.ZipFile(self.package, "w") as archive:
            for name, data in (("Dandy/chrome.exe", b"demo"), ("LICENSE", b"notice"),
                               ("AppxManifest.xml", manifest.encode())):
                path = self.layout / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(data)
                archive.write(path, name)
            for extra in ("AppxBlockMap.xml", "[Content_Types].xml"):
                archive.writestr(extra, b"")
        self.make_preview(b"demo")

    def make_preview(self, runtime):
        with zipfile.ZipFile(self.preview, "w") as archive:
            archive.writestr("Dandy/chrome.exe", runtime)
            archive.writestr("unrelated.txt", "not included")
            for check in kit.CHECKS:
                archive.writestr(f"Checks/x64/{check}_test.exe", check)

    def build(self, sha=None):
        kit.create(self.package, self.layout, self.identity, self.version, kit.digest(self.package),
                   self.preview, sha or kit.digest(self.preview), self.output)

    def test_offline_files_and_launch_digest(self):
        self.build()
        archive = self.output / "kit.zip"
        self.assertIn(kit.digest(archive), (self.output / "run.cmd").read_text())
        with zipfile.ZipFile(archive) as z:
            self.assertEqual(set(z.namelist()), {
                "Dandy/chrome.exe", "LICENSE", "regression.html", "regression.cmd",
                "Checks/Run-Checks.cmd", "Checks/Prepare-Sandbox.cmd",
                *(f"Checks/x64/{name}_test.exe" for name in kit.CHECKS)})
            for marker in (b"DANDY_INITIAL_OK", b"DANDY_RESTART_OK"):
                rendered = b">" + marker + b"</output>"
                self.assertNotIn(rendered, z.read("regression.html"))
                self.assertIn(rendered, z.read("regression.cmd"))
        with self.assertRaisesRegex(ValueError, "new test kit"):
            self.build()

    def test_runtime_must_match_exactly(self):
        for file in (b"Demo", b"demo-extra", b"dem"):
            self.make_preview(file)
            with self.assertRaisesRegex(ValueError, "runtime mismatch"):
                self.build()
            self.assertFalse(self.output.exists())

    def test_reject_incorrect_preview_digest(self):
        with self.assertRaisesRegex(ValueError, "digest mismatch"):
            self.build("0" * 64)
        self.assertFalse(self.output.exists())

    def test_reject_changed_package_layout(self):
        (self.layout / "Dandy/chrome.exe").write_bytes(b"Demo")
        with self.assertRaisesRegex(ValueError, "Payload mismatch"):
            self.build()
        self.assertFalse(self.output.exists())

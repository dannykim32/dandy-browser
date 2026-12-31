# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock
import xml.etree.ElementTree as ET
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts/windows"))
import stage_msix as msix  # noqa: E402


class WindowsPackage(unittest.TestCase):
    def setUp(self):
        self.pin = json.loads((msix.ROOT / "chromium.lock.json").read_text())["chromium"]
        self.members = (set(msix.preview.NOTICES) | {"licenses/credits.html"} |
                        {"Dandy/" + n for n in msix.preview.STANDALONE_REQUIRED | msix.BINARIES} |
                        {"Dandy/" + self.pin["version"] + ".manifest"})

    def test_identity_and_protocol_handling(self):
        identity = ("12345.Dandy", "CN=Test & Co", "Dandy", "A & B")
        doc = ET.fromstring(msix.manifest(identity, "1.2.3.0"))
        item = doc.find("{*}Identity")
        self.assertEqual(item.get("Publisher"), identity[1])
        self.assertEqual(item.get("ProcessorArchitecture"), "x64")
        self.assertEqual(doc.findtext("{*}Properties/{*}PublisherDisplayName"), "A & B")
        self.assertEqual({p.get("Name") for p in doc.findall(".//{*}Protocol")}, {"https", "http"})
        self.assertEqual({p.text for p in doc.findall(".//{*}FileType")}, {".htm", ".html"})
        self.assertEqual([p.get("Name") for p in doc.findall(".//{*}Capability")], ["runFullTrust"])
        for el in doc.findall(".//{*}Protocol") + doc.findall(".//{*}Verb"):
            self.assertEqual(el.get("Parameters"), "--single-argument %1")

    def test_fail_closed_on_bad_store_fields(self):
        for v in ("1.2.3", "1.0.0.1", "0.0.1.0", "1.65536.0.0", "01.0.0.0", "1.0.0.0\n"):
            with self.assertRaises(ValueError):
                msix.manifest(msix.LAB, v)
        for i, value in enumerate(("../dandy", "no certificate", "a\nb", "")):
            fields = list(msix.LAB)
            fields[i] = value
            with self.assertRaises(ValueError):
                msix.manifest(fields, "1.0.0.0")

    def test_store_identity_keeps_lab_and_production_separate(self):
        data = dict(Name="12345.Dandy", Publisher="CN=Example", DisplayName="Dandy",
                    PublisherDisplayName="Example")
        self.assertEqual(msix.store_identity(data), ("12345.Dandy", "CN=Example", "Dandy", "Example"))
        for bad in ({}, dict(data, Name=msix.LAB[0].lower()), dict(data, Publisher=msix.LAB[1]),
                    dict(data, Publisher=None), dict(data, extra="unexpected")):
            with self.assertRaises(ValueError):
                msix.store_identity(bad)

    def test_package_keeps_credits_and_discards_test_kit(self):
        previews = {"Checks/x64/profile_directory_test.exe", "Start-Dandy.cmd", "demo.html",
                    "build.json", "Dandy/dbghelp.dll", "Dandy/elevation_service.exe"}
        self.assertEqual(msix.select_payload(self.members | previews, self.pin["version"]),
                         sorted(self.members))
        for name in self.members:
            with self.assertRaises(ValueError):
                msix.select_payload(self.members - {name}, self.pin["version"])

    def test_reject_mixed_or_unsafe_layout(self):
        for extra in ("Dandy/../../bad.exe", "Dandy/User Data/other.dll", "Dandy/a:bad.exe",
                      "Dandy/base.dll", "Dandy/chrome.exe", "Dandy/CHROME.EXE",
                      "Dandy/unreviewed.dll", "Dandy/locales/other.exe", "Dandy/boot.cmd", "Dandy/r.pdb", r"Dandy/..\x.exe"):
            with self.assertRaises(ValueError):
                msix.select_payload([*self.members, extra], self.pin["version"])

    def test_bad_digest_and_asset_failure_leave_no_partial_output(self):
        with tempfile.TemporaryDirectory() as folder:
            src = Path(folder) / "test.zip"
            dest = Path(folder) / "Layout"
            with zipfile.ZipFile(src, "w") as z:
                for name in self.members:
                    z.writestr(name, b"sample")
                z.writestr("build.json", json.dumps({
                    "arch": "x64", "channel": "unsigned-private-preview",
                    "chromium_version": self.pin["version"],
                    "chromium_revision": self.pin["revision"]}))
            with self.assertRaisesRegex(ValueError, "digest"):
                msix.stage(src, "0"*64, dest, msix.LAB, "1.0.0.0")
            with mock.patch.object(msix.preview, "verify_machines"), \
                    mock.patch.object(msix.subprocess, "run", side_effect=OSError):
                with self.assertRaises(OSError):
                    msix.stage(src, hashlib.sha256(src.read_bytes()).hexdigest(),
                               dest, msix.LAB, "1.0.0.0")
            self.assertFalse(dest.exists())

    def test_returned_store_package_must_match_local_inputs(self):
        import verify_msix

        data = dict(Name="12345.Dandy", Publisher="CN=Example", DisplayName="Dandy",
                    PublisherDisplayName="Example")
        version = "1.0.0.0"
        with tempfile.TemporaryDirectory() as folder:
            layout = Path(folder) / "Layout"
            layout.mkdir()
            xml = msix.manifest(msix.store_identity(data), version)
            (layout / "AppxManifest.xml").write_bytes(xml.encode())
            (layout / "test.txt").write_bytes(b"original")
            package = Path(folder) / "Store.msix"

            def archive(extra=False):
                with zipfile.ZipFile(package, "w") as z:
                    for file in layout.iterdir():
                        z.write(file, file.name)
                    z.writestr("AppxBlockMap.xml", b"")
                    z.writestr("[Content_Types].xml", b"")
                    if extra:
                        z.writestr("unexpected", b"")
                return hashlib.sha256(package.read_bytes()).hexdigest()

            digest = archive()
            self.assertEqual(verify_msix.verify(package, layout, data, version, digest.upper()), 2)
            with self.assertRaisesRegex(ValueError, "digest"):
                verify_msix.verify(package, layout, data, version, "0" * 64)
            with self.assertRaisesRegex(ValueError, "identity"):
                verify_msix.verify(package, layout, dict(data, Name="Other.App"), version, digest)
            (layout / "test.txt").write_bytes(b"modified")
            with self.assertRaisesRegex(ValueError, "Payload"):
                verify_msix.verify(package, layout, data, version, digest)
            with self.assertRaisesRegex(ValueError, "entries"):
                verify_msix.verify(package, layout, data, version, archive(extra=True))

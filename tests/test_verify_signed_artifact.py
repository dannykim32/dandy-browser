from pathlib import Path
import hashlib
import json
import stat
import sys
import tempfile
import unittest
import zipfile
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import verify_signed_artifact as verifier


SOURCE = "a" * 40
TEAM = "ABC1234567"
CHROMIUM = json.loads((verifier.ROOT / "chromium.lock.json").read_text())["chromium"]
VERSION = CHROMIUM["version"]
APP = "Dandy.app"


def release_record(archive):
    with archive.open("rb") as stream:
        digest = hashlib.file_digest(stream, "sha256").hexdigest()
    return {
        "archive": archive.name, "sha256": digest,
        "source_commit": SOURCE, "chromium_revision": CHROMIUM["revision"],
        "version": VERSION, "bundle_id": verifier.BUNDLE_ID,
        "signed": True, "notarized": True, "sealed": True,
        "signing_identity": f"Developer ID Application: Personal Name ({TEAM})",
        "notarization_id": "accepted-by-apple",
    }


class SignedArtifactTests(unittest.TestCase):
    def make_archive(self, directory):
        archive = Path(directory) / f"Dandy-Browser-{VERSION}-{SOURCE[:12]}-mac-arm64.zip"
        with zipfile.ZipFile(archive, "w") as packed:
            packed.writestr(APP + "/Contents/Info.plist", b"plist")
            packed.writestr(APP + "/Contents/MacOS/Dandy", b"binary")
        return archive

    def test_matching_source_team_and_receipts_pass_preflight(self):
        with tempfile.TemporaryDirectory() as directory:
            archive = self.make_archive(directory)
            record = release_record(archive)
            checksums = f"{record['sha256']}  {archive.name}\n"
            self.assertEqual(verifier.validate_record(record, checksums, archive, SOURCE, TEAM),
                             record["sha256"])
            verifier.preflight_archive(archive)

    def test_mismatched_source_team_or_checksum_stops_before_extraction(self):
        with tempfile.TemporaryDirectory() as directory:
            archive = self.make_archive(directory)
            record = release_record(archive)
            checksums = f"{record['sha256']}  {archive.name}\n"
            with self.assertRaisesRegex(verifier.SetupError, "source/version"):
                verifier.validate_record(record, checksums, archive, "b" * 40, TEAM)
            with self.assertRaisesRegex(verifier.SetupError, "signing team"):
                verifier.validate_record(record, checksums, archive, SOURCE, "ZZZ1234567")
            with self.assertRaisesRegex(verifier.SetupError, "SHA256SUMS"):
                verifier.validate_record(record, "0" * 64 + f"  {archive.name}\n",
                                         archive, SOURCE, TEAM)
            record["sealed"] = False
            with mock.patch.object(verifier, "run") as extraction:
                with self.assertRaisesRegex(verifier.SetupError, "not signed"):
                    verifier.verify_artifact(archive, self.write(directory, "checksums", checksums),
                                             self.write(directory, "record.json", json.dumps(record)),
                                             SOURCE, TEAM)
                extraction.assert_not_called()

    def test_rejects_archive_traversal_and_escaping_link(self):
        with tempfile.TemporaryDirectory() as directory:
            archive = self.make_archive(directory)
            with zipfile.ZipFile(archive, "a") as packed:
                packed.writestr("../outside.txt", b"bad")
            with self.assertRaisesRegex(verifier.SetupError, "Unsafe"):
                verifier.preflight_archive(archive)

            archive = Path(directory) / "link.zip"
            with zipfile.ZipFile(archive, "w") as packed:
                packed.writestr(APP + "/Contents/Info.plist", b"plist")
                packed.writestr(APP + "/Contents/MacOS/Dandy", b"binary")
                link = zipfile.ZipInfo(APP + "/Contents/Frameworks/escape")
                link.create_system = 3
                link.external_attr = (stat.S_IFLNK | 0o777) << 16
                packed.writestr(link, b"../../../../outside")
            with self.assertRaisesRegex(verifier.SetupError, "symlink escapes"):
                verifier.preflight_archive(archive)

    def test_signed_embedded_provenance_must_match_receipt(self):
        with tempfile.TemporaryDirectory() as directory:
            app = Path(directory) / APP
            resource = app / "Contents/Resources"
            resource.mkdir(parents=True)
            record = {
                "source_commit": SOURCE,
                "chromium_revision": "b" * 40,
                "build_input_digest": "c" * 64,
                "compiled_bundle_sha256": "d" * 64,
            }
            embedded = {
                "source_commit": SOURCE,
                "chromium_revision": "b" * 40,
                "input_digest": "c" * 64,
                "bundle_sha256": "d" * 64,
                "source_dirty": False,
                "configuration": "distribution",
            }
            self.write(resource, "personal-build.json", json.dumps(embedded))
            verifier.verify_embedded_build(app, record)
            embedded["source_commit"] = "e" * 40
            self.write(resource, "personal-build.json", json.dumps(embedded))
            with self.assertRaisesRegex(verifier.SetupError, "provenance differs"):
                verifier.verify_embedded_build(app, record)

    @staticmethod
    def write(directory, name, content):
        path = Path(directory) / name
        path.write_text(content)
        return path


if __name__ == "__main__":
    unittest.main()

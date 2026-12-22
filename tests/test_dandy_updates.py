# Copyright 2026 Personal Chromium Authors.
# SPDX-License-Identifier: MPL-2.0
import base64
import os
from pathlib import Path
import plistlib
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import dandy_updates as updates
from chromium import BUNDLE_ID


class UpdateTests(unittest.TestCase):
    def test_bad_sdk_is_rejected_before_extraction(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "download"
            path.write_bytes(b"wrong distribution")
            with mock.patch("subprocess.run") as run:
                with self.assertRaisesRegex(ValueError, "digest"):
                    updates.unpack(path, path.parent)
                run.assert_not_called()

    def test_only_bootstrap_can_create_the_signing_identity(self):
        public = base64.b64encode(bytes(32)).decode()
        with mock.patch("subprocess.run") as create, \
                mock.patch("subprocess.check_output", return_value=public) as read:
            self.assertEqual(updates.key(Path("bin")), public)
            create.assert_not_called()
            self.assertIn("-p", read.call_args.args[0])
            updates.key(Path("bin"), bootstrap=True)
            create.assert_called_once()
            self.assertIn(updates.ACCOUNT, create.call_args.args[0])

    def test_validate_feed_against_release(self):
        metadata = {"build": "8154.113.3"}
        url = "https://github.com/example/app/releases/download/3/app.zip"
        signature = base64.b64encode(bytes(64)).decode()
        with tempfile.TemporaryDirectory() as directory:
            feed = Path(directory) / "beta.xml"
            archive = Path(directory) / "app.zip"
            archive.write_bytes(b"fixture")
            xml = f"""<rss xmlns:sparkle="{updates.NS[1:-1]}"><channel>
              <sparkle:bundleIdentifier>{BUNDLE_ID}</sparkle:bundleIdentifier>
              <item><sparkle:version>8154.113.3</sparkle:version>
              <enclosure url="{url}" length="7" sparkle:edSignature="{signature}" />
              </item></channel></rss>"""
            feed.write_text(xml)
            self.assertEqual(updates.validate_feed(feed, metadata, BUNDLE_ID, archive, url),
                             signature)
            for original, replacement in ((BUNDLE_ID, "wrong.app"), (url, "https://other.invalid"),
                                          ('length="7"', 'length="6"'), (signature, "bad"),
                                          ("8154.113.3", "8154.113.2"), ("</item>", "</item><item/>")):
                with self.subTest(original=original):
                    feed.write_text(xml.replace(original, replacement))
                    with self.assertRaises(ValueError):
                        updates.validate_feed(feed, metadata, BUNDLE_ID, archive, url)

    @unittest.skipUnless(sys.platform == "darwin" and os.getenv("DANDY_SPARKLE_ARCHIVE"),
                         "Set DANDY_SPARKLE_ARCHIVE on macOS to test the signed feed")
    def test_real_signed_feed_and_archive(self):
        # Use an ephemeral key in a private temporary directory. No Keychain,
        # network, installed app, browser profile or Developer ID required.
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            sdk = Path(os.environ["DANDY_SPARKLE_ARCHIVE"])
            app = root / "Dandy.app"
            for name in ("Frameworks", "MacOS", "Resources"):
                (app / "Contents" / name).mkdir(parents=True)
            shutil.copy("/usr/bin/true", app / "Contents/MacOS/Dandy")
            info = app / "Contents/Info.plist"
            info.write_bytes(plistlib.dumps(dict(
                CFBundleIdentifier=BUNDLE_ID, CFBundleVersion="8154.113",
                CFBundleShortVersionString="159.0.8154.113",
                CFBundleName="Dandy", CFBundleExecutable="Dandy",
                CFBundlePackageType="APPL", LSMinimumSystemVersion="13.0")))
            metadata = updates.stage(app, sdk, 3)
            self.assertEqual(metadata["build"], "8154.113.3")
            private = root / "test.key"
            public = subprocess.check_output(["xcrun", "swift", "-e", """
import CryptoKit
import Foundation
let k = Curve25519.Signing.PrivateKey()
try k.rawRepresentation.base64EncodedData().write(to: URL(fileURLWithPath: CommandLine.arguments[1]))
print(k.publicKey.rawRepresentation.base64EncodedString())
""", private], text=True).strip()
            config = plistlib.loads(info.read_bytes())
            for flag in ("SUVerifyUpdateBeforeExtraction", "SURequireSignedFeed",
                         "SURequireFeedBundleIdentifier", "SUAutomaticallyUpdate"):
                self.assertTrue(config[flag])
            config["SUPublicEDKey"] = public
            info.write_bytes(plistlib.dumps(config))
            metadata["public_key"] = public
            updates.verify_configuration(app, metadata)
            with self.assertRaises(ValueError):
                updates.verify_configuration(app, dict(metadata, build="8154.113.4"))
            framework = app / updates.FRAMEWORK
            for component in (framework / "Versions/B/Autoupdate",
                              framework / "Versions/B/Updater.app", framework, app):
                subprocess.run(["codesign", "-f", "-s", "-", component], check=True)
            subprocess.run(["codesign", "--verify", "--strict", "--deep", app], check=True)
            archive = root / "Dandy.zip"
            subprocess.run(["ditto", "-c", "-k", "--keepParent", app, archive], check=True)
            tools = updates.unpack(sdk, root)
            output = root / "archives"
            output.mkdir()
            args = ["--ed-key-file", private]
            feed = updates.generate_feed(tools, archive, metadata, BUNDLE_ID, output, args)
            signature = updates.validate_feed(feed, metadata, BUNDLE_ID, archive,
                updates.RELEASES + "/v0.1.0-beta.3/Dandy.zip")
            feed.write_bytes(feed.read_bytes().replace(b"8154.113.3", b"8154.113.4"))
            with archive.open("ab") as stream:
                stream.write(b"changed")
            for file, extra in [(feed, []), (archive, [signature])]:
                result = subprocess.run([tools / "sign_update", *args, "--verify", file, *extra],
                                        capture_output=True)
                self.assertNotEqual(result.returncode, 0, file)

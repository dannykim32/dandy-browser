import argparse
from pathlib import Path
import plistlib
import sys
import tempfile
import types
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import release
from provenance import IntegrityError, bundle_digest


class ReleaseTests(unittest.TestCase):
    def test_rejects_foreign_app_identity(self):
        with tempfile.TemporaryDirectory() as directory:
            bundle = Path(directory) / "Foreign.app"
            (bundle / "Contents").mkdir(parents=True)
            (bundle / "Contents/Info.plist").write_bytes(plistlib.dumps({
                "CFBundleIdentifier": "com.example.foreign",
                "CrProductDirName": release.DATA_DIRECTORY,
            }))
            with self.assertRaisesRegex(release.SetupError, "identity"):
                release.inspect_bundle(bundle)

    def test_rejects_escaping_symlink_before_packaging(self):
        with tempfile.TemporaryDirectory() as directory:
            bundle = Path(directory) / "Dandy.app"
            (bundle / "Contents").mkdir(parents=True)
            (bundle / "Contents/Info.plist").write_bytes(plistlib.dumps({
                "CFBundleIdentifier": release.BUNDLE_ID,
                "CrProductDirName": release.DATA_DIRECTORY,
            }))
            (bundle / "Contents/escape").symlink_to(Path(directory))
            with self.assertRaisesRegex(release.SetupError, "symlink escapes"):
                release.inspect_bundle(bundle)

    def test_universal_headers_are_not_dependencies_but_both_slices_are_checked(self):
        with tempfile.TemporaryDirectory() as directory:
            app = Path(directory) / "Dandy.app"
            contents = app / "Contents"
            contents.mkdir(parents=True)
            (contents / "Info.plist").write_bytes(plistlib.dumps({
                "CFBundleIdentifier": release.BUNDLE_ID,
                "CrProductDirName": release.DATA_DIRECTORY,
                "CFBundleShortVersionString": "1.0",
            }))
            for name in ("Dandy", "Sparkle"):
                (contents / name).write_bytes(bytes.fromhex("cafebabe"))
            dep = "/usr/lib/libSystem.B.dylib"

            def otool(command, mode, path, **kwargs):
                if mode == "-l":
                    return ""
                return (f"{path} (architecture x86_64):\n\t/usr/lib/libobjc.A.dylib\n"
                        f"{path} (architecture arm64):\n\t{dep} (compatibility version 1.0.0)\n")

            with mock.patch.object(release, "run", side_effect=otool):
                self.assertEqual(release.inspect_bundle(app)["mach_o_count"], 2)
                dep = "/tmp/foreign.dylib"
                with self.assertRaisesRegex(release.SetupError, "Non-system"):
                    release.inspect_bundle(app)

    def test_no_archive_before_notarization(self):
        with mock.patch.object(release, "run") as command:
            with self.assertRaisesRegex(release.SetupError, "Notarize"):
                release.seal_release(argparse.Namespace(), {"notarized": False})
            command.assert_not_called()

    def test_sealed_archive_identifies_the_source_cut(self):
        with tempfile.TemporaryDirectory() as directory:
            stage = Path(directory)
            app = stage / "signed" / (release.APP_NAME + ".app")
            app.mkdir(parents=True)
            commit = "a" * 40
            record = {"notarized": True, "version": "158.0.8127.37",
                      "source_commit": commit}
            args = argparse.Namespace(stage=stage)

            def fake_run(*command, **kwargs):
                if command[0] == "ditto":
                    Path(command[-1]).write_bytes(b"signed archive")
                return ""

            with (mock.patch.object(release, "run", side_effect=fake_run),
                  mock.patch.object(release, "inspect_bundle", return_value={"version": record["version"]}),
                  mock.patch.object(release, "verify_signed")):
                release.seal_release(args, record)
            expected = f"Dandy-Browser-158.0.8127.37-{commit[:12]}-mac-arm64.zip"
            self.assertEqual(record["archive"], expected)
            self.assertTrue((stage / expected).is_file())
            self.assertIn(expected, (stage / "SHA256SUMS").read_text())

    def test_seal_rejects_invalid_source_commit(self):
        with tempfile.TemporaryDirectory() as directory:
            stage = Path(directory)
            app = stage / "signed" / (release.APP_NAME + ".app")
            app.mkdir(parents=True)
            args = argparse.Namespace(stage=stage)
            for bad in (None, "../../escape", "A" * 40):
                with self.subTest(source_commit=bad):
                    record = {"notarized": True, "version": "158.0.8127.37",
                              "source_commit": bad}
                    with (mock.patch.object(release, "run"),
                          mock.patch.object(release, "inspect_bundle"),
                          mock.patch.object(release, "verify_signed")):
                        with self.assertRaisesRegex(release.SetupError, "source commit"):
                            release.seal_release(args, record)
                    self.assertFalse(list(stage.glob("*.zip")))

    def test_seal_rejects_changed_app_version(self):
        with tempfile.TemporaryDirectory() as directory:
            stage = Path(directory)
            args = argparse.Namespace(stage=stage)
            record = {"notarized": True, "version": "158.0.8127.37",
                      "source_commit": "a" * 40}
            with (mock.patch.object(release, "inspect_bundle", return_value={"version": "159.0.8154.13"}),
                  mock.patch.object(release, "run") as command):
                with self.assertRaisesRegex(release.SetupError, "Signed app version"):
                    release.seal_release(args, record)
                command.assert_not_called()

    def test_no_notarization_before_signing(self):
        with mock.patch.object(release, "run") as command:
            with self.assertRaisesRegex(release.SetupError, "Sign before"):
                release.notarize_release(argparse.Namespace(), {"signed": False})
            command.assert_not_called()

    def test_development_or_adhoc_identity_cannot_sign_release(self):
        for identity in ("-", "Apple Development: Example (TEST)"):
            with self.subTest(identity=identity):
                args = argparse.Namespace(identity=identity)
                with mock.patch.object(release, "run", return_value='1) 0123456789012345678901234567890123456789 "Apple Development: Example (TEST)"'):
                    with self.assertRaisesRegex(release.SetupError, "Developer ID Application"):
                        release.sign_release(args, {"signed": False})

    def test_signer_receives_its_own_configuration(self):
        # Exercise the actual release adapter against the upstream two-argument
        # Invoker contract without running codesign or accessing a real key.
        received = []
        signed = []
        staple = object()

        class UpstreamConfig:
            version = "158.0.8127.37"
            base_bundle_id = release.BUNDLE_ID
            app_product = "Dandy"

            def __init__(self, identity, notarize, invoker):
                self.identity = identity
                self.notarize = notarize
                self.invoker = invoker(self)

        class UpstreamInvoker:
            def __init__(self, args, config):
                received.append((args, config))

        async def sign_chrome(paths, config, sign_framework=False):
            signed.append((paths, config, sign_framework))
            if len(signed) == 1:
                (Path(paths[1]) / "partial").write_text("failed signing attempt")
                raise RuntimeError("temporary signer failure")

        upstream = types.ModuleType("signing")
        upstream.chromium_config = types.SimpleNamespace(
            ChromiumCodeSignConfig=UpstreamConfig)
        upstream.standard_invoker = types.SimpleNamespace(Invoker=UpstreamInvoker)
        upstream.model = types.SimpleNamespace(
            NotarizeAndStapleLevel=types.SimpleNamespace(STAPLE=staple),
            Paths=lambda *paths: paths)
        upstream.parts = types.SimpleNamespace(
            get_parts=lambda config: {}, sign_chrome=sign_chrome)
        identity = "0123456789012345678901234567890123456789"
        with tempfile.TemporaryDirectory() as directory:
            stage = Path(directory)
            (stage / "unsigned" / (release.APP_NAME + " Packaging")).mkdir(parents=True)
            args = argparse.Namespace(stage=stage, identity=identity)
            record = {"signed": False, "version": UpstreamConfig.version,
                      "packaging_sha256": bundle_digest(stage / "unsigned" / (release.APP_NAME + " Packaging"))}
            with (mock.patch.dict(sys.modules, {"signing": upstream}),
                  mock.patch.object(sys, "path", sys.path.copy()),
                  mock.patch.object(release, "verify_unsigned"),
                  mock.patch.object(release, "verify_signed") as verify,
                  mock.patch.object(release, "save"),
                  mock.patch.object(release, "run", return_value=(
                      f'1) {identity} "Developer ID Application: Example (TEST)"'))):
                with self.assertRaisesRegex(RuntimeError, "temporary signer failure"):
                    release.sign_release(args, record)
                self.assertFalse((stage / "signed").exists())
                self.assertFalse(list(stage.glob(".signing-*")))
                self.assertFalse(record["signed"])
                # A partial output from an older CLI version is preserved on
                # retry instead of blocking the newly verified signed bundle.
                (stage / "signed").mkdir()
                (stage / "signed" / "old").write_text("previous attempt")
                release.sign_release(args, record)
            self.assertEqual(len(received), 2)
            self.assertEqual(len(signed), 2)
            options, config = received[1]
            self.assertIs(config, signed[1][1])
            self.assertEqual(options.notary_arg, [])
            self.assertEqual(config.identity, identity)
            self.assertIs(config.notarize, staple)
            self.assertFalse(config.run_spctl_assess)
            self.assertTrue(signed[1][2])
            verify.assert_called_once()
            self.assertEqual(verify.call_args.args[0].name,
                             release.APP_NAME + ".app")
            self.assertTrue(record["signed"])
            self.assertTrue((stage / "signed").is_dir())
            self.assertEqual((stage / "signed.failed-1" / "old").read_text(),
                             "previous attempt")
            self.assertFalse(list(stage.glob(".signing-*")))

    def test_existing_stage_is_preserved(self):
        with tempfile.TemporaryDirectory() as directory:
            stage = Path(directory)
            marker = stage / "original"
            marker.write_text("keep")
            with self.assertRaisesRegex(release.SetupError, "existing stages"):
                release.stage_release(argparse.Namespace(stage=stage))
            self.assertEqual(marker.read_text(), "keep")

    def test_failed_python_imports_preserve_verified_helpers_for_retry(self):
        identity = "0123456789012345678901234567890123456789"
        with tempfile.TemporaryDirectory() as directory:
            stage = Path(directory)
            app = stage / "unsigned" / (release.APP_NAME + ".app")
            helpers = stage / "unsigned" / (release.APP_NAME + " Packaging")
            app.mkdir(parents=True)
            (helpers / "signing").mkdir(parents=True)
            (helpers / "signing/__init__.py").write_text(
                "from pathlib import Path\n"
                "Path(__file__).with_suffix('.imported').touch()\n"
                "raise RuntimeError('simulated signing import failure')\n")
            record = {"signed": False, "staged_bundle_sha256": bundle_digest(app),
                      "packaging_sha256": bundle_digest(helpers)}
            args = argparse.Namespace(stage=stage, identity=identity)
            listing = f'1) {identity} "Developer ID Application: Example (TEST)"'
            with mock.patch.object(release, "run", return_value=listing):
                for _ in range(2):
                    with self.assertRaisesRegex(RuntimeError, "simulated signing import failure"):
                        release.sign_release(args, record)
                    release.verify_unsigned(stage, record)
            self.assertFalse(list(helpers.rglob("__pycache__")))
            self.assertFalse(list(stage.glob(".signing-*")))

    def test_stale_phishing_snapshot_stops_release_before_copy(self):
        with tempfile.TemporaryDirectory() as directory:
            args = argparse.Namespace(stage=Path(directory) / "stage", bundle=Path(directory) / "Browser.app")
            with mock.patch.object(release, "run", return_value=""), \
                    mock.patch.object(release, "verify_build_record"), \
                    mock.patch("site_protection.verify_snapshot", side_effect=ValueError("stale list")):
                with self.assertRaisesRegex(release.SetupError, "stale list"):
                    release.stage_release(args)
            self.assertFalse(args.stage.exists())

    def test_half_filled_list_channel_stops_release_before_copy(self):
        with tempfile.TemporaryDirectory() as directory:
            args = argparse.Namespace(stage=Path(directory) / "stage", bundle=Path(directory) / "Browser.app")
            with mock.patch.object(release, "run", return_value=""), \
                    mock.patch.object(release, "verify_build_record"), \
                    mock.patch("site_protection.verify_snapshot"), \
                    mock.patch("site_protection_feed.channel", side_effect=ValueError("no keys")):
                with self.assertRaisesRegex(release.SetupError, "no keys"):
                    release.stage_release(args)
            self.assertFalse(args.stage.exists())

    def test_staging_refuses_unrecorded_build_before_creating_output(self):
        with tempfile.TemporaryDirectory() as directory:
            stage = Path(directory) / "release"
            args = argparse.Namespace(stage=stage, bundle=Path(directory) / "Browser.app")
            with mock.patch.object(release, "run", return_value=""):
                with self.assertRaisesRegex(IntegrityError, "Missing build provenance"):
                    release.stage_release(args)
            self.assertFalse(stage.exists())

    def test_update_kit_includes_sdk_without_using_signing_keys(self):
        with tempfile.TemporaryDirectory() as directory:
            stage = Path(directory)
            (stage / "unsigned").mkdir()
            (stage / release.dandy_updates.ARCHIVE).write_bytes(b"test sdk")
            record = {"signed": False, "updates": {"beta": 3}}
            release.save(stage, record)
            with (mock.patch.object(release, "verify_unsigned"),
                  mock.patch.object(release, "run", side_effect=lambda *cmd: Path(cmd[-1]).touch()),
                  mock.patch.object(release.dandy_updates, "seal") as seal):
                release.signing_kit(argparse.Namespace(stage=stage), record)
                seal.assert_not_called()
            kit = stage / "signing-kit"
            self.assertEqual((kit / release.dandy_updates.ARCHIVE).read_bytes(), b"test sdk")
            self.assertTrue((kit / "scripts/dandy_updates.py").is_file())
            self.assertFalse((stage / "beta.xml").exists())

    def test_signing_inputs_and_kit_refuse_stage_drift(self):
        with tempfile.TemporaryDirectory() as directory:
            stage = Path(directory)
            record = {"signed": False}
            for name, key in ((release.APP_NAME + ".app", "staged_bundle_sha256"),
                              (release.APP_NAME + " Packaging", "packaging_sha256")):
                path = stage / "unsigned" / name
                path.mkdir(parents=True)
                (path / "original").write_text("immutable input")
                record[key] = bundle_digest(path)
            release.verify_unsigned(stage, record)
            app = stage / "unsigned" / (release.APP_NAME + ".app")
            (app / "original").write_text("changed after staging")
            with self.assertRaisesRegex(release.SetupError, "inputs changed"):
                release.verify_unsigned(stage, record)
            with self.assertRaisesRegex(release.SetupError, "inputs changed"):
                release.signing_kit(argparse.Namespace(stage=stage), record)
            self.assertFalse((stage / "signing-kit").exists())


if __name__ == "__main__":
    unittest.main()

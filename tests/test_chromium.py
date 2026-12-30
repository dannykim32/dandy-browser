"""Exercise checkout safety with temporary Git repositories, without network access."""

import difflib
import importlib.util
import json
from pathlib import Path
import plistlib
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch


sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
spec = importlib.util.spec_from_file_location("chromium", Path(__file__).resolve().parents[1] / "scripts/chromium.py")
chromium = importlib.util.module_from_spec(spec)
spec.loader.exec_module(chromium)


class CheckoutTests(unittest.TestCase):
    def test_release_connector_embeds_only_bundled_guides_and_label_hints(self):
        with tempfile.TemporaryDirectory() as scratch:
            app = Path(scratch) / "Dandy.app"
            resources = app / "Contents/Resources"
            resources.mkdir(parents=True)
            strings = Path(scratch) / "chrome/app/settings_strings.grdp"
            strings.parent.mkdir(parents=True)
            strings.write_text('<grit-part><message name="IDS_SETTINGS_EXAMPLE">Example setting</message>'
                               '<message name="IDS_SETTINGS_ARIA_LABEL">Ignore me</message></grit-part>')
            chromium.install_model_client_resources(chromium.ROOT, app, Path(scratch))
            scope = {"__name__": "test_adapter"}
            exec((resources / "personal_model_bridge_mcp.py").read_text(), scope)
            self.assertEqual(scope["SETTINGS_TERMS"], ["Example setting"])
            self.assertIn("BROWSER_HELP.md", scope["HELP_DOCUMENTS"])
            self.assertFalse(any(name.startswith("BETA_") for name in scope["HELP_DOCUMENTS"]))
            self.assertNotIn("STATUS.md", scope["HELP_DOCUMENTS"])
            for query, hint in (("How do I find a tab in Dandy?", "⇧⌘A"),
                                ("Where are my downloads?", "⇧⌘J"),
                                ("find tabs", "⇧⌘A"),
                                ("find settings", "⌘,"),
                                ("connect Claude Code", "Model access"),
                                ("search open tabs", "⇧⌘A"),
                                ("split tabs", "⌥Return"),
                                ("How do I open a new window?", "⌘N"),
                                ("Change my space color", "Space color"),
                                ("Does Dandy have Safe Browsing?", "off by default"),
                                ("Does Dandy scan downloads?", "no live download verdicts"),
                                ("How do I check for updates?", "About Dandy"),
                                ("Report a problem", "GitHub"),
                                ("What does Safe Browsing send?", "hash prefixes"),
                                ("Can an assistant browse Incognito?", "cannot use Incognito"),
                                ("How do I get started?", "tour"),
                                ("Python for model access", "3.9")):
                matches = scope["guide_result"]("search_help", {"query": query})["matches"]
                self.assertIn(hint, matches[0]["text"], query)
                self.assertNotIn("remains unconfigured", str(matches))

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="chromium-test-")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name) / "project"
        self.src = self.root / ".chromium/src"
        self.src.mkdir(parents=True)
        (self.root / "config").mkdir()
        (self.root / "patches").mkdir()
        (self.root / "config/mac-arm64.gn").write_text('target_cpu = "arm64"\n')
        self.original = "upstream identity\n"
        (self.src / "identity.txt").write_text(self.original)
        self.git("init", "-b", "main")
        self.git("add", "identity.txt")
        self.git("-c", "user.name=Fixture", "-c", "user.email=fixture@example.invalid", "-c", "commit.gpgsign=false", "commit", "-m", "baseline")
        self.revision = self.git("rev-parse", "HEAD").strip()
        self.git("remote", "add", "origin", "https://example.invalid/chromium.git")
        self.lock = {"chromium": {"url": "https://example.invalid/chromium.git", "revision": self.revision, "version": "1.0"},
                     "depot_tools": {"url": "https://example.invalid/tools.git", "revision": "a" * 40}}
        (self.root / "chromium.lock.json").write_text(json.dumps(self.lock))
        diff = "".join(difflib.unified_diff(self.original.splitlines(True), ["personal identity\n"], fromfile="a/identity.txt", tofile="b/identity.txt"))
        (self.root / "patches/0001.patch").write_text(diff)
        self.checkout = chromium.Checkout(self.root, self.root / ".chromium")
        (self.checkout.workspace / ".synced-revision").write_text(self.revision + "\n")

    def git(self, *args):
        return subprocess.run(["git", "-C", str(self.src), *args], check=True, capture_output=True, text=True).stdout

    def test_doctor_checks_the_mac_sdk_arm64_link_and_metal_toolchain(self):
        with patch.object(chromium.platform, "system", return_value="Darwin"), \
                patch.object(chromium.platform, "machine", return_value="arm64"), \
                patch.object(chromium, "run", return_value="OK\n") as tool:
            self.assertTrue(self.checkout.doctor())
            commands = [call.args for call in tool.call_args_list]
            self.assertIn(("xcodebuild", "-license", "check"), commands)
            link = commands[-3]
            self.assertEqual(commands[-2][:5], ("xcrun", "--sdk", "macosx", "metal", "-c"))
            self.assertEqual(commands[-1][:4], ("xcrun", "--sdk", "macosx", "metallib"))
            self.assertEqual(link[:6], ("xcrun", "--sdk", "macosx", "clang", "-arch", "arm64"))
            self.assertIn("AppKit", link)
            self.assertFalse(Path(link[-1]).parent.exists())

            tool.side_effect = ["Xcode\n", "SDK\n",
                                subprocess.CalledProcessError(69, "xcodebuild", stderr="license pending")]
            self.assertFalse(self.checkout.doctor())
            tool.side_effect = ["Xcode\n", "SDK\n", "",
                                subprocess.CalledProcessError(1, "clang", stderr="missing macOS SDK")]
            self.assertFalse(self.checkout.doctor())
            tool.side_effect = ["Xcode\n", "SDK\n", "", "",
                                subprocess.CalledProcessError(1, "metal", stderr="missing toolchain")]
            self.assertFalse(self.checkout.doctor())

    def test_patch_applies_once_and_keeps_upstream_commit(self):
        self.checkout.apply_patches()
        self.checkout.apply_patches()
        self.assertEqual((self.src / "identity.txt").read_text(), "personal identity\n")
        self.assertEqual(self.git("rev-parse", "HEAD").strip(), self.revision)

    def test_patch_series_can_extend_an_already_configured_checkout(self):
        self.checkout.apply_patches()
        extra = self.root / "patches/0002.patch"
        extra.write_text("--- /dev/null\n+++ b/sidebar.txt\n@@ -0,0 +1 @@\n+sidebar integration\n")
        self.checkout.patches.append(extra)
        self.checkout.apply_patches()
        self.checkout.apply_patches()
        self.assertEqual((self.src / "sidebar.txt").read_text(), "sidebar integration\n")
        self.assertEqual((self.src / "identity.txt").read_text(), "personal identity\n")

    def test_build_verifies_overlapping_patches_as_one_series(self):
        self.checkout.apply_patches()
        extra = self.root / "patches/0002.patch"
        extra.write_text("--- a/identity.txt\n+++ b/identity.txt\n@@ -1 +1 @@\n-personal identity\n+workspace identity\n")
        self.checkout.patches.append(extra)
        self.checkout.apply_patches()
        self.checkout.verify_patches()
        self.assertEqual((self.src / "identity.txt").read_text(), "workspace identity\n")

    def test_pinned_tools_bootstrap_before_wrappers_run(self):
        depot = self.checkout.depot
        depot.mkdir(parents=True)
        (depot / ".gitignore").write_text("python3_bin_reldir.txt\n")
        bootstrap = depot / "ensure_bootstrap"
        bootstrap.write_text(
            '#!/bin/sh\nset -e\n'
            'test "$DEPOT_TOOLS_UPDATE" = 0\n'
            'printf "bootstrap-python/bin\\n" > "${0%/*}/python3_bin_reldir.txt"\n'
        )
        wrapper = depot / "gn"
        wrapper.write_text('#!/bin/sh\ntest -s "${0%/*}/python3_bin_reldir.txt"\n')
        bootstrap.chmod(0o755)
        wrapper.chmod(0o755)
        def depot_git(*args):
            return subprocess.run(["git", "-C", str(depot), *args], check=True, capture_output=True, text=True).stdout
        depot_git("init", "-b", "main")
        depot_git("add", ".")
        depot_git("-c", "user.name=Fixture", "-c", "user.email=fixture@example.invalid",
                  "-c", "commit.gpgsign=false", "commit", "-m", "pinned tools")
        depot_git("remote", "add", "origin", self.lock["depot_tools"]["url"])
        revision = depot_git("rev-parse", "HEAD").strip()
        self.checkout.lock["depot_tools"]["revision"] = revision
        self.checkout.ensure_tools()
        subprocess.run([str(wrapper)], check=True)
        self.assertEqual(depot_git("rev-parse", "HEAD").strip(), revision)

    def test_patch_conflict_leaves_every_file_untouched(self):
        bad = self.root / "patches/0002.patch"
        bad.write_text("--- a/missing.txt\n+++ b/missing.txt\n@@ -1 +1 @@\n-no\n+yes\n")
        self.checkout.patches.append(bad)
        with self.assertRaises(subprocess.CalledProcessError):
            self.checkout.apply_patches()
        self.assertEqual((self.src / "identity.txt").read_text(), self.original)
        self.assertEqual(self.git("status", "--porcelain"), "")

    def test_local_edits_are_preserved_when_applying(self):
        (self.src / "identity.txt").write_text("uncommitted work\n")
        with self.assertRaisesRegex(chromium.SetupError, "Local changes"):
            self.checkout.apply_patches()
        self.assertEqual((self.src / "identity.txt").read_text(), "uncommitted work\n")

    def test_fetch_refuses_local_changes_before_tools_or_network(self):
        (self.src / "notes.txt").write_text("keep this")
        with patch.object(chromium.platform, "system", return_value="Darwin"), \
                patch.object(chromium.platform, "machine", return_value="arm64"), \
                patch.object(self.checkout, "ensure_tools") as tools:
            with self.assertRaisesRegex(chromium.SetupError, "Local changes"):
                self.checkout.fetch()
            tools.assert_not_called()
        self.assertEqual((self.src / "notes.txt").read_text(), "keep this")

    def test_wrong_revision_is_rejected(self):
        self.checkout.lock["chromium"]["revision"] = "0" * 40
        with self.assertRaisesRegex(chromium.SetupError, "revision"):
            self.checkout.apply_patches()
        self.assertEqual((self.src / "identity.txt").read_text(), self.original)

    def test_missing_sync_stamp_prevents_patch_application(self):
        (self.checkout.workspace / ".synced-revision").unlink()
        with self.assertRaisesRegex(chromium.SetupError, "sync is incomplete"):
            self.checkout.apply_patches()

    def test_interrupted_sync_invalidates_previous_success(self):
        with patch.object(chromium.platform, "system", return_value="Darwin"), \
                patch.object(chromium.platform, "machine", return_value="arm64"), \
                patch.object(self.checkout, "ensure_tools"), \
                patch.object(self.checkout, "tool", side_effect=subprocess.CalledProcessError(1, "gclient")):
            with self.assertRaises(subprocess.CalledProcessError):
                self.checkout.fetch()
        self.assertFalse((self.checkout.workspace / ".synced-revision").exists())
        with self.assertRaisesRegex(chromium.SetupError, "sync is incomplete"):
            self.checkout.require_synced()

    def test_local_gclient_configuration_is_not_overwritten(self):
        config = self.checkout.workspace / ".gclient"
        config.write_text("my custom configuration\n")
        with patch.object(chromium.platform, "system", return_value="Darwin"), \
                patch.object(chromium.platform, "machine", return_value="arm64"), \
                patch.object(self.checkout, "ensure_tools") as tools:
            with self.assertRaisesRegex(chromium.SetupError, "refusing to overwrite"):
                self.checkout.fetch()
            tools.assert_not_called()
        self.assertEqual(config.read_text(), "my custom configuration\n")

    def test_interrupted_initial_clone_can_resume(self):
        origin = Path(self.temp.name) / "origin.git"
        subprocess.run(["git", "clone", "--bare", str(self.src), str(origin)], check=True, capture_output=True)
        partial = self.root / "partial/src"
        partial.mkdir(parents=True)
        subprocess.run(["git", "init", "-b", "main", str(partial)], check=True, capture_output=True)
        subprocess.run(["git", "-C", str(partial), "remote", "add", "origin", str(origin)], check=True)
        self.checkout.src = partial
        self.checkout.lock["chromium"]["url"] = str(origin)
        self.checkout.prepare_existing_source()
        self.assertEqual((partial / "identity.txt").read_text(), self.original)
        self.checkout.verify_source()

    def test_incomplete_clone_does_not_overwrite_untracked_work(self):
        partial = self.root / "partial/src"
        partial.mkdir(parents=True)
        subprocess.run(["git", "init", "-b", "main", str(partial)], check=True, capture_output=True)
        subprocess.run(["git", "-C", str(partial), "remote", "add", "origin", self.lock["chromium"]["url"]], check=True)
        (partial / "notes.txt").write_text("preserve this")
        self.checkout.src = partial
        with self.assertRaisesRegex(chromium.SetupError, "preserve them"):
            self.checkout.prepare_existing_source()
        self.assertEqual((partial / "notes.txt").read_text(), "preserve this")

    def test_changed_build_configuration_requires_configure(self):
        (self.checkout.workspace / ".configured-fingerprint").write_text(self.checkout.fingerprint() + "\n")
        (self.root / "config/mac-arm64.gn").write_text('target_cpu = "x64"\n')
        with self.assertRaisesRegex(chromium.SetupError, "Run configure"):
            self.checkout.build(4)

    def test_parallel_distribution_output_preserves_build_isolation(self):
        standard = chromium.Checkout(self.root, self.checkout.workspace, "distribution")
        with patch.dict(chromium.os.environ, DANDY_DISTRIBUTION_OUT="Release2"):
            other = chromium.Checkout(self.root, self.checkout.workspace, "distribution")
            self.assertEqual(other.out, "out/Release2")
            self.assertEqual(other.config_file, standard.config_file)
            self.assertNotEqual(other.configuration_stamp(), standard.configuration_stamp())
            self.assertEqual(chromium.Checkout(self.root, self.checkout.workspace).out, chromium.OUT)
        for invalid in ("", "..", "personal", "/tmp", "foo/bar", "a b"):
            with patch.dict(chromium.os.environ, DANDY_DISTRIBUTION_OUT=invalid):
                with self.assertRaises(chromium.SetupError):
                    chromium.Checkout(self.root, self.checkout.workspace, "distribution")

    def test_distribution_build_requests_the_signing_helpers(self):
        (self.root / "config/mac-arm64-distribution.gn").write_text("is_component_build = false\n")
        checkout = chromium.Checkout(self.root, self.checkout.workspace, "distribution")
        checkout.apply_patches()
        checkout.configuration_stamp().write_text(checkout.fingerprint())
        checkout.depot.mkdir(parents=True)
        ninja = checkout.depot / "autoninja"
        ninja.write_text("#!/bin/sh\nprintf '%s\\n' \"$@\" > requested-targets\n")
        ninja.chmod(0o755)
        with (patch.object(checkout, "doctor", return_value=True),
              patch.object(chromium, "require_revision"),
              patch.object(checkout, "verify_app")):
            checkout.build(4)
        self.assertEqual((self.src / "requested-targets").read_text().splitlines(),
                         ["-C", checkout.out, "-j", "4", "chrome", "chrome/installer/mac"])

    def test_release_checks_both_icon_formats_and_the_chromium_160_alert_helper(self):
        output = self.src / self.checkout.out
        generated = output / "gen/chrome/dandy"
        app = output / "Dandy.app"
        helpers = app / "Contents/Frameworks/Dandy Framework.framework/Helpers"
        destinations = [app, helpers / "Dandy Helper (Alerts).app"]
        generated.mkdir(parents=True)
        for bundle in destinations:
            (bundle / "Contents/Resources").mkdir(parents=True)
        info = app / "Contents/Info.plist"
        info.write_bytes(plistlib.dumps({"CFBundleIconFile": "app.icns", "CFBundleIconName": "AppIcon"}))
        for name in ("app.icns", "Assets.car"):
            (generated / name).write_bytes(name.encode())
            for bundle in destinations:
                (bundle / "Contents/Resources" / name).write_bytes(name.encode())
        self.checkout.verify_artwork(app)
        for bundle in destinations:
            for name in ("app.icns", "Assets.car"):
                asset = bundle / "Contents/Resources" / name
                asset.write_bytes(b"old artwork")
                with self.assertRaisesRegex(chromium.SetupError, "stale Dandy artwork"):
                    self.checkout.verify_artwork(app)
                asset.write_bytes(name.encode())
        obsolete = helpers / "Dandy Helper (Aperitif Alerts).app"
        obsolete.mkdir()
        with self.assertRaisesRegex(chromium.SetupError, "Stale Aperitif Alerts"):
            self.checkout.verify_artwork(app)
        obsolete.rmdir()
        (destinations[1] / "Contents/Resources/app.icns").unlink()
        with self.assertRaisesRegex(chromium.SetupError, "Missing or stale Dandy artwork"):
            self.checkout.verify_artwork(app)
        info.write_bytes(plistlib.dumps({"CFBundleIconFile": "app.icns"}))
        with self.assertRaisesRegex(chromium.SetupError, "icon configuration"):
            self.checkout.verify_artwork(app)

    def test_distribution_never_uses_development_bundle_or_configuration_stamp(self):
        (self.root / "config/mac-arm64-distribution.gn").write_text('is_component_build = false\n')
        distribution = chromium.Checkout(self.root, self.root / ".chromium", "distribution")
        app = self.src / chromium.OUT / f"{chromium.APP_NAME}.app"
        (app / "Contents").mkdir(parents=True)
        with (app / "Contents/Info.plist").open("wb") as stream:
            plistlib.dump({"CFBundleIdentifier": chromium.BUNDLE_ID,
                          "CrProductDirName": chromium.DATA_DIRECTORY}, stream)
        self.assertEqual(self.checkout.verify_app(), app.resolve())
        with self.assertRaisesRegex(chromium.SetupError, "bundle is missing"):
            distribution.verify_app()
        self.checkout.configuration_stamp().write_text(self.checkout.fingerprint() + "\n")
        with self.assertRaisesRegex(chromium.SetupError, "Run configure"):
            distribution.build(4)
        before = self.checkout.fingerprint()
        (self.root / "config/mac-arm64-distribution.gn").write_text('is_component_build = false\nsymbol_level = 0\n')
        self.assertEqual(self.checkout.fingerprint(), before)

    def test_overlay_updates_owned_sources_but_preserves_local_edits(self):
        owned = self.root / "personal"
        owned.mkdir()
        (owned / "core.cc").write_text("version one\n")
        self.checkout.install_overlay()
        installed = self.src / "personal/core.cc"
        self.assertEqual(installed.read_text(), "version one\n")
        (owned / "core.cc").write_text("version two\n")
        self.checkout.install_overlay()
        self.assertEqual(installed.read_text(), "version two\n")
        installed.write_text("local experiment\n")
        (owned / "core.cc").write_text("version three\n")
        with self.assertRaisesRegex(chromium.SetupError, "local edits"):
            self.checkout.install_overlay()
        self.assertEqual(installed.read_text(), "local experiment\n")

    def test_overlay_refuses_unmanaged_files_and_symlinks(self):
        source = self.root / "personal"
        source.mkdir()
        (source / "core.cc").write_text("owned\n")
        target = self.src / "personal"
        target.mkdir()
        (target / "core.cc").write_text("unmanaged\n")
        with self.assertRaisesRegex(chromium.SetupError, "Unmanaged"):
            self.checkout.install_overlay()
        (target / "core.cc").unlink()
        outside = self.root / "keep.cc"
        outside.write_text("keep\n")
        (target / "core.cc").symlink_to(outside)
        with self.assertRaisesRegex(chromium.SetupError, "symlink"):
            self.checkout.install_overlay()
        self.assertEqual(outside.read_text(), "keep\n")

    def test_overlay_source_edits_are_incremental_but_build_graph_requires_configure(self):
        source = self.root / "personal"
        source.mkdir()
        (source / "BUILD.gn").write_text('sources = [ "core.cc" ]\n')
        (source / "core.cc").write_text("one\n")
        first = self.checkout.fingerprint()
        (source / "core.cc").write_text("two\n")
        self.assertEqual(self.checkout.fingerprint(), first)
        (source / "BUILD.gn").write_text('sources = [ "core.cc", "other.cc" ]\n')
        self.assertNotEqual(self.checkout.fingerprint(), first)

    def test_launch_refuses_shared_profile_directory(self):
        app = self.src / chromium.OUT / f"{chromium.APP_NAME}.app"
        (app / "Contents").mkdir(parents=True)
        with (app / "Contents/Info.plist").open("wb") as stream:
            plistlib.dump({"CFBundleIdentifier": chromium.BUNDLE_ID, "CrProductDirName": "Chromium"}, stream)
        with patch.object(chromium, "run") as run:
            with self.assertRaisesRegex(chromium.SetupError, "refusing to launch"):
                self.checkout.launch()
            run.assert_not_called()

    def test_launch_refuses_another_browser_bundle(self):
        app = self.src / chromium.OUT / f"{chromium.APP_NAME}.app"
        (app / "Contents").mkdir(parents=True)
        with (app / "Contents/Info.plist").open("wb") as stream:
            plistlib.dump({"CFBundleIdentifier": "org.chromium.Chromium", "CrProductDirName": chromium.DATA_DIRECTORY}, stream)
        with self.assertRaisesRegex(chromium.SetupError, "refusing to launch"):
            self.checkout.verify_app()


if __name__ == "__main__":
    unittest.main()

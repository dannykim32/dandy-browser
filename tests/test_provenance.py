import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import provenance as p
import release


def git(path, *args):
    return subprocess.run(
        ["git", "-c", "user.name=Test", "-c", "user.email=test@example.invalid",
         "-c", "commit.gpgsign=false", "-C", str(path), *args],
        check=True, capture_output=True, text=True).stdout


def repository(path):
    path.mkdir(parents=True)
    git(path, "init", "--quiet")
    (path / ".gitignore").write_text(".chromium/\n.tools/\nout/\npersonal/\ndep/\n")
    (path / "input").write_text("original\n")
    git(path, "add", ".")
    git(path, "commit", "--quiet", "-m", "fixture")


class ProvenanceTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        root = Path(self.temporary.name) / "project"
        repository(root)
        (root / ".gitignore").write_text(".chromium/\n.tools/\n")
        workspace = root.parent / "build-cache"
        src = workspace / "src"
        depot = root / ".tools/depot_tools"
        repository(src)
        (src / "chrome/app").mkdir(parents=True)
        (src / "chrome/app/settings_strings.grdp").write_text(
            '<grit-part><message name="IDS_SETTINGS_SAMPLE">Sample label</message></grit-part>')
        git(src, "add", "chrome")
        git(src, "commit", "-qm", "Settings fixture")
        repository(depot)
        (root / "patches").mkdir()
        (src / "input").write_text("patched\n")
        patch = root / "patches/0001.patch"
        patch.write_text(git(src, "diff", "--binary"))
        (root / "personal").mkdir()
        (root / "personal/owned.cc").write_text("owned source\n")
        (src / "personal").mkdir()
        (src / "personal/owned.cc").write_text("owned source\n")
        (root / "config").mkdir()
        config = root / "config/distribution.gn"
        config.write_text("is_component_build = false\n")
        (root / "scripts").mkdir()
        for name in ("chromium.py", "provenance.py"):
            (root / "scripts" / name).write_text("# build script\n")
        (root / "scripts/model_bridge_mcp.py").write_text("HELP_DOCUMENTS = {}  # Dandy release guide\n")
        (root / "docs").mkdir()
        (root / "docs/MODEL_CLIENT_SETUP.md").write_text("Model setup fixture\n")
        for name in ("BETA_13", "PRIVACY_AND_DATA", "BROWSER_IMPORT", "SMART_TAB_NAMES", "BETA_10"):
            (root / "docs" / (name + ".md")).write_text("Guide fixture")
        (root / "LICENSE").write_text("project license\n")
        (root / "NOTICE.md").write_text("notices\n")
        (root / "licenses").mkdir()
        (root / "licenses/CHROMIUM.txt").write_text("upstream license\n")
        lock = {"chromium": {"revision": git(src, "rev-parse", "HEAD").strip()},
                "depot_tools": {"revision": git(depot, "rev-parse", "HEAD").strip()}}
        (root / "chromium.lock.json").write_text(json.dumps(lock))
        (workspace / ".gclient_entries").write_text(
            "entries = " + repr({"src": "https://example.invalid/src@" + lock["chromium"]["revision"]}))
        bundle = src / "out/Distribution/Dandy.app"
        (bundle / "Contents").mkdir(parents=True)
        (bundle / "Contents/browser").write_bytes(b"compiled browser fixture")
        self.helpers = bundle.with_name(bundle.stem + " Packaging")
        (self.helpers / "signing").mkdir(parents=True)
        (self.helpers / "signing/build_props_config.py").write_text("# pinned packaging\n")
        (bundle.parent / "args.gn").write_bytes(config.read_bytes())
        git(root, "add", ".")
        git(root, "commit", "--quiet", "-m", "build inputs")
        self.c = SimpleNamespace(root=root, src=src, workspace=workspace,
                                 depot=depot, patches=[patch], lock=lock,
                                 config_file=config, out="out/Distribution",
                                 configuration="distribution", require_synced=lambda: None)
        self.bundle = bundle

    def record(self):
        return p.record_build(self.c, self.bundle, p.audit_source(self.c))

    def test_exact_patch_check_preserves_real_index_and_objects(self):
        index = self.c.src / ".git/index"
        before = index.read_bytes()
        objects = p._files(self.c.src / ".git/objects")
        p.audit_source(self.c)
        self.assertEqual(before, index.read_bytes())
        self.assertEqual(objects, p._files(self.c.src / ".git/objects"))
        (self.c.src / "input").write_text("unexported experiment\n")
        git(self.c.src, "add", "input")
        staged_index = index.read_bytes()
        with self.assertRaisesRegex(p.IntegrityError, "Unexported Chromium edits"):
            p.audit_source(self.c)
        self.assertEqual((self.c.src / "input").read_text(), "unexported experiment\n")
        self.assertEqual(staged_index, index.read_bytes())

    def test_rejects_extra_source_and_overlay_drift(self):
        extra = self.c.src / "unexported.cc"
        extra.write_text("untracked\n")
        with self.assertRaisesRegex(p.IntegrityError, "Unexported Chromium files"):
            p.audit_source(self.c)
        extra.unlink()
        (self.c.src / "personal/owned.cc").write_text("local experiment\n")
        with self.assertRaisesRegex(p.IntegrityError, "canonical overlay"):
            p.audit_source(self.c)

    def test_rejects_generated_configuration_and_tool_edits(self):
        args = self.bundle.parent / "args.gn"
        args.write_text("unreviewed build args\n")
        with self.assertRaisesRegex(p.IntegrityError, "build arguments"):
            p.audit_source(self.c)
        args.write_bytes(self.c.config_file.read_bytes())
        (self.c.depot / "input").write_text("locally altered builder\n")
        with self.assertRaisesRegex(p.IntegrityError, "build tools"):
            p.audit_source(self.c)

    def test_rejects_dependency_drift_and_unsafe_metadata(self):
        dependency = self.c.src / "dep"
        repository(dependency)
        metadata = self.c.workspace / ".gclient_entries"
        expected = git(dependency, "rev-parse", "HEAD").strip()
        metadata.write_text("entries = " + repr({"src/dep": "https://example.invalid/dep@" + expected}))
        p.verify_dependencies(self.c.workspace)
        (dependency / "input").write_text("edited dependency\n")
        with self.assertRaisesRegex(p.IntegrityError, "Local edits in Git dependency"):
            p.verify_dependencies(self.c.workspace)
        git(dependency, "add", ".")
        git(dependency, "commit", "--quiet", "-m", "drift")
        with self.assertRaisesRegex(p.IntegrityError, "revision differs"):
            p.verify_dependencies(self.c.workspace)
        metadata.write_text("entries = {'../escape': 'remote@" + expected + "'}")
        with self.assertRaisesRegex(p.IntegrityError, "Unsafe dependency"):
            p.verify_dependencies(self.c.workspace)
        metadata.write_text("entries = run_untrusted_code()")
        with self.assertRaisesRegex(p.IntegrityError, "Invalid dependency"):
            p.verify_dependencies(self.c.workspace)

    def nested_dependency(self):
        parent = self.c.src / "dep"
        child = parent / "third_party/formatter"
        repository(parent)
        repository(child)
        git(parent, "add", "third_party/formatter")
        git(parent, "commit", "--quiet", "-m", "nested dependency")
        (child / "input").write_text("newer nested revision\n")
        git(child, "add", "input")
        git(child, "commit", "--quiet", "-m", "nested roll")
        entries = {
            "src/dep": "https://example.invalid/parent@" +
                       git(parent, "rev-parse", "HEAD").strip(),
            "src/dep/third_party/formatter": "https://example.invalid/child@" +
                       git(child, "rev-parse", "HEAD").strip(),
        }
        metadata = self.c.workspace / ".gclient_entries"
        metadata.write_text("entries = " + repr(entries))
        return parent, child, metadata, entries

    def test_nested_dependency_uses_its_explicit_sync_pin(self):
        parent, _, _, entries = self.nested_dependency()
        self.assertIn(" M third_party/formatter", git(parent, "status", "--porcelain"))
        result = p.verify_dependencies(self.c.workspace)
        self.assertEqual(result["git_heads"], {
            name: value.rsplit("@", 1)[1] for name, value in entries.items()})

    def test_nested_dependency_still_rejects_tracked_edits(self):
        _, child, _, _ = self.nested_dependency()
        (child / "input").write_text("local nested edit\n")
        with self.assertRaisesRegex(p.IntegrityError,
                                    "Local edits in Git dependency: src/dep/third_party/formatter"):
            p.verify_dependencies(self.c.workspace)

    def test_nested_dependency_still_rejects_wrong_revision(self):
        _, child, _, _ = self.nested_dependency()
        git(child, "checkout", "--quiet", "HEAD~1")
        with self.assertRaisesRegex(p.IntegrityError, "revision differs"):
            p.verify_dependencies(self.c.workspace)

    def test_undeclared_nested_revision_is_not_ignored(self):
        _, _, metadata, entries = self.nested_dependency()
        del entries["src/dep/third_party/formatter"]
        metadata.write_text("entries = " + repr(entries))
        with self.assertRaisesRegex(p.IntegrityError, "Local edits in Git dependency: src/dep"):
            p.verify_dependencies(self.c.workspace)

    def test_staged_nested_revision_is_not_ignored(self):
        parent, _, _, _ = self.nested_dependency()
        git(parent, "add", "third_party/formatter")
        with self.assertRaisesRegex(p.IntegrityError, "Local edits in Git dependency: src/dep"):
            p.verify_dependencies(self.c.workspace)

    def test_build_record_binds_bundle_and_clean_source_commit(self):
        self.record()
        p.verify_build_record(self.c, self.bundle)
        binary = self.bundle / "Contents/browser"
        binary.write_bytes(b"different browser")
        with self.assertRaisesRegex(p.IntegrityError, "Bundle changed"):
            p.verify_build_record(self.c, self.bundle)
        binary.write_bytes(b"compiled browser fixture")
        self.c.config_file.write_text("changed inputs\n")
        with self.assertRaisesRegex(p.IntegrityError, "clean current source"):
            p.verify_build_record(self.c, self.bundle)
        git(self.c.root, "add", ".")
        git(self.c.root, "commit", "--quiet", "-m", "new source")
        with self.assertRaisesRegex(p.IntegrityError, "clean current source"):
            p.verify_build_record(self.c, self.bundle)

    def test_missing_malformed_record_and_escaping_bundle_fail_closed(self):
        with self.assertRaisesRegex(p.IntegrityError, "Missing build provenance"):
            p.verify_build_record(self.c, self.bundle)
        record = self.bundle.parent / p.RECORD_NAME
        for value in ("[]", "{"):
            record.write_text(value)
            with self.assertRaisesRegex(p.IntegrityError, "Invalid build provenance"):
                p.verify_build_record(self.c, self.bundle)
        (self.bundle / "Contents/escape").symlink_to(self.c.root)
        with self.assertRaisesRegex(p.IntegrityError, "symlink escapes"):
            p.bundle_digest(self.bundle)

    def test_stage_uses_audited_custom_workspace_and_retains_notices(self):
        (self.bundle / "Contents/Resources").mkdir()
        self.record()
        packaging = self.helpers
        stage = self.c.root.parent / "release"

        def command(*args, **kwargs):
            if args[0] == "ditto":
                shutil.copytree(args[1], args[2], symlinks=True)
                return None
            return subprocess.run([str(arg) for arg in args], check=True,
                                  capture_output=True, text=True).stdout

        with mock.patch.object(release, "ROOT", self.c.root), \
             mock.patch.object(release, "Checkout", return_value=self.c), \
             mock.patch.object(release, "inspect_bundle", return_value={"version": "test"}), \
             mock.patch.object(release, "run", side_effect=command):
            release.stage_release(SimpleNamespace(stage=stage, bundle=self.bundle))
        release_record = json.loads((stage / "release.json").read_text())
        release.verify_unsigned(stage, release_record)
        staged = stage / "unsigned" / (release.APP_NAME + ".app")
        self.assertIn("Sample label", (staged / "Contents/Resources/personal_model_bridge_mcp.py").read_text())
        self.assertEqual((staged / "Contents/Resources/PERSONAL_LICENSE.txt").read_text(),
                         "project license\n")
        self.assertEqual(json.loads((staged / "Contents/Resources" / p.RECORD_NAME).read_text())
                         ["source_commit"], release_record["source_commit"])
        self.assertTrue((stage / "unsigned" / packaging.name /
                         "signing/build_props_config.py").is_file())

    def test_build_record_requires_and_binds_generated_signing_helpers(self):
        self.record()
        config = self.helpers / "signing/build_props_config.py"
        config.write_text("# changed packaging\n")
        with self.assertRaisesRegex(p.IntegrityError, "Signing helpers changed"):
            p.verify_build_record(self.c, self.bundle)
        config.unlink()
        with self.assertRaisesRegex(p.IntegrityError, "Missing built signing helpers"):
            self.record()

    def test_staging_copy_failure_leaves_destination_retryable(self):
        (self.bundle / "Contents/Resources").mkdir()
        self.record()
        stage = self.c.root.parent / "release"

        def command(*args, **kwargs):
            if args[0] == "ditto":
                shutil.copytree(args[1], args[2], symlinks=True)
                (self.helpers / "signing/build_props_config.py").write_text("# late change\n")
                return None
            return subprocess.run([str(arg) for arg in args], check=True,
                                  capture_output=True, text=True).stdout

        with (mock.patch.object(release, "ROOT", self.c.root),
              mock.patch.object(release, "Checkout", return_value=self.c),
              mock.patch.object(release, "inspect_bundle", return_value={"version": "test"}),
              mock.patch.object(release, "run", side_effect=command)):
            with self.assertRaisesRegex(release.SetupError, "Signing helpers changed during staging"):
                release.stage_release(SimpleNamespace(stage=stage, bundle=self.bundle))
        self.assertFalse(stage.exists())
        self.assertFalse(list(stage.parent.glob(".release-stage-*")))


if __name__ == "__main__":
    unittest.main()

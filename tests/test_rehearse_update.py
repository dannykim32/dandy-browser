import subprocess
import tempfile
import unittest
from urllib.error import HTTPError
from pathlib import Path
from unittest.mock import patch

from scripts import rehearse_update


class LocalRehearsalTest(unittest.TestCase):
    def test_checks_commit_blobs_even_inside_a_dirty_parent_checkout(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            subprocess.run(["git", "init", "--quiet"], cwd=root, check=True)
            source = root / "contents"
            source.write_text("old\n")
            subprocess.run(["git", "add", "contents"], cwd=root, check=True)
            subprocess.run(["git", "-c", "user.name=Test", "-c", "user.email=test@localhost",
                            "-c", "commit.gpgsign=false", "commit", "-qm", "upstream"],
                           cwd=root, check=True)
            subprocess.run(["git", "tag", "1.2.3.4"], cwd=root, check=True)
            commit = rehearse_update.revision("1.2.3.4", root)
            source.write_text("local edit\n")
            diff = b"--- a/contents\n+++ b/contents\n@@ -1 +1 @@\n-old\n+new\n"
            with patch.object(tempfile, "tempdir", str(root)):
                result = rehearse_update.check("1.2.3.4", commit, {"change": diff}, root)
                self.assertTrue(result["exact_reversal"])
                self.assertTrue(result["passed"])
                invalid = diff.replace(b"-old\n", b"-wrong\n")
                result = rehearse_update.check("1.2.3.4", commit, {"change": invalid}, root)
                self.assertFalse(result["passed"])
                renamed = {"change": diff.replace(b"contents", b"renamed")}
                result = rehearse_update.check("1.2.3.4", commit, renamed, root)
                self.assertFalse(result["passed"])
                self.assertIn("renamed", result["source_error"])
            self.assertEqual(source.read_text(), "local edit\n")

    def test_added_then_edited_file_must_be_absent_in_upstream_tree(self):
        added = (b"diff --git a/entry b/entry\nnew file mode 100644\n"
                 b"--- /dev/null\n+++ b/entry\n@@ -0,0 +1 @@\n+first\n")
        edited = (b"diff --git a/entry b/entry\n--- a/entry\n+++ b/entry\n"
                  b"@@ -1 +1 @@\n-first\n+second\n")
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            subprocess.run(["git", "init", "--quiet"], cwd=root, check=True)
            (root / "entry").write_text("upstream\n")
            subprocess.run(["git", "add", "entry"], cwd=root, check=True)
            tree = subprocess.check_output(["git", "write-tree"], cwd=root, text=True).strip()
            (root / "entry").unlink()
            result = rehearse_update.check("1.2.3.4", tree, {"addition": added}, root)
            self.assertFalse(result["passed"])
            self.assertIn("already exists upstream", result["source_error"])

            subprocess.run(["git", "add", "-u"], cwd=root, check=True)
            empty = subprocess.check_output(["git", "write-tree"], cwd=root, text=True).strip()
            result = rehearse_update.check("1.2.3.4", empty, {"addition": added, "edit": edited}, root)
            self.assertTrue(result["passed"], result)
            self.assertTrue(result["exact_reversal"])
            self.assertEqual((result["file_count"], result["new_file_count"]), (0, 1))

    def test_remote_absence_requires_an_explicit_not_found_response(self):
        added = b"--- /dev/null\n+++ b/entry\n@@ -0,0 +1 @@\n+text\n"
        for status, expected in ((404, True), (403, False)):
            with self.subTest(status=status), patch.object(
                    rehearse_update, "fetch",
                    side_effect=HTTPError("url", status, "failed", {}, None)):
                result = rehearse_update.check("1.2.3.4", "abc", {"addition": added})
                self.assertEqual(result["passed"], expected, result)

    def test_additions_validate_the_destination_path(self):
        with self.assertRaisesRegex(ValueError, "Invalid source path"):
            rehearse_update.initial_paths(b"--- /dev/null\n+++ b/../outside\n")

    def test_missing_diff_headers_fail_before_any_files_are_fetched(self):
        empty = b"diff --git a/empty b/empty\nnew file mode 100644\nindex 0000000..e69de29\n"
        with patch.object(rehearse_update, "fetch") as fetch:
            result = rehearse_update.check("1.2.3.4", "abc", {"empty": empty})
        fetch.assert_not_called()
        self.assertFalse(result["passed"])
        self.assertIn("Missing unified diff headers for empty", result["source_error"])

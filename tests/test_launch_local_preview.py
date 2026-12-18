import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from scripts import launch_local_preview


class LocalPreviewLauncherTest(unittest.TestCase):
    def test_key_is_only_in_child_environment_and_output_is_suppressed(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            app = root / "browser"
            app.touch()
            profile = root / "profile"
            profile.mkdir()
            process = mock.Mock(pid=1234)
            process.wait.return_value = 0
            with mock.patch.object(launch_local_preview, "load_key", return_value="test-key"), \
                 mock.patch.object(launch_local_preview.subprocess, "Popen", return_value=process) as popen, \
                 mock.patch.dict(launch_local_preview.os.environ, {"GH_TOKEN": "unrelated-token"}):
                self.assertEqual(launch_local_preview.launch(app, profile), 0)
            arguments, options = popen.call_args
            self.assertNotIn("test-key", " ".join(arguments[0]))
            self.assertEqual(options["env"]["GOOGLE_API_KEY"], "test-key")
            self.assertNotIn("GH_TOKEN", options["env"])
            self.assertIs(options["stdout"], subprocess.DEVNULL)
            self.assertIs(options["stderr"], subprocess.DEVNULL)

    def test_missing_key_does_not_launch_browser(self):
        failure = subprocess.CompletedProcess([], 44, stdout=b"", stderr=b"")
        with mock.patch.object(launch_local_preview.subprocess, "run", return_value=failure), \
             mock.patch.object(launch_local_preview.subprocess, "Popen") as popen:
            with self.assertRaisesRegex(RuntimeError, "unavailable"):
                launch_local_preview.load_key()
            popen.assert_not_called()

    def test_existing_profile_process_is_not_reused_without_new_configuration(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            app = root / "browser"
            app.touch()
            profile = root / "profile"
            profile.mkdir()
            (profile / "SingletonLock").symlink_to("Mac-1234")
            with mock.patch.object(launch_local_preview, "load_key") as load_key, \
                 mock.patch.object(launch_local_preview.subprocess, "Popen") as popen:
                with self.assertRaisesRegex(RuntimeError, "Close the existing preview"):
                    launch_local_preview.launch(app, profile)
                load_key.assert_not_called()
                popen.assert_not_called()


if __name__ == "__main__":
    unittest.main()

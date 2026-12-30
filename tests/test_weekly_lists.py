# SPDX-License-Identifier: MPL-2.0
"""Exercise real signatures and a disposable local Git remote without touching Keychain or GitHub."""
from datetime import datetime, timedelta, timezone
from pathlib import Path
import plistlib
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import site_protection as source
import site_protection_feed as feed
import site_protection_publish as publisher
import weekly_lists as weekly
import weekly_mac as mac


class ScheduleTests(unittest.TestCase):
    def test_enable_starts_deferred_job_without_killing_a_running_job(self):
        with tempfile.TemporaryDirectory() as d, patch.object(mac, "ROOT", Path(d)), \
                patch.object(mac, "PLIST", Path(d) / "agent.plist"), \
                patch.object(mac, "require_mac_tools"), patch.object(mac, "public_handoff") as handoff, \
                patch.object(mac.subprocess, "run") as run, patch("builtins.print"):
            def launch(command, **kwargs):
                if command[1] == "kickstart":
                    self.assertEqual(command, ["/bin/launchctl", "kickstart", mac.DOMAIN + "/" + mac.LABEL])
                    (mac.ROOT / "check-job").unlink()
            run.side_effect = launch
            with patch.object(mac.time, "sleep", side_effect=AssertionError("job did not start")):
                mac.enable()
            self.assertEqual([c.args[0][1] for c in run.call_args_list], ["-I", "bootstrap", "kickstart"])
            handoff.assert_called_once()

    def test_per_login_and_on_wake_without_personal_github_auth(self):
        job = mac.launch_agent(Path("/Users/A B/.publisher"), "/tools/python3", "/opt/bin/openssl")
        self.assertEqual(job, plistlib.loads(plistlib.dumps(job)))
        self.assertTrue(job["RunAtLoad"])
        self.assertEqual([t["Hour"] for t in job["StartCalendarInterval"]], [0, 6, 12, 18])
        self.assertEqual(job["ProgramArguments"], ["/tools/python3", "-I",
                                                   "/Users/A B/.publisher/scripts/weekly_mac.py", "tick"])
        self.assertEqual(job["EnvironmentVariables"], {"PATH": "/opt/bin:/usr/bin:/bin"})
        self.assertLess(weekly.INTERVAL + timedelta(hours=6), publisher.REFRESH_AFTER)
        for name in mac.FILES:
            self.assertTrue((source.ROOT / name).is_file())

    def test_local_alert_once_per_failure_and_no_secret_logging(self):
        with tempfile.TemporaryDirectory() as d, patch.object(mac, "ROOT", Path(d)), \
                patch.object(mac.subprocess, "run") as notify, patch.object(weekly, "run") as run:
            failure = subprocess.CalledProcessError(1, ["some-secret"])
            run.side_effect = [failure, failure, "Verified", failure]
            self.assertEqual([mac.tick() for _ in range(4)], [1, 1, 0, 1])
            self.assertEqual(notify.call_count, 2)
            self.assertNotIn("some-secret", (Path(d) / "status.txt").read_text())

    def test_foreground_bootstrap_only_registers_public_deploy_key(self):
        with tempfile.TemporaryDirectory() as d, patch.object(mac, "ROOT", Path(d)), \
                patch.object(mac, "require_mac_tools"), patch.object(mac, "api") as api, \
                patch.object(weekly, "run") as job, patch.object(source, "fetch", return_value=b"signed"), \
                patch("builtins.input", return_value="dandy-lists"), patch("builtins.print"):
            root = Path(d)
            (root / "channel.inc").touch()
            (root / "site").mkdir()
            (root / "deploy.pub").write_text("ssh-ed25519 public")
            job.side_effect = lambda *a, **kw: (root / "site/hosts.txt").write_bytes(b"signed")
            api.side_effect = [{"login": "dannykim32"}, None, {"full_name": mac.REPO}, [],
                               {"id": 1}, None, {"source": {"branch": "pages"}}]
            mac.publish()
            self.assertEqual(api.call_args_list[4].kwargs, dict(title="Dandy weekly publisher",
                             key="ssh-ed25519 public", read_only=False))
            self.assertEqual(api.call_args.kwargs["source"], {"branch": "pages", "path": "/"})
            job.assert_called_once_with(root, first=True)

    def test_public_handoff_is_only_two_pinned_values(self):
        with tempfile.TemporaryDirectory() as d, patch.object(mac, "ROOT", Path(d)), \
                patch("builtins.print") as output:
            (Path(d) / "channel.inc").write_text(
                f'constexpr std::string_view kChannelUrl = "{weekly.URL}";\n'
                'constexpr std::string_view kChannelKeys = R"(weekly ' + "ab"*32
                + '\nrecovery ' + "cd"*32 + ')";\n')
            mac.public_handoff()
            self.assertEqual([c.args for c in output.call_args_list[1:]],
                             [("weekly", "ab"*32), ("recovery", "cd"*32)])

    def test_bootstrap_refuses_another_account(self):
        with tempfile.TemporaryDirectory() as d, patch.object(mac, "ROOT", Path(d)), \
                patch.object(mac, "require_mac_tools"), patch.object(mac, "api", return_value={"login": "other"}) as api:
            (Path(d) / "channel.inc").touch()
            with self.assertRaisesRegex(ValueError, "personal"):
                mac.publish()
            api.assert_called_once_with("user")


@unittest.skipUnless(shutil.which("openssl") and Path("/usr/bin/git").exists(), "requires Git and OpenSSL")
class WeeklyTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.remote = self.root / "remote"
        subprocess.run(["/usr/bin/git", "init", "--bare", "-q", "--template=", self.remote], check=True)
        self.enterContext(patch.object(weekly, "REMOTE", str(self.remote)))
        self.site = self.root / "site"
        self.site.mkdir()
        (self.site / ".nojekyll").touch()
        (self.site / "README.md").write_text("test")
        self.current = self.site / "hosts.txt"
        self.pending = self.root / "pending"
        self.key = self.root / "fixture-key"
        feed.openssl("genpkey", "-algorithm", "ED25519", "-out", self.key)
        self.channel = feed.Channel(weekly.URL, {"weekly": feed.public_key(self.key), "recovery": bytes(32)})
        self.now = datetime.now(timezone.utc).replace(microsecond=0)
        self.sign = Mock(side_effect=self.sign_data)
        self.enterContext(patch.object(source, "refresh", side_effect=self.refresh))
        self.fetch = self.enterContext(patch.object(source, "fetch", side_effect=lambda *a, **kw: self.served))
        self.served = b""
        self.extra = []

    def sign_data(self, data):
        return bytes.fromhex(feed.sign(data, "weekly", self.key).split(b"\n")[0].split()[2].decode())

    def refresh(self, now, candidate):
        candidate.write_text(publisher.example_table(now, *self.extra))

    def sync(self, first=False):
        with tempfile.TemporaryDirectory() as work:
            pages = weekly.Pages(self.root, Path(work))
            return weekly.sync(self.root, self.channel, pages, self.sign, self.now, first=first)

    def initial(self):
        self.sync(first=True)
        self.served = self.current.read_bytes()
        self.now += timedelta(days=7)
        self.extra = ["added.example.org"]

    def test_signed_refresh_no_duplicate_and_catch_up_after_expiry(self):
        with self.assertRaisesRegex(ValueError, "explicit"):
            self.sync()
        self.initial()
        self.now -= timedelta(days=6, seconds=1)
        self.assertIn("Verified", self.sync())
        self.assertEqual(self.sign.call_count, 1)
        self.now += timedelta(days=34)
        self.sync()
        self.served = self.current.read_bytes()
        self.assertEqual(publisher.read_signed(self.served, self.channel.keys, self.now)[0], 2)
        self.assertIn("Verified", self.sync())
        self.assertEqual(self.sign.call_count, 2)
        self.assertFalse(self.pending.exists())
        self.assertEqual(subprocess.check_output(["git", "-C", self.remote, "ls-tree", "--name-only",
                                                  "pages"]).splitlines(), [b".nojekyll", b"README.md", b"hosts.txt"])

    def test_daily_boundary(self):
        self.initial()
        self.now -= timedelta(days=6, seconds=1)
        with patch.object(source, "refresh") as refresh:
            self.assertIn("Verified", self.sync())
            refresh.assert_not_called()
        self.now += timedelta(seconds=1)
        self.assertIn("Pushed", self.sync())
        self.assertEqual(publisher.read_signed(self.current.read_bytes(), self.channel.keys, self.now)[0], 2)
        self.assertEqual(self.sign.call_count, 2)

    def test_either_unchanged_provider_waits_then_retries(self):
        self.initial()
        self.now -= timedelta(days=6)
        original = publisher.example_table(self.now).splitlines()
        fresh = publisher.example_table(self.now, *self.extra)
        for name in source.SOURCES:
            with self.subTest(name=name):
                prefix = f"// {name} SHA256 "
                digest = next(line for line in original if line.startswith(prefix))
                candidate = fresh.replace(next(line for line in fresh.splitlines() if line.startswith(prefix)), digest)
                with patch.object(publisher, "example_table", return_value=candidate), \
                        patch.object(weekly.Pages, "push") as push:
                    self.assertIn("Waiting for both feeds", self.sync())
                    push.assert_not_called()
                self.assertEqual(self.sign.call_count, 1)
                self.assertEqual(self.current.read_bytes(), self.served)
                self.assertFalse(self.pending.exists())
        self.now += timedelta(hours=6)
        self.assertIn("Pushed", self.sync())
        self.assertEqual(self.sign.call_count, 2)

    def test_invalid_feed_is_an_immediate_failure(self):
        self.initial()
        self.now -= timedelta(days=6)
        with patch.object(source, "refresh", side_effect=ValueError("Incomplete provider response")):
            with self.assertRaisesRegex(ValueError, "Incomplete provider"):
                self.sync()
        self.assertEqual(self.sign.call_count, 1)
        self.assertFalse(self.pending.exists())

    def test_remote_changed_or_pages_damaged(self):
        self.initial()
        self.served = b"bad"
        with self.assertRaisesRegex(ValueError, "Pages"):
            self.sync()
        self.served = self.current.read_bytes()
        with patch.object(weekly.Pages, "current", return_value=b"not the approved version"):
            with self.assertRaisesRegex(ValueError, "Unexpected remote"):
                self.sync()
        self.assertEqual(self.sign.call_count, 1)

    def test_stale_provider_and_large_change_are_held(self):
        self.initial()
        self.extra = []
        self.now -= timedelta(seconds=1)
        self.assertIn("Waiting for both feeds", self.sync())
        self.now += timedelta(seconds=1)
        with self.assertRaisesRegex(ValueError, "freshness limit"):
            self.sync()
        self.extra = [f"added{i}.example.org" for i in range(101)]
        with self.assertRaisesRegex(ValueError, "Large list"):
            self.sync()
        self.assertEqual(self.sign.call_count, 1)
        self.assertEqual(self.current.read_bytes(), self.served)

    def test_cannot_push_bad_signature(self):
        self.initial()
        self.sign.side_effect = lambda _: bytes(64)
        with self.assertRaisesRegex(ValueError, "OpenSSL"):
            self.sync()
        self.assertFalse(self.pending.exists())
        self.assertEqual(self.current.read_bytes(), self.served)

    def test_retry_after_connection_loss(self):
        self.initial()
        with patch.object(weekly.Pages, "push", side_effect=TimeoutError):
            with self.assertRaises(TimeoutError):
                self.sync()
        pending = self.pending.read_bytes()
        self.assertEqual(self.current.read_bytes(), self.served)
        self.sync()
        self.assertEqual(self.sign.call_count, 2)
        self.assertEqual(self.current.read_bytes(), pending)

    def test_retry_after_successful_push_with_lost_response(self):
        self.initial()
        push = weekly.Pages.push
        def dropped(pages, site, data):
            push(pages, site, data)
            self.served = data
            raise TimeoutError
        with patch.object(weekly.Pages, "push", dropped):
            with self.assertRaises(TimeoutError):
                self.sync()
        with patch.object(weekly.Pages, "push") as retry:
            self.sync()
            retry.assert_not_called()
        self.assertFalse(self.pending.exists())
        self.assertEqual(self.sign.call_count, 2)
        self.assertEqual(self.served, self.current.read_bytes())

# SPDX-License-Identifier: MPL-2.0
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import prepare_list_channel as prep
import site_protection_feed as feed


class ChannelSetupTest(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.channel = self.root / "channel.inc"
        self.channel.write_text('constexpr std::string_view kChannelUrl = "";\n'
                                'constexpr std::string_view kChannelKeys = R"()";\n')
        self.weekly = self.root / "weekly.pub"
        self.recovery = self.root / "recovery.pub"
        self.weekly.write_text("weekly " + "13" * 32 + "\n")
        self.recovery.write_text("recovery " + "99" * 32 + "\n")
        self.site = self.root / "site"
        self.url = "https://example.org/dandy-lists/hosts.txt"

    def configure(self):
        prep.configure(self.url, self.weekly, self.recovery, self.site, self.channel)

    def test_two_public_keys_and_no_secrets_in_the_site(self):
        self.configure()
        self.assertEqual(set(feed.channel(self.channel).keys), {"weekly", "recovery"})
        self.assertEqual({p.name for p in self.site.iterdir()}, {".nojekyll", "README.md"})
        with self.assertRaises(ValueError):
            self.configure()

    def test_refuses_same_key_extra_key_and_non_public_input(self):
        for data in ("recovery " + "13"*32, "recovery " + "99"*32 + "\na " + "11"*32,
                     "-----BEGIN PRIVATE KEY-----"):
            self.recovery.write_text(data)
            with self.assertRaises(ValueError):
                self.configure()
            self.assertFalse(feed.channel(self.channel))
            self.assertFalse(self.site.exists())

    def test_signing_materials_stay_outside_any_git_checkout(self):
        (self.root / ".git").touch()
        with self.assertRaisesRegex(ValueError, "outside all Git"):
            prep.generate("weekly", self.root / "keys")
        self.assertFalse((self.root / "keys").exists())

    def test_export_refuses_plaintext_or_publicly_readable_key(self):
        key = self.root / "weekly.pem"
        key.write_text("-----BEGIN PRIVATE KEY-----\n")
        key.chmod(0o600)
        with self.assertRaisesRegex(ValueError, "encrypted"):
            prep.export("weekly", self.root)
        key.chmod(0o644)
        with self.assertRaisesRegex(ValueError, "owned"):
            prep.check_key("weekly", self.root)

    def test_existing_site_is_not_modified(self):
        self.site.mkdir()
        with self.assertRaises(FileExistsError):
            self.configure()
        self.assertFalse(feed.channel(self.channel))
        self.assertEqual(list(self.site.iterdir()), [])

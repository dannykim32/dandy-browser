"""Launch a local preview with the owner's Safe Browsing key from Keychain.

This is a machine-local development launcher, not a distributable service setup.
The key is never written to the repository, passed as an argument, or logged.
"""

import argparse
import os
from pathlib import Path
import subprocess
import sys


KEYCHAIN_ACCOUNT = "personal-chromium-dk32"
KEYCHAIN_SERVICE = "io.github.dannykim32.PersonalChromium.SafeBrowsing"
INHERITED_SECRETS = (
    "GOOGLE_API_KEY",
    "GOOGLE_DEFAULT_CLIENT_ID",
    "GOOGLE_DEFAULT_CLIENT_SECRET",
    "GH_TOKEN",
    "GITHUB_TOKEN",
)


def load_key():
    result = subprocess.run(
        [
            "/usr/bin/security",
            "find-generic-password",
            "-a",
            KEYCHAIN_ACCOUNT,
            "-s",
            KEYCHAIN_SERVICE,
            "-w",
        ],
        stdout=subprocess.PIPE,
        stderr=subprocess.DEVNULL,
    )
    if result.returncode:
        raise RuntimeError("Project Safe Browsing key unavailable in macOS Keychain.")
    key = result.stdout.rstrip(b"\n")
    if not key or len(key) > 4096 or any(char in key for char in (b"\x00", b"\r", b"\n")):
        raise RuntimeError("Project Safe Browsing Keychain item has an invalid value.")
    return key.decode("utf-8")


def launch(app, profile):
    if not app.is_file() or not profile.is_dir():
        raise RuntimeError("Local preview app or user profile is missing.")
    # A second Chromium launch forwards to the already-running process, which
    # would keep its old (possibly unkeyed) service configuration.
    if (profile / "SingletonLock").is_symlink():
        raise RuntimeError("Close the existing preview before relaunching this profile.")
    key = load_key()
    environment = dict(os.environ)
    for name in INHERITED_SECRETS:
        environment.pop(name, None)
    environment["GOOGLE_API_KEY"] = key
    # Chromium can print API configuration in diagnostic logs. Keep both streams
    # off the terminal and out of unredacted project logs.
    process = subprocess.Popen(
        [str(app), "--user-data-dir=" + str(profile)],
        env=environment,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    print(f"Dandy preview running (PID {process.pid}).", flush=True)
    return process.wait()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--app", required=True, type=Path)
    parser.add_argument("--profile", required=True, type=Path)
    options = parser.parse_args()
    try:
        return launch(options.app, options.profile)
    except (OSError, RuntimeError, UnicodeError) as error:
        print(f"Preview launch failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())

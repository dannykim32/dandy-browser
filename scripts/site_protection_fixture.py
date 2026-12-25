#!/usr/bin/env python3
# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
"""Put a signed synthetic list in a disposable profile, as if saved earlier.

For the cold-start check in docs/BETA_15.md. Makes a throwaway key, lists only
hosts under example.org and contacts nobody. Prints the browser switches to use.
"""
import argparse
from datetime import datetime, timedelta, timezone
from pathlib import Path
import re
import subprocess
import tempfile

import site_protection
import site_protection_feed

FOLDER = "Dandy Site Protection Development"
KEY_ID = "development"  # Fixed in personal/site_protection_updates.cc.


def write(user_data, host, collected):
    if not re.fullmatch(r"[a-z0-9-]+\.example\.org", host):
        raise ValueError("Use a host directly under example.org")
    folder = user_data / FOLDER
    if folder.exists():
        raise ValueError(f"{folder} already exists. Use a new profile")
    # Match the scale of Beta 15's ~5,600 hosts for startup timing. Only
    # names shared by both synthetic providers make it into the signed list.
    names = [host, *(f"filler{i}.example.org" for i in range(5599))]
    feeds = {provider: "\n".join([*names, *(f"only{j}-{i}.example.org" for i in range(10000))]).encode()
             for j, provider in enumerate(site_protection.SOURCES)}
    table = site_protection.build(feeds, collected)
    with tempfile.TemporaryDirectory() as directory:
        key = Path(directory) / "key.pem"
        subprocess.run(["openssl", "genpkey", "-algorithm", "ed25519", "-out", key],
                       check=True, capture_output=True)
        public = site_protection_feed.public_key(key)
        data = site_protection_feed.build(table, 1, KEY_ID, key, public, collected)
    folder.mkdir(parents=True)
    (folder / "list").write_bytes(data)
    return public


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("user_data", type=Path, help="Disposable --user-data-dir")
    parser.add_argument("--host", default="reported.example.org")
    parser.add_argument("--days-old", type=int, default=1, choices=range(0, 30), metavar="0-29")
    args = parser.parse_args()
    public = write(args.user_data, args.host, datetime.now(timezone.utc) - timedelta(days=args.days_old))
    print(f"--dandy-site-protection-dev-url=http://127.0.0.1:9/list --dandy-site-protection-dev-key={public.hex()}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        raise SystemExit(str(error))

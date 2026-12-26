#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Set up weekly list signing on a personal Mac. Never uploads anything."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile

import site_protection_feed as feed

ROLES = ("weekly", "recovery")


def check_location(folder):
    resolved = folder.resolve()
    if (resolved.is_relative_to(feed.CHANNEL.parents[1])
            or any((p / ".git").exists() for p in (resolved, *resolved.parents))):
        raise ValueError("Keep signing materials outside all Git checkouts")


def generate(role, folder):
    """Create one encrypted key in a new private folder. OpenSSL handles input."""
    folder = folder.resolve()
    check_location(folder)
    if not sys.stdin.isatty() or not sys.stdout.isatty():
        raise ValueError("Run interactively in Terminal. OpenSSL asks for a passphrase.")
    if not feed.openssl("version").startswith((b"OpenSSL 3.", b"OpenSSL 4.")):
        raise ValueError("Use OpenSSL 3 or 4")
    folder.mkdir(mode=0o700)
    private = folder / (role + ".pem")
    # Exclusive creation. No passphrase in the environment, argv or script.
    with private.open("xb") as output:
        os.fchmod(output.fileno(), 0o600)
        subprocess.run(["openssl", "genpkey", "-algorithm", "ED25519", "-aes-256-cbc"],
                       stdout=output, check=True)
    print("Confirm the passphrase so OpenSSL can export the public key.", flush=True)
    export(role, folder)


def private_key(role, folder):
    check_location(folder)
    private = folder / (role + ".pem")
    if (not private.is_file() or private.is_symlink() or private.stat().st_mode & 0o077
            or private.stat().st_uid != os.getuid()):
        raise ValueError("Expected a private key file owned and readable only by you")
    with private.open("rb") as key:
        if key.readline(64).rstrip() != b"-----BEGIN ENCRYPTED PRIVATE KEY-----":
            raise ValueError("Use an encrypted PKCS#8 key")
    return private


def export(role, folder):
    private = private_key(role, folder)
    result = subprocess.run(["openssl", "pkey", "-in", private, "-pubout", "-outform", "DER"],
                            stdout=subprocess.PIPE, check=True)
    if not result.stdout.startswith(feed.SPKI) or len(result.stdout) != len(feed.SPKI) + 32:
        raise ValueError("Expected an Ed25519 public key")
    with (folder / (role + ".pub")).open("x") as output:
        output.write(role + " " + result.stdout[len(feed.SPKI):].hex() + "\n")
    print("Share only", role + ".pub")


def check_key(role, folder):
    """Verify possession using a disposable challenge, never a real list."""
    private = private_key(role, folder)
    line = (folder / (role + ".pub")).read_text(encoding="ascii").strip()
    public = feed.parse_channel("https://example.org/hosts.txt", line).keys
    if set(public) != {role}:
        raise ValueError("Wrong public key role")
    with tempfile.TemporaryDirectory() as work:
        challenge = Path(work) / "challenge"
        signature = Path(work) / "signature"
        key = Path(work) / "public"
        challenge.write_bytes(b"Dandy list key possession test\n" + os.urandom(32))
        key.write_bytes(feed.SPKI + public[role])
        signature.write_bytes(feed.openssl(
            "pkeyutl", "-sign", "-rawin", "-inkey", private, "-in", challenge))
        feed.openssl("pkeyutl", "-verify", "-rawin", "-pubin", "-keyform", "DER",
                     "-inkey", key, "-sigfile", signature, "-in", challenge)
    print(role, "key passed the signing check.")


def configure(url, weekly, recovery, site, channel=feed.CHANNEL):
    """Prepare the local channel from public data. Never overwrite an active channel."""
    rows = []
    for role, path in zip(ROLES, (weekly, recovery)):
        if path.suffix != ".pub" or path.stat().st_size > 100:
            raise ValueError("Supply the two public .pub files")
        row = path.read_text(encoding="ascii").strip()
        if not row.startswith(role + " ") or "\n" in row:
            raise ValueError("Expected the " + role + " public key")
        rows.append(row)
    keys = "\n".join(rows)
    configured = feed.parse_channel(url, keys)
    if configured.name != "hosts.txt":
        raise ValueError("The update URL must end in /hosts.txt")
    if feed.channel(channel):
        raise ValueError("A channel is already configured")
    text = channel.read_text().replace('kChannelUrl = "";', f'kChannelUrl = "{url}";')
    text = text.replace('kChannelKeys = R"()";', f'kChannelKeys = R"({keys})";')
    with tempfile.TemporaryDirectory(dir=channel.parent) as work:
        candidate = Path(work) / channel.name
        candidate.write_text(text)
        saved = feed.channel(candidate)
        if saved.url != url or saved.keys != configured.keys:
            raise ValueError("Channel template changed")
        site.mkdir(mode=0o700)
        (site / ".nojekyll").touch()
        (site / "README.md").write_text(
            "# Dandy phishing list\n\n"
            "Signed data for opt-in updates in Dandy Browser. "
            "The browser downloads the same file for every user and checks hosts locally. "
            "The hosting provider receives the request, including the user's IP address.\n\n"
            "[Source and issue reports](https://github.com/dannykim32/dandy-browser)\n")
        candidate.replace(channel)
    print("Prepared the local channel and empty site. Review both before publishing.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    operations = {"generate": generate, "export": export, "check": check_key}
    for name, operation in operations.items():
        cmd = commands.add_parser(name)
        cmd.add_argument("role", choices=ROLES)
        cmd.add_argument("folder", type=Path)
        cmd.set_defaults(operation=operation)
    configure_cmd = commands.add_parser("configure")
    configure_cmd.add_argument("url")
    for name in ("weekly", "recovery", "site"):
        configure_cmd.add_argument(name, type=Path)
    args = parser.parse_args()
    if args.action == "configure":
        configure(args.url, args.weekly, args.recovery, args.site)
    else:
        args.operation(args.role, args.folder)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        sys.exit(str(exc))

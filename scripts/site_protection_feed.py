#!/usr/bin/env python3
# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
"""Package a reviewed phishing snapshot as signed data.

Nothing here contacts a network. The format is described in
docs/SITE_PROTECTION.md and read by personal/site_protection_list.cc. To publish
for released builds use site_protection_publish.py, which adds the checks that
need the pinned keys and the list already published.

Signing and verification use OpenSSL's Ed25519. Keep the private key outside
this repository.
"""
import argparse
from datetime import datetime, timezone
import hashlib
import html
from pathlib import Path
import re
import subprocess
import sys
import tempfile

import site_protection

MAGIC = "DANDY-SITE-PROTECTION 1"
LIFETIME = 30 * 86400
MAX_BYTES = 2 * 1024 * 1024
MAX_VERSION = 10**15 - 1
KEY_ID = re.compile(r"[a-z0-9-]{1,32}")
SPKI = bytes.fromhex("302a300506032b6570032100")  # Ed25519 SubjectPublicKeyInfo header.
PAYLOAD = re.compile(
    re.escape(MAGIC) + r"\nversion: ([1-9]\d{0,14})\ncollected: ([1-9]\d{0,14})\n"
    r"expires: ([1-9]\d{0,14})\ncount: ([1-9]\d{0,14})\n"
    r"((?:source: \S+ [0-9a-f]{64} https://\S+\n){2})notices: ([1-9]\d{0,14})\n", re.A)


CHANNEL = site_protection.ROOT / "personal/site_protection_channel.inc"
HOST_LABEL = r"[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?"
CHANNEL_URL = re.compile(
    rf"https://((?:{HOST_LABEL}\.)+[a-z]{{2,63}})/([A-Za-z0-9][\w.-]*(?:/[A-Za-z0-9][\w.-]*)*)", re.A)


class Channel:
    """The pinned address and public keys. Falsy while distribution is off."""

    def __init__(self, url="", keys=None):
        self.url, self.keys = url, keys or {}

    def __bool__(self):
        return bool(self.url)

    @property
    def name(self):
        return self.url.rsplit("/", 1)[1]


def parse_channel(url, lines):
    """The same rules as OpenChannel(), but a mistake is an error, not "off"."""
    keys = {}
    for line in filter(None, lines.split("\n")):
        match = re.fullmatch(r"([a-z0-9-]{1,32}) ([0-9a-f]{64})", line)
        if (not match or match[1] in {"development", "test"} or match[1] in keys
                or bytes.fromhex(match[2]) in keys.values()):
            raise ValueError("Invalid public key in the channel file")
        keys[match[1]] = bytes.fromhex(match[2])
    if not url and not keys:
        return Channel()
    if not CHANNEL_URL.fullmatch(url) or len(url) > 200 or not 1 <= len(keys) <= 4:
        raise ValueError("The channel needs a plain https URL and one to four keys")
    return Channel(url, keys)


def channel(path=CHANNEL):
    match = re.search(r'^constexpr std::string_view kChannelUrl = "([^"]*)";\n.*?'
                      r'^constexpr std::string_view kChannelKeys = R"\(([^)]*)\)";$', path.read_text(), re.M | re.S)
    if not match:
        raise ValueError("Unreadable channel file")
    return parse_channel(match[1], match[2])


def openssl(*args):
    result = subprocess.run(["openssl", *map(str, args)], capture_output=True)
    if result.returncode:
        # Never echo OpenSSL output. It can name key files.
        raise ValueError(f"OpenSSL {args[0]} failed")
    return result.stdout


def public_key(private):
    der = openssl("pkey", "-in", private, "-pubout", "-outform", "DER")
    if len(der) != 44 or not der.startswith(SPKI):
        raise ValueError("Expected an Ed25519 key")
    return der[len(SPKI):]


def payload(table, version, now):
    """Turn a checked bundled table into the bytes that get signed."""
    site_protection.check(table, now)
    if not 1 <= version <= MAX_VERSION:
        raise ValueError("Version out of range")
    collected = int(re.search(r"kCollected = (\d+);", table)[1])
    canary = hashlib.sha256(site_protection.CANARY.encode()).hexdigest()[:32]
    # The test address belongs to the browser, not to published data.
    keys = [key for key in re.findall(r'^    "([0-9a-f]{32})",$', table, re.M) if key != canary]
    notices = html.unescape(table.split('R"LICENSE(')[1].split(')LICENSE"')[0]).strip().encode() + b"\n"
    lines = [MAGIC, f"version: {version}", f"collected: {collected}",
             f"expires: {collected + LIFETIME}", f"count: {len(keys)}"]
    for name, url in site_protection.SOURCES.items():
        digest = re.search(rf"^// {re.escape(name)} SHA256 ([0-9a-f]{{64}})$", table, re.M)[1]
        lines.append(f"source: {name} {digest} {url}")
    lines.append(f"notices: {len(notices)}")
    return ("\n".join(lines) + "\n").encode() + notices + "".join(key + "\n" for key in keys).encode()


def sign(data, key_id, private):
    if not KEY_ID.fullmatch(key_id):
        raise ValueError("Invalid key ID")
    if Path(private).resolve().is_relative_to(site_protection.ROOT):
        raise ValueError("Keep the signing key outside this repository")
    with tempfile.TemporaryDirectory() as directory:
        message = Path(directory) / "payload"
        message.write_bytes(data)
        signature = openssl("pkeyutl", "-sign", "-rawin", "-inkey", private, "-in", message)
    if len(signature) != 64:
        raise ValueError("Unexpected signature size")
    return f"signature: {key_id} {signature.hex()}\n".encode() + data


def verify(file, key_id, public, now):
    """Check the signature first, then structure and dates. Returns the version."""
    if len(file) > MAX_BYTES:
        raise ValueError("Oversized update")
    envelope, _, data = file.partition(b"\n")
    match = re.fullmatch(rb"signature: ([a-z0-9-]{1,32}) ([0-9a-f]{128})", envelope)
    if not match or match[1].decode() != key_id or len(public) != 32:
        raise ValueError("Unknown signing key")
    with tempfile.TemporaryDirectory() as directory:
        paths = [Path(directory) / name for name in ("payload", "signature", "public")]
        for path, content in zip(paths, (data, bytes.fromhex(match[2].decode()), SPKI + public)):
            path.write_bytes(content)
        openssl("pkeyutl", "-verify", "-rawin", "-pubin", "-keyform", "DER",
                "-inkey", paths[2], "-in", paths[0], "-sigfile", paths[1])
    text = data.decode()
    header = PAYLOAD.match(text)
    if not header:
        raise ValueError("Malformed update")
    version, collected, expires, count, notices = (int(header[i]) for i in (1, 2, 3, 4, 6))
    body = data[len(header[0].encode()):]
    table = body[notices:].decode()
    keys = table.splitlines()
    if (len(body) != notices + 33 * count or len(keys) != count or not 100 <= count <= 50000
            or not re.fullmatch(r"(?:[0-9a-f]{32}\n)+", table) or keys != sorted(set(keys))):
        raise ValueError("Malformed update table")
    age = now.timestamp() - collected
    if not 0 < expires - collected <= LIFETIME or not -86400 <= age < expires - collected:
        raise ValueError("Update is expired or dated in the future")
    return version


def build(table, version, key_id, private, public, now, previous=None):
    if previous is not None and version <= verify_version(previous, key_id, public):
        raise ValueError("Version must be higher than the previous update")
    file = sign(payload(table, version, now), key_id, private)
    # Fails here if the private key does not match the pinned public key.
    if verify(file, key_id, public, now) != version:
        raise ValueError("Unexpected version")
    return file


def verify_version(file, key_id, public):
    """The authenticated version of an earlier update, which may have expired."""
    collected = re.search(rb"^collected: ([1-9]\d{0,11})$", file[:1024], re.M)
    if not collected:
        raise ValueError("Malformed previous update")
    return verify(file, key_id, public, datetime.fromtimestamp(int(collected[1]), timezone.utc))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    make = commands.add_parser("build", help="Sign the committed snapshot")
    check = commands.add_parser("verify", help="Check an existing update")
    for command in (make, check):
        command.add_argument("file", type=Path)
        command.add_argument("--key-id", required=True)
        command.add_argument("--public-key", required=True, type=bytes.fromhex, help="64 hex digits")
    make.add_argument("--private-key", required=True, type=Path, help="PEM file outside this repository")
    make.add_argument("--version", required=True, type=int)
    history = make.add_mutually_exclusive_group(required=True)
    history.add_argument("--previous", type=Path, help="Last published update, to enforce a higher version")
    history.add_argument("--first", action="store_true", help="State that nothing was published before")
    args = parser.parse_args()
    now = datetime.now(timezone.utc)
    if args.command == "build":
        previous = None if args.first else args.previous.read_bytes()
        site_protection.replace_file(args.file, build(
            site_protection.TABLE.read_text(), args.version, args.key_id,
            args.private_key, args.public_key, now, previous))
    print(f"Verified update version {verify(args.file.read_bytes(), args.key_id, args.public_key, now)}.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as error:
        sys.exit(str(error))

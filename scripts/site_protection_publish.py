#!/usr/bin/env python3
# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
"""Prepare, sign and check the phishing list that released builds download.

  rehearse  Run the whole workflow on this machine with throwaway keys.
  status    Check the published list. Fails when it needs attention.
  prepare   Download both provider lists into a candidate and describe it.
  publish   Sign a reviewed candidate into a local copy of the published site.

Nothing here uploads. After `publish`, a person pushes the site folder.
`status`, `prepare` and `publish` do nothing until an address and keys are
pinned in personal/site_protection_channel.inc. See docs/PUBLISHING_LISTS.md.
"""
import argparse
from datetime import datetime, timedelta, timezone
from functools import partial
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import threading
from urllib.error import URLError

import site_protection
import site_protection_feed as feed

REFRESH_AFTER = timedelta(days=7)
# A normal week changes a fraction of the list. More needs a person to look.
MAX_CHANGE = 0.5


def read_signed(file, keys, now):
    """Verify with whichever pinned key signed it. Returns (version, collected, hosts)."""
    match = re.match(rb"signature: ([a-z0-9-]{1,32}) ", file)
    key_id = match[1].decode() if match else ""
    if key_id not in keys:
        raise ValueError("Signed by a key that is not pinned")
    version = feed.verify(file, key_id, keys[key_id], now)
    return version, *describe(file)


def describe(file):
    collected = int(re.search(rb"^collected: (\d+)$", file, re.M)[1])
    count = int(re.search(rb"^count: (\d+)$", file, re.M)[1])
    return collected, set(file[-33 * count:].decode().split())


def published(site, channel, first):
    """The current list in the site folder, which may have expired."""
    path = site / channel.name
    if first:
        if path.exists():
            raise ValueError("A list is already published. Leave out --first")
        return None
    if not path.exists():
        raise ValueError("No published list in the site folder. Update it, or pass --first")
    file = path.read_bytes()
    collected = re.search(rb"^collected: ([1-9]\d{0,10})$", file[:1024], re.M)
    if not collected:
        raise ValueError("The published list is damaged")
    # Authenticate it at the time it was made.
    return read_signed(file, channel.keys, datetime.fromtimestamp(int(collected[1]), timezone.utc))


def compare(table, previous):
    """Hosts in a candidate, how many were added and removed, and the share changed."""
    _, hosts = describe(feed.payload(table, 1, table_date(table)))
    if previous is None:
        return len(hosts), len(hosts), 0, 0.0
    old = previous[2]
    added, removed = len(hosts - old), len(old - hosts)
    return len(hosts), added, removed, max(added, removed) / len(old)


def table_date(table):
    match = re.search(r"kCollected = (\d{1,11});", table)
    if not match:
        raise ValueError("Unreadable candidate")
    return datetime.fromtimestamp(int(match[1]), timezone.utc)


def prepare(site, candidate, channel, now, first=False):
    previous = published(site, channel, first)
    site_protection.refresh(now, candidate)
    return compare(candidate.read_text(), previous)


def publish(site, candidate, channel, key_id, private, now, first=False, accept_change=False):
    """Sign, verify as a browser would, then replace the published file. Returns the version."""
    if key_id not in channel.keys:
        raise ValueError("That key ID is not pinned in the channel file")
    previous = published(site, channel, first)
    table = candidate.read_text()
    site_protection.check(table, now)
    if previous and table_date(table).timestamp() < previous[1]:
        raise ValueError("Browsers would ignore data older than the published list")
    if compare(table, previous)[3] > MAX_CHANGE and not accept_change:
        raise ValueError("More than half of the list changed. Review it, then pass --accept-change")
    version = previous[0] + 1 if previous else 1
    # Fails if the private key does not belong to the pinned public key.
    file = feed.build(table, version, key_id, private, channel.keys[key_id], now)
    site_protection.replace_file(site / channel.name, file)
    return version


def status(channel, now, fetch=partial(site_protection.fetch, limit=feed.MAX_BYTES)):
    """Download the public file without credentials and check it as a browser would."""
    version, collected, hosts = read_signed(fetch(channel.url), channel.keys, now)
    age = now - datetime.fromtimestamp(collected, timezone.utc)
    message = f"Version {version}, {len(hosts)} hosts, collected {age.total_seconds() / 86400:.1f} days ago."
    if age >= REFRESH_AFTER:
        raise ValueError(message + " Publish a new list.")
    return message


# Rehearsal. Everything below uses throwaway keys, invented hosts and loopback.

class Site(BaseHTTPRequestHandler):
    """A static host that can also misbehave."""

    def do_GET(self):
        server = self.server
        server.requests.append((self.path, dict(self.headers)))
        path = server.site / self.path.lstrip("/")
        if server.fault == "redirect":
            self.send_response(302)
            self.send_header("Location", "/elsewhere")
            self.end_headers()
        elif server.fault == "error" or not path.is_file():
            self.send_error(503 if server.fault else 404)
        else:
            data = path.read_bytes()
            self.send_response(200)
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data[:len(data) // 2] if server.fault == "truncate" else data)

    def log_message(self, *args):
        pass


class Client:
    """One installed browser: the production C++ rules with OpenSSL signatures."""

    def __init__(self, binary, folder, keys):
        self.binary, self.folder = binary, folder
        self.keys = [f"{name}={key.hex()}" for name, key in keys.items()]
        folder.mkdir()

    def _run(self, action, now, *args):
        return subprocess.run(
            [self.binary, action, self.folder, str(int(now.timestamp())), *args, "--", *self.keys],
            check=True, capture_output=True, text=True).stdout.strip()

    def update(self, url, now):
        """"saved N", "not needed N" or "rejected N", with the version then in use."""
        try:
            data = site_protection.fetch(url, feed.MAX_BYTES)
        except (OSError, ValueError, URLError):
            return "no download " + self.version(now)
        incoming = self.folder / "incoming"
        incoming.write_bytes(data)
        return self._run("accept", now, incoming)

    def version(self, now):
        return self._run("version", now)

    def blocks(self, host, now):
        return self._run("contains", now, site_protection.digest(host)) == "yes"


def build_client(folder):
    compiler = shutil.which("clang++") or shutil.which("g++")
    if not compiler:
        raise ValueError("A C++20 compiler is required")
    root = site_protection.ROOT
    binary = folder / "client"
    subprocess.run([compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I", root,
                    root / "personal/site_protection_list.cc", root / "personal/site_protection_store.cc",
                    root / "tests/site_protection_client.cc", "-o", binary], check=True)
    return binary


def example_table(now, *extra):
    names = [*extra, *(f"shared{i}.example.org" for i in range(140))]
    return site_protection.build({
        provider: "\n".join([*names, *(f"only{j}-{i}.example.org" for i in range(10000))]).encode()
        for j, provider in enumerate(site_protection.SOURCES)}, now)


def rehearse(report=print):
    """Raises on the first thing that does not go as documented."""
    def expect(what, actual, wanted):
        if actual != wanted:
            raise ValueError(f"{what}: expected {wanted!r}, got {actual!r}")
        report(f"ok  {what}")

    def refuses(what, action, reason):
        try:
            action()
        except ValueError as error:
            if re.search(reason, str(error)):
                report(f"ok  {what}")
                return
            raise
        raise ValueError(f"{what}: was allowed")

    start = datetime(2026, 1, 5, tzinfo=timezone.utc)
    day = timedelta(days=1)
    with tempfile.TemporaryDirectory(prefix="dandy-list-rehearsal-") as directory:
        work = Path(directory)
        binary = build_client(work)
        site, candidate = work / "site", work / "candidate.inc"
        site.mkdir()
        private = {name: work / f"{name}.pem" for name in ("daily", "spare", "stranger")}
        for path in private.values():
            feed.openssl("genpkey", "-algorithm", "ed25519", "-out", path)
        public = {name: feed.public_key(path) for name, path in private.items()}
        server = ThreadingHTTPServer(("127.0.0.1", 0), Site)
        server.site, server.fault, server.requests = site, None, []
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            channel = feed.Channel(f"http://127.0.0.1:{server.server_port}/list-v1.txt",
                                   {name: public[name] for name in ("daily", "spare")})

            def release(now, *extra, key="daily", **options):
                candidate.write_text(example_table(now, *extra))
                return publish(site, candidate, channel, key, private[key], now, **options)

            refuses("A missing published list is never assumed to be the first",
                    lambda: release(start), "--first")
            expect("First list signed", release(start, "bad.example.org", first=True), 1)
            browser = Client(binary, work / "browser", channel.keys)
            expect("Browser downloads and saves it", browser.update(channel.url, start), "saved 1")
            expect("Listed site is blocked", browser.blocks("bad.example.org", start), True)
            expect("Asking again changes nothing", browser.update(channel.url, start), "not needed 1")
            first_file = (site / channel.name).read_bytes()

            now = start + 5 * day
            expect("Weekly refresh gets the next version", release(now, "bad.example.org", "false-report.example.org"), 2)
            expect("Browser moves to it", browser.update(channel.url, now), "saved 2")
            expect("False report is blocked", browser.blocks("false-report.example.org", now), True)
            expect("Correction published", release(now, "bad.example.org"), 3)
            expect("Browser receives the correction", browser.update(channel.url, now), "saved 3")
            expect("False report is no longer blocked", browser.blocks("false-report.example.org", now), False)
            expect("Real report stays blocked", browser.blocks("bad.example.org", now), True)

            good = (site / channel.name).read_bytes()
            for fault in ("redirect", "error", "truncate"):
                server.fault = fault
                expect(f"Host fault keeps the current list: {fault}", browser.update(channel.url, now), "no download 3")
            server.fault = None
            for what, data in (("an old list served again", first_file), ("a changed byte", good[:-2] + b"0\n"),
                               ("an empty file", b""), ("a web page", b"<html></html>")):
                (site / channel.name).write_bytes(data)
                expect(f"Browser refuses {what}", browser.update(channel.url, now), "rejected 3")
            stranger = feed.build(example_table(now), 9, "daily", private["stranger"], public["stranger"], now)
            (site / channel.name).write_bytes(stranger)
            expect("Browser refuses another signer using our key's name",
                   browser.update(channel.url, now), "rejected 3")
            refuses("Publishing on top of a damaged file stops", lambda: release(now), "OpenSSL|pinned|damaged")
            (site / channel.name).write_bytes(good)

            candidate.write_text(example_table(now))
            refuses("Private key that does not match the pinned key",
                    lambda: publish(site, candidate, channel, "daily", private["stranger"], now), "OpenSSL")
            refuses("Key that is not pinned",
                    lambda: publish(site, candidate, channel, "stranger", private["stranger"], now), "not pinned")
            candidate.write_text(example_table(now - day))
            refuses("Candidate older than the published list",
                    lambda: publish(site, candidate, channel, "daily", private["daily"], now), "older")
            refuses("Sudden large change needs review",
                    lambda: release(now, *(f"new{i}.example.org" for i in range(200))), "accept-change")
            expect("Refused releases leave the published file alone", (site / channel.name).read_bytes() == good, True)
            expect("Status passes for a current list", status(channel, now + day).split(",")[0], "Version 3")
            refuses("Status fails when a refresh is due", lambda: status(channel, now + 7 * day), "Publish a new list")

            now += 6 * day
            expect("Spare key takes over after the daily key is lost", release(now, "bad.example.org", key="spare"), 4)
            expect("Installed browser accepts the spare key", browser.update(channel.url, now), "saved 4")
            (site / channel.name).write_bytes(good)
            expect("The replaced list cannot come back", browser.update(channel.url, now), "rejected 4")

            fixed = Client(binary, work / "fixed", {"spare": public["spare"]})
            shutil.copy(work / "browser/list", work / "fixed/list")
            stolen = feed.build(example_table(now), 10**14, "daily", private["daily"], public["daily"], now)
            (site / channel.name).write_bytes(stolen)
            expect("An app without a stolen key refuses its lists", fixed.update(channel.url, now), "rejected 4")

            late = now + 31 * day
            expect("With no new list, the saved one expires", browser.version(late), "none")
            expect("Each browser request names only the list",
                   {path for path, _ in server.requests} - {"/list-v1.txt"}, set())
        finally:
            server.shutdown()
            server.server_close()
    report("Rehearsal passed. Its keys and lists were deleted.")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("rehearse")
    commands.add_parser("status")
    for name in ("prepare", "publish"):
        command = commands.add_parser(name)
        command.add_argument("--site", required=True, type=Path, help="Local copy of the published site")
        command.add_argument("--candidate", required=True, type=Path, help="File for the reviewed, unsigned list")
        command.add_argument("--first", action="store_true", help="State that nothing was published before")
        if name == "publish":
            command.add_argument("--key-id", required=True)
            command.add_argument("--private-key", required=True, type=Path, help="PEM file outside this repository")
            command.add_argument("--accept-change", action="store_true", help="State that a large change was reviewed")
    args = parser.parse_args()
    if args.command == "rehearse":
        rehearse()
        return
    channel = feed.channel()
    if not channel:
        print("Automatic list updates are off. No address or keys are pinned.")
        if args.command != "status":
            raise ValueError("Nothing was done")
        return
    now = datetime.now(timezone.utc)
    if args.command == "status":
        print(status(channel, now))
    elif args.command == "prepare":
        count, added, removed, share = prepare(args.site, args.candidate, channel, now, args.first)
        print(f"{count} hosts. {added} added, {removed} removed ({share:.0%} change). Nothing is signed yet.")
        print("If the change looks ordinary, run publish. Fix a false report in "
              "config/site_protection_exceptions.txt, then prepare again.")
    else:
        version = publish(args.site, args.candidate, channel, args.key_id, args.private_key, now,
                          args.first, args.accept_change)
        print(f"Signed version {version} into {args.site / channel.name}. It is not public until you push that "
              "folder. Then run status.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as error:
        sys.exit(str(error))

#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Unattended publisher. Only the signing Mac runs this, never a Dandy client."""
from datetime import datetime, timedelta, timezone
import fcntl
from pathlib import Path
import re
import shlex
import subprocess
import tempfile

import site_protection as source
import site_protection_feed as feed
import site_protection_publish as publisher

URL = "https://dannykim32.github.io/dandy-lists/hosts.txt"
REMOTE = "git@github.com:dannykim32/dandy-lists.git"
BRANCH = "refs/heads/pages"
# Refresh daily. The maximum acceptable age is still set by the publisher.
INTERVAL = timedelta(days=1)
IDENTITY = "19853483+dannykim32@users.noreply.github.com"
# https://docs.github.com/en/authentication/keeping-your-account-and-data-secure/githubs-ssh-key-fingerprints
KNOWN_HOST = "github.com ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIOMqqnkVzrm0SdG6UOoqKLsabgH5C9okWi0dh2l9GKJl\n"


class Pages:
    """Ephemeral Git directory. Never check out files, hooks or scripts from Pages."""

    def __init__(self, root, work):
        self.work = work
        ssh = ["/usr/bin/ssh", "-F", "/dev/null", "-oBatchMode=yes", "-oIdentitiesOnly=yes",
               "-oIdentityAgent=none", "-oStrictHostKeyChecking=yes", "-oConnectTimeout=25",
               "-oGlobalKnownHostsFile=/dev/null", "-oUserKnownHostsFile=" + str(root / "known_hosts"),
               "-i", str(root / "deploy")]
        self.env = dict(HOME=str(work), PATH="/usr/bin:/bin", GIT_SSH_COMMAND=shlex.join(ssh),
                        GIT_TERMINAL_PROMPT="0", GIT_CONFIG_NOSYSTEM="1", GIT_CONFIG_GLOBAL="/dev/null",
                        GIT_AUTHOR_NAME="Dandy Lists", GIT_COMMITTER_NAME="Dandy Lists",
                        GIT_AUTHOR_EMAIL=IDENTITY, GIT_COMMITTER_EMAIL=IDENTITY)
        self.git("init", "-q", "--template=", "-b", "pages")

    def git(self, *args):
        return subprocess.run(["/usr/bin/git", *args], cwd=self.work, env=self.env,
                              capture_output=True, check=True, timeout=120).stdout

    def current(self):
        refs = self.git("ls-remote", "--refs", REMOTE)
        if not refs:
            return None
        if not re.search(rb"\trefs/heads/pages$", refs, re.M):
            raise ValueError("Expected an empty repository or an existing pages branch")
        self.git("fetch", "-q", "--no-tags", "--depth=1", REMOTE, BRANCH)
        self.git("update-ref", BRANCH, "FETCH_HEAD")
        if set(self.git("ls-tree", "--name-only", "HEAD").splitlines()) != {
                b".nojekyll", b"README.md", b"hosts.txt"}:
            raise ValueError("Unexpected files on the pages branch")
        if int(self.git("cat-file", "-s", "HEAD:hosts.txt")) > feed.MAX_BYTES:
            raise ValueError("Oversized published file")
        return self.git("show", "HEAD:hosts.txt")

    def push(self, site, data):
        for name in (".nojekyll", "README.md"):
            (self.work / name).write_bytes((site / name).read_bytes())
        (self.work / "hosts.txt").write_bytes(data)
        self.git("add", "--", ".nojekyll", "README.md", "hosts.txt")
        self.git("commit", "-q", "-m", "Refresh Dandy phishing list")
        if b"gmail" in self.git("log", "--branches", "--tags", "--format=%ae %ce"):
            raise ValueError("Unsafe commit identity")
        self.git("push", "--quiet", REMOTE, "HEAD:" + BRANCH)


def signed_refresh(root, channel, previous, now, sign):
    """Rebuild from the two feeds. No overrides for unattended publishing."""
    with tempfile.TemporaryDirectory() as tmp:
        candidate = Path(tmp) / "candidate"
        source.refresh(now, candidate)
        table = candidate.read_text()
    source.check(table, now)
    if previous:
        if publisher.compare(table, previous)[3] > publisher.MAX_CHANGE:
            raise ValueError("Large list change needs review")
        old = (root / "site/hosts.txt").read_bytes()
        for name in source.SOURCES:
            digest = re.search(rf"^// {re.escape(name)} SHA256 ([0-9a-f]{{64}})$", table, re.M)[1]
            if f"source: {name} {digest} ".encode() in old:
                age = now - datetime.fromtimestamp(previous[1], timezone.utc)
                if age >= publisher.REFRESH_AFTER:
                    raise ValueError(
                        f"Published version {previous[0]} reached the "
                        f"{publisher.REFRESH_AFTER.days}-day freshness limit. "
                        f"{name} has not changed since publication."
                    )
                return None
    version = previous[0] + 1 if previous else 1
    payload = feed.payload(table, version, now)
    signature = sign(payload)
    data = f"signature: weekly {signature.hex()}\n".encode() + payload
    if feed.verify(data, "weekly", channel.keys["weekly"], now) != version:
        raise ValueError("Cannot verify new signature")
    return data


def sync(root, channel, pages, sign, now, *, first=False):
    """Persist a verified, signed transaction before pushing. Retry only identical bytes."""
    if channel.url != URL or set(channel.keys) != {"weekly", "recovery"}:
        raise ValueError("Missing or unexpected channel")
    site = root / "site"
    current = site / channel.name
    pending = root / "pending"
    previous = publisher.published(site, channel, not current.exists())
    if previous:
        age = now.timestamp() - previous[1]
        if age < 0:
            raise ValueError("Published date is in the future. Check the clock")
        if not pending.exists() and current.read_bytes() != source.fetch(channel.url, limit=feed.MAX_BYTES):
            raise ValueError("Pages has not served the expected file yet. Check the deployment")
        if age < INTERVAL.total_seconds() and not pending.exists():
            return f"Verified published version {previous[0]}"
    elif not first:
        raise ValueError("Run the explicit first publication before scheduling")

    remote = pages.current()
    prior = current.read_bytes() if previous else None
    if pending.exists():
        data = pending.read_bytes()
        version, collected, _ = publisher.read_signed(data, channel.keys, now)
        if data != prior and (version != (previous[0] + 1 if previous else 1)
                              or (previous and collected <= previous[1])):
            raise ValueError("Pending list does not follow the last published version")
        if remote != prior and remote != data:
            raise ValueError("Unexpected remote version. Review before retrying")
    else:
        if remote != prior:
            raise ValueError("Unexpected remote version. Refusing to overwrite it")
        data = signed_refresh(root, channel, previous, now, sign)
        if data is None:
            return f"Waiting for both feeds to change. Kept published version {previous[0]}"
        source.replace_file(pending, data)
    if remote != data:
        pages.push(site, data)
    pending.replace(current)
    return "Pushed list. Verify Pages after deployment"


def run(root, *, first=False):
    with (root / "lock").open("a") as lock, tempfile.TemporaryDirectory() as work:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)

        def sign(message):
            return subprocess.run([root / "signer", "sign"], input=message, capture_output=True,
                                  check=True, timeout=30).stdout

        channel = feed.channel(root / "channel.inc")
        if channel.url != URL or set(channel.keys) != {"weekly", "recovery"}:
            raise ValueError("Wrong channel in installed publisher")
        pages = Pages(root, Path(work))
        now = datetime.now(timezone.utc)
        probe = root / "check-job"
        if probe.exists():
            # First launch under launchd must have both Git and noninteractive
            # Keychain access. Re-sign only the existing authenticated payload.
            data = (root / "site/hosts.txt").read_bytes()
            publisher.read_signed(data, channel.keys, now)
            if pages.current() != data:
                raise ValueError("Background Git check failed")
            payload = data.partition(b"\n")[2]
            confirmed = b"signature: weekly " + sign(payload).hex().encode() + b"\n" + payload
            feed.verify(confirmed, "weekly", channel.keys["weekly"], now)
            if source.fetch(channel.url, limit=feed.MAX_BYTES) != data:
                raise ValueError("Background Pages check failed")
            probe.unlink()
            return "Verified background signing, repository access and Pages"
        return sync(root, channel, pages, sign, now, first=first)

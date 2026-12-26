#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Check the build that Dandy's update feed offers, not the source checkout.

Read-only. Exit 0 means nothing needs attention, 1 that a check could not run,
2 that a person should review something, and 3 that public release records are
missing or disagree. docs/SHIPPED_RELEASE_CHECK.md says what to do for each.
"""
import base64
from datetime import datetime, timedelta, timezone
import http.client
import json
import os
import re
import sys
import time
from urllib.error import HTTPError
from urllib.parse import urlsplit
from urllib.request import Request, build_opener
import xml.etree.ElementTree as ET

from check_upstream_release import ROOT, summarize, validate_source, version_parts
from chromium import BUNDLE_ID
from dandy_updates import FEED, NS, RELEASES
from site_protection import TABLE, RefuseRedirects

REPOSITORY = "dannykim32/dandy-browser"
API = f"https://api.github.com/repos/{REPOSITORY}"
RAW = f"https://raw.githubusercontent.com/{REPOSITORY}"
HOSTS = {"api.github.com", "raw.githubusercontent.com", "versionhistory.googleapis.com"}
MAX_BYTES = 2 * 1024 * 1024
SOCKET_TIMEOUT = 15
MAX_SECONDS = 90  # For the whole run. The daily job stops after three minutes.
# HealthAt() in personal/site_protection_list.cc. A test compares the numbers.
OUTDATED_DAYS, UNUSABLE_DAYS, SKEW_DAYS = 14, 30, 1
DOWNLOAD = re.compile(
    re.escape(RELEASES) + r"/(?P<tag>v0\.1\.0-beta\.(?P<beta>[1-9]\d?))/"
    r"(?P<stem>Dandy-Browser-(?P<version>\d+(?:\.\d+){3})-[0-9a-f]{12}-mac-arm64)\.zip")


class Unavailable(Exception):
    """A check could not run. Nothing is known about the release."""


class Inconsistent(Exception):
    """Public release records are missing, malformed or disagree."""


class Missing(Inconsistent):
    """The server answered that the record does not exist."""


class Client:
    """Bounded GET requests to three named hosts, without redirects."""

    def __init__(self, token=None):
        self.token = token
        self.deadline = time.monotonic() + MAX_SECONDS

    def __call__(self, url):
        parts = urlsplit(url)
        if parts.scheme != "https" or parts.netloc not in HOSTS:
            raise ValueError("Refusing a request to an unexpected address")
        headers = {"User-Agent": "dandy-release-check"}
        if self.token and parts.netloc == "api.github.com":
            headers["Authorization"] = f"Bearer {self.token}"
        return self.read(Request(url, headers=headers), parts.netloc)

    def read(self, request, host):
        data = bytearray()
        try:
            remaining = self.deadline - time.monotonic()
            if remaining <= 0:
                raise Unavailable("The whole check took too long")
            with build_opener(RefuseRedirects).open(
                    request, timeout=min(SOCKET_TIMEOUT, remaining)) as response:
                expected = response.headers.get("Content-Length")
                while chunk := response.read1(65536):
                    data += chunk
                    if len(data) > MAX_BYTES:
                        raise Unavailable(f"{host} sent an oversized response")
                    if time.monotonic() > self.deadline:
                        raise Unavailable("The whole check took too long")
            if expected is not None and len(data) != int(expected):
                raise Unavailable(f"{host} sent an incomplete response")
        except HTTPError as error:
            error.close()
            if error.code == 404:
                raise Missing(f"{host} has no such record") from error
            hint = " (possibly its hourly request limit)" if error.code in (403, 429) else ""
            raise Unavailable(f"{host} answered HTTP {error.code}{hint}") from error
        except (OSError, ValueError, http.client.HTTPException) as error:
            raise Unavailable(f"{host}: {type(error).__name__}: {error}") from error
        return bytes(data)


def need(condition, message):
    if not condition:
        raise Inconsistent(message)


def get(fetch, url, what):
    try:
        return fetch(url)
    except Missing as error:
        raise Missing(f"{what}: {error}") from error
    except Unavailable as error:
        raise Unavailable(f"{what}: {error}") from error


def get_json(fetch, url, what):
    try:
        value = json.loads(get(fetch, url, what))
    except (ValueError, RecursionError) as error:
        raise Inconsistent(f"{what} is not valid JSON") from error
    need(isinstance(value, dict), f"{what} has an unexpected shape")
    return value


def offered_build(raw):
    """The one update in beta.xml, held to the shape dandy_updates.py writes."""
    need(b"<!DOCTYPE" not in raw and b"<!ENTITY" not in raw, "The update feed declares a DTD")
    try:
        channel = ET.fromstring(raw).find("channel")
    except (ET.ParseError, ValueError) as error:
        raise Inconsistent("The update feed is not valid XML") from error
    items = [] if channel is None else channel.findall("item")
    need(len(items) == 1, f"The update feed has {len(items)} updates, expected one")
    item = items[0]
    need(channel.findtext(NS + "bundleIdentifier") == BUNDLE_ID,
         "The update feed is for a different app")
    need(item.findtext(NS + "hardwareRequirements") == "arm64" and
         item.find(NS + "channel") is None,
         "The update is not offered to every Apple Silicon user")
    enclosures = item.findall("enclosure")
    need(len(enclosures) == 1, "The update needs exactly one download")
    match = DOWNLOAD.fullmatch(enclosures[0].get("url", ""))
    need(match, "The update's download address is not a Dandy release ZIP")
    size = enclosures[0].get("length", "")
    need(re.fullmatch(r"[1-9]\d{0,11}", size), "The update has no valid download size")
    try:
        signature = base64.b64decode(enclosures[0].get(NS + "edSignature", ""), validate=True)
    except ValueError:
        signature = b""
    need(len(signature) == 64, "The update has no signature, so Dandy would refuse it")
    build = ".".join(match["version"].split(".")[2:] + [match["beta"]])
    need(item.findtext(NS + "version") == build and
         item.findtext(NS + "shortVersionString") == match["version"],
         "The update's version, build number and download address disagree")
    return {"tag": match["tag"], "build": build, "version": match["version"],
            "stem": match["stem"], "url": match[0], "size": int(size)}


def check_assets(offer, release):
    need(release.get("tag_name") == offer["tag"], "GitHub returned a different release")
    need(release.get("draft") is False and release.get("published_at"),
         f"{offer['tag']} is not published")
    need(release.get("prerelease") is True, f"{offer['tag']} is not marked as a prerelease")
    assets = release.get("assets")
    need(isinstance(assets, list) and all(isinstance(item, dict) for item in assets),
         "The release has no readable asset list")
    ready = {item.get("name"): item for item in assets if item.get("state") == "uploaded"}
    for name in (offer["stem"] + ".zip", offer["stem"] + ".dmg", "SHA256SUMS"):
        need(name in ready, f"{offer['tag']} is missing {name}")
    archive = ready[offer["stem"] + ".zip"]
    need(archive.get("browser_download_url") == offer["url"],
         "The update feed and the release point to different downloads")
    need(archive.get("size") == offer["size"],
         "The update feed and the release give different download sizes")


def tag_commit(fetch, tag):
    ref = get_json(fetch, f"{API}/git/ref/tags/{tag}", "Release tag")
    need(ref.get("ref") == f"refs/tags/{tag}", "GitHub returned a different tag")
    target = ref.get("object")
    for final in (False, True):
        need(isinstance(target, dict) and re.fullmatch(r"[0-9a-f]{40}", str(target.get("sha"))),
             "The release tag has no valid target")
        if target.get("type") == "commit":
            return target["sha"]
        need(target.get("type") == "tag" and not final, "The release tag is not a commit")
        target = get_json(fetch, f"{API}/git/tags/{target['sha']}", "Annotated tag").get("object")


def read_source(lock, table):
    """Engine version and list collection time, read as text and never run."""
    try:
        version = json.loads(lock)["chromium"]["version"]
        version_parts(version)
    except (ValueError, KeyError, TypeError, RecursionError) as error:
        raise Inconsistent("chromium.lock.json has no valid version") from error
    times = re.findall(rb"^constexpr int64_t kCollected = (\d{1,11});$", table, re.M)
    need(len(times) == 1 and table.count(b"kCollected") == 1 and
         re.search(rb'^    "[0-9a-f]{32}",$', table, re.M),
         "reported_hosts.inc has no valid list or collection time")
    return version, datetime.fromtimestamp(int(times[0]), timezone.utc)


def health(collected, now):
    age = now - collected
    if age < -timedelta(days=SKEW_DAYS):
        return "future"
    if age >= timedelta(days=UNUSABLE_DAYS):
        return "expired"
    return "outdated" if age >= timedelta(days=OUTDATED_DAYS) else "active"


def stamp(when):
    return when.strftime("%Y-%m-%d %H:%M:%S UTC")


def age_text(age):
    hours = int(abs(age).total_seconds()) // 3600
    text = f"{hours // 24} days {hours % 24} hours"
    return text if age >= timedelta(0) else f"{text} in the future"


def read_checkout(root=ROOT):
    info = json.loads((root / "chromium.lock.json").read_text())["chromium"]
    table = root / TABLE.relative_to(ROOT)
    version, collected = read_source((root / "chromium.lock.json").read_bytes(), table.read_bytes())
    return info, version, collected


def list_alert(state, expires):
    refresh = "Refresh the list and ship a signed release."
    return {
        "active": None,
        "outdated": f"The shipped phishing list is outdated and stops working {stamp(expires)}. {refresh}",
        "expired": f"The shipped phishing list has expired and no longer blocks anything. {refresh}",
        "future": "The shipped phishing list is dated in the future, so Dandy ignores it. "
                  "Check this computer's clock, then the release.",
    }[state]


def version_alert(result):
    if result["behind_fully_rolled"]:
        return (f"The shipped engine is behind fully rolled Stable {result['latest_fully_rolled']}. "
                "Read the release notes, then update and ship.")
    if version_parts(result["latest_live"]) > version_parts(result["pinned"]):
        return (f"Stable {result['latest_live']} is in early rollout. Read its release notes for "
                "security fixes before waiting for full rollout.")
    return None


def inspect(fetch, now, say, checkout=read_checkout):
    """Print the report as evidence arrives. Returns the alerts and gaps."""
    alerts, gaps = [], []
    offer = offered_build(get(fetch, FEED, "Update feed"))
    say(f"Offered build:       {offer['build']} ({offer['tag']})")
    check_assets(offer, get_json(fetch, f"{API}/releases/tags/{offer['tag']}", "GitHub release"))
    commit = tag_commit(fetch, offer["tag"])
    say(f"Tag commit:          {commit}")
    version, collected = read_source(*(
        get(fetch, f"{RAW}/{commit}/{path}", f"Tagged {path}")
        for path in ("chromium.lock.json", "personal/reported_hosts.inc")))
    need(version == offer["version"], "The tag and the update feed name different engine versions")
    say(f"Shipped engine:      {version}")

    state = health(collected, now)
    outdated, expires = (collected + timedelta(days=days) for days in (OUTDATED_DAYS, UNUSABLE_DAYS))
    say(f"Shipped list:        {state}, collected {stamp(collected)}")
    say(f"  Age:               {age_text(now - collected)}")
    say(f"  Outdated from:     {stamp(outdated)}")
    say(f"  Stops working:     {stamp(expires)}")
    alerts.append(list_alert(state, expires))

    try:
        info, local_version, local_collected = checkout()
        validate_source(info["release_source"], info["platform"], info["channel"])
    except (OSError, ValueError, KeyError, TypeError, Inconsistent) as error:
        gaps.append(f"This checkout could not be read: {error}")
        return [alert for alert in alerts if alert], gaps
    say(f"Checkout engine:     {local_version} ({compare(version_parts(local_version), version_parts(version))})")
    say(f"Checkout list:       collected {stamp(local_collected)} ({compare(local_collected, collected)})")

    try:
        result = summarize(version, get_json(fetch, info["release_source"], "Chrome Stable data"))
    except (Unavailable, Inconsistent, ValueError) as error:
        gaps.append(f"Chrome Stable could not be compared: {error}")
    else:
        say(f"Stable, full:        {result['latest_fully_rolled']}")
        say(f"Stable, any rollout: {result['latest_live']}")
        alerts.append(version_alert(result))
    return [alert for alert in alerts if alert], gaps


def compare(local, shipped):
    if local == shipped:
        return "same as shipped"
    return "newer, not shipped yet" if local > shipped else "older than shipped"


def main(fetch=None, now=None, checkout=read_checkout, say=print):
    now = now or datetime.now(timezone.utc)
    say(f"Dandy shipped release check, {stamp(now)}")
    say("Compares public records only. It does not verify signatures or download the app.")
    say("")
    try:
        alerts, gaps = inspect(fetch or Client(os.environ.get("GITHUB_TOKEN")), now, say, checkout)
    except Unavailable as error:
        say(f"\nCHECK UNAVAILABLE: {error}")
        return 1
    except Inconsistent as error:
        say(f"\nRELEASE RECORDS DISAGREE: {error}")
        return 3
    say("")
    for alert in alerts:
        say(f"REVIEW NEEDED: {alert}")
    for gap in gaps:
        say(f"CHECK UNAVAILABLE: {gap}")
    if not alerts and not gaps:
        say("Nothing needs attention.")
    say("A version number alone does not show whether a security fix is missing.")
    return 2 if alerts else 1 if gaps else 0


if __name__ == "__main__":
    if len(sys.argv) > 1:
        print(__doc__.strip())
        sys.exit(0 if sys.argv[1:] in (["-h"], ["--help"]) else 1)
    sys.exit(main())

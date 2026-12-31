#!/usr/bin/env python3
"""Compare the source pin with Google's live Stable release feed.

This is a read-only maintenance prompt, not an updater or a security advisory
assessment. It never changes the lock file, checkout, browser, or profile.
"""

import argparse
import json
from pathlib import Path
import re
import sys
from urllib.parse import parse_qs, urlsplit
from urllib.request import urlopen


ROOT = Path(__file__).resolve().parents[1]
MAX_FEED_BYTES = 2 * 1024 * 1024
VERSION = re.compile(r"\d+\.\d+\.\d+\.\d+\Z")


def version_parts(value):
    if not isinstance(value, str) or not VERSION.fullmatch(value):
        raise ValueError(f"Invalid four-part Chrome version: {value!r}")
    return tuple(int(part) for part in value.split("."))


def validate_source(url, platform, channel):
    parsed = urlsplit(url)
    expected_path = (
        f"/v1/chrome/platforms/{platform}/channels/{channel}/versions/all/releases"
    )
    query = parse_qs(parsed.query)
    if (parsed.scheme != "https" or parsed.netloc != "versionhistory.googleapis.com"
            or parsed.path != expected_path
            or set(query) != {"filter", "order_by"}
            or query.get("filter") != ["endtime=none"]
            or query.get("order_by") != ["version desc"]):
        raise ValueError("Unexpected Chromium release_source; refusing network request")


def fetch_feed(url):
    with urlopen(url, timeout=15) as response:
        raw = response.read(MAX_FEED_BYTES + 1)
    if len(raw) > MAX_FEED_BYTES:
        raise ValueError("VersionHistory response is too large")
    return json.loads(raw)


def summarize(pin, feed):
    pinned = version_parts(pin)
    if not isinstance(feed, dict):
        raise ValueError("Malformed VersionHistory response")
    releases = feed.get("releases")
    if not isinstance(releases, list) or not releases:
        raise ValueError("VersionHistory returned no releases")
    if feed.get("nextPageToken"):
        raise ValueError("VersionHistory response is paginated; cannot conclude latest")
    live = []
    fully_rolled = []
    for item in releases:
        if not isinstance(item, dict):
            raise ValueError("Malformed VersionHistory release")
        version = item.get("version")
        parts = version_parts(version)
        fraction = item.get("fraction")
        pinnable = item.get("pinnable")
        if not isinstance(fraction, (int, float)) or isinstance(fraction, bool):
            raise ValueError("Malformed VersionHistory rollout fraction")
        if not 0 <= fraction <= 1 or not isinstance(pinnable, bool):
            raise ValueError("Malformed VersionHistory rollout state")
        serving = item.get("serving", {})
        if not isinstance(serving, dict):
            raise ValueError("Malformed VersionHistory serving interval")
        if serving.get("endTime"):
            continue
        if fraction > 0:
            live.append((parts, version))
        if fraction == 1 and pinnable:
            fully_rolled.append((parts, version))
    if not live or not fully_rolled:
        raise ValueError("No live, fully rolled, pinnable Stable release found")
    latest_live = max(live)[1]
    latest_full = max(fully_rolled)[1]
    return {
        "pinned": pin,
        "latest_fully_rolled": latest_full,
        "latest_live": latest_live,
        "behind_fully_rolled": pinned < version_parts(latest_full),
        "newer_staged": version_parts(latest_live) > version_parts(latest_full),
    }


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--snapshot", type=Path,
        help="Read an existing VersionHistory JSON response instead of the network",
    )
    parser.add_argument(
        "--include-staged", action="store_true",
        help="Also return 2 for newer partial rollouts that need early review",
    )
    parser.add_argument(
        "--windows-x64", action="store_true",
        help="Check Windows x64 Stable and flag a pin ahead of full rollout for review",
    )
    args = parser.parse_args(argv)
    try:
        info = json.loads((ROOT / "chromium.lock.json").read_text())["chromium"]
        pin = info["version"]
        version_parts(pin)
        platform = "win64" if args.windows_x64 else info["platform"]
        if args.snapshot:
            feed = json.loads(args.snapshot.read_text())
        else:
            url = info["release_source"]
            if args.windows_x64:
                url = url.replace(f"/platforms/{info['platform']}/", "/platforms/win64/")
            validate_source(url, platform, "stable" if args.windows_x64 else info["channel"])
            feed = fetch_feed(url)
        result = summarize(pin, feed)
        if args.windows_x64:
            prefix = "chrome/platforms/win64/channels/stable/versions/"
            for item in feed["releases"]:
                name = item.get("name")
                if not isinstance(name, str) or not name.startswith(prefix + item["version"] + "/releases/"):
                    raise ValueError("Unexpected platform or version in Windows feed")
    except (KeyError, OSError, ValueError, TypeError, json.JSONDecodeError) as error:
        print(f"Release check unavailable: {error}", file=sys.stderr)
        return 1
    print(f"Pinned Chromium: {result['pinned']}")
    label = "Windows x64" if args.windows_x64 else "macOS"
    print(f"Latest fully rolled, pinnable {label} Stable: {result['latest_fully_rolled']}")
    if result["newer_staged"]:
        print(f"Newer live version (not fully rolled and pinnable): {result['latest_live']}")
    if result["behind_fully_rolled"]:
        print("UPDATE NEEDED: review and repin Chromium before a broader release.")
        return 2
    if args.windows_x64 and result["latest_fully_rolled"] != pin:
        print("REVIEW NEEDED: the Windows pin is ahead of the fully rolled release.")
        return 2
    if args.include_staged and version_parts(result["latest_live"]) > version_parts(pin):
        print("REVIEW NEEDED: check release notes for security fixes before waiting for full rollout.")
        return 2
    print("Pin is not behind the fully rolled, pinnable release.")
    print("This feed does not assess security advisories or Chrome-only services.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

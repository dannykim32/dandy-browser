#!/usr/bin/env python3
"""Read-only Arc file inventory. A blocked report is NOT an importer or a backup."""

import argparse
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import tempfile

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_SOURCE = Path.home() / "Library/Application Support/Arc"


def audit(source):
    source = source.expanduser().resolve()
    errors = []

    def kind(path, directory=False):
        try:
            return path.is_dir() if directory else path.is_file()
        except OSError:
            errors.append("Some source paths could not be inspected.")
            return False

    user_data = source / "User Data" if kind(source / "User Data", True) else source
    # These are discovery hints, not an asserted Arc schema. No file contents,
    # credential databases, browser keychain items, or website URLs are read.
    sidebar = any(kind(root / name) for root in (source, user_data)
                  for name in ("StorableSidebar.json", "StorableSidebar.json.backup"))
    profiles = []
    try:
        candidates = list(user_data.iterdir()) if user_data.is_dir() else []
    except OSError:
        candidates = []
        errors.append("The source directory could not be listed.")
    for directory in candidates:
        if (directory.name == "Default" or directory.name.startswith("Profile ")) and kind(directory, True):
            profiles.append({
                "preferences": kind(directory / "Preferences"),
                "secure_preferences": kind(directory / "Secure Preferences"),
                "extensions": kind(directory / "Extensions", True),
                "cookies": kind(directory / "Cookies") or kind(directory / "Network/Cookies"),
                "passwords": kind(directory / "Login Data"),
                "history": kind(directory / "History"),
                "bookmarks": kind(directory / "Bookmarks"),
                "autofill": kind(directory / "Web Data"),
                "local_storage": kind(directory / "Local Storage", True),
                "indexed_db": kind(directory / "IndexedDB", True),
            })
    inventory = {
        "source_directory_found": kind(source, True),
        "sidebar_candidate_found": sidebar,
        "local_state_found": kind(user_data / "Local State"),
        "profile_directory_count": len(profiles),
        "profile_artifact_counts": {key: sum(p[key] for p in profiles) for key in (
            "preferences", "secure_preferences", "extensions", "cookies", "passwords",
            "history", "bookmarks", "autofill", "local_storage", "indexed_db")},
    }
    blockers = []
    if not sidebar or not profiles:
        blockers.append("A complete Arc source was not found: sidebar or profile files are missing from the selected directory.")
    blockers.extend(dict.fromkeys(errors))
    blockers.extend([
        "Arc schema and complete source inventory are unverified. File presence does not prove completeness.",
        "The WebKit prototype cannot preserve all Arc settings, Chromium extensions, credentials, and Arc-only features.",
        "Credential and website-storage migration into our Chromium identity has not been implemented or verified.",
        "Staged import, destination verification, atomic activation, and rollback have not been implemented. No import can run.",
    ])
    return {
        "report_version": 1,
        "generated_at": datetime.now(timezone.utc).isoformat(),
        "policy": "all-or-nothing", "status": "blocked", "ready": False,
        "source_modified": False, "import_applied": False,
        "inventory": inventory,
        "coverage": {category: "unverified" for category in (
            "spaces_profiles_and_associations", "folders_favorites_pins_and_tabs",
            "preferences_themes_shortcuts_and_site_permissions",
            "extensions_and_extension_state", "passwords_cookies_and_website_storage",
            "history_bookmarks_autofill_and_payment_data",
            "easels_boosts_split_views_and_other_arc_features")},
        "blockers": blockers,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=DEFAULT_SOURCE)
    parser.add_argument("--output", type=Path, default=ROOT / ".build/arc-import/audit.json")
    args = parser.parse_args()
    source, output = args.source.expanduser().resolve(), args.output.expanduser().resolve()
    # Never put even the audit report into the source browser directory.
    if output == source or source in output.parents:
        parser.error("The report must be written outside the Arc source directory.")
    report = audit(source)
    output.parent.mkdir(parents=True, exist_ok=True)
    name = None
    try:
        with tempfile.NamedTemporaryFile(mode="w", dir=output.parent, delete=False) as stream:
            name = stream.name  # mkstemp-created files are private (0600).
            json.dump(report, stream, indent=2)
            stream.write("\n")
        os.replace(name, output)
    finally:
        if name and os.path.exists(name):
            os.unlink(name)
    print(f"Arc import: BLOCKED (all-or-nothing). Found {report['inventory']['profile_directory_count']} profile directories.")
    print(f"Readiness report: {output}")
    print("No browser data was copied or modified.")


if __name__ == "__main__":
    main()

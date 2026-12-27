#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Install and operate the publisher on the personal Mac. No browser build needed."""
import argparse
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import plistlib
import shutil
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
import prepare_list_channel as prep
import site_protection as source
import site_protection_feed as feed
import weekly_lists as weekly

HOME = Path.home()
ROOT = HOME / ".dandy-list-publisher"
LABEL = "io.github.dannykim32.dandy-lists"
PLIST = HOME / "Library/LaunchAgents" / (LABEL + ".plist")
DOMAIN = f"gui/{os.getuid()}"
REPO = "dannykim32/dandy-lists"
FILES = ("scripts/weekly_mac.py", "scripts/weekly_lists.py", "scripts/prepare_list_channel.py",
         "scripts/site_protection.py", "scripts/site_protection_publish.py",
         "scripts/site_protection_feed.py", "config/site_protection_exceptions.txt",
         "licenses/Phishing.Database.txt", "licenses/PhishDestroy.txt")


def launch_agent(root, python, openssl):
    path = f"{Path(openssl).parent}:/usr/bin:/bin"
    return {
        "Label": LABEL,
        "ProgramArguments": [python, "-I", str(root / "scripts/weekly_mac.py"), "tick"],
        "EnvironmentVariables": {"PATH": path},
        "WorkingDirectory": str(root),
        "StartCalendarInterval": [{"Hour": h, "Minute": 17} for h in (0, 6, 12, 18)],
        "RunAtLoad": True, "ProcessType": "Background", "Umask": 0o077,
        "StandardErrorPath": str(root / "job-errors.log"),
    }


def require_mac_tools():
    if sys.platform != "darwin" or sys.version_info < (3, 11):
        raise ValueError("Use Python 3.11+ on the personal Mac")
    if not feed.openssl("version").startswith((b"OpenSSL 3.", b"OpenSSL 4.")):
        raise ValueError("Put Homebrew OpenSSL 3 or 4 on PATH first")


def setup(volume):
    require_mac_tools()
    volume = volume.resolve(strict=True)
    if (volume.parent != Path("/Volumes") or not volume.is_mount()
            or volume.stat().st_dev == HOME.stat().st_dev):
        raise ValueError("Choose a mounted, encrypted external backup volume under /Volumes")
    backup = volume / "dandy-recovery"
    if ROOT.is_symlink() or (ROOT.exists() and
        (ROOT.stat().st_uid != os.getuid() or ROOT.stat().st_mode & 0o077)):
        raise ValueError("Publisher folder must be private and owned by you")
    ROOT.mkdir(mode=0o700, exist_ok=True)
    if PLIST.exists() or (ROOT / "site").exists():
        raise ValueError("Already configured. Run publish or enable instead")
    # Freeze the reviewed files outside any mutable browser checkout.
    for name in FILES:
        target = ROOT / name
        target.parent.mkdir(exist_ok=True)
        shutil.copyfile(source.ROOT / name, target)
    signer = ROOT / "signer"
    if not signer.exists():
        subprocess.run(["/usr/bin/xcrun", "swiftc", source.ROOT / "scripts/weekly_signer.swift",
                        "-o", signer], check=True)
    subprocess.run([signer, "self-test"], check=True)
    public = subprocess.check_output([signer, "setup"])
    (ROOT / "weekly.pub").write_bytes(public)
    subprocess.run([signer, "check"], check=True, timeout=30)
    if not backup.exists():
        print("Create the recovery key. Enter a unique passphrase only into OpenSSL.", flush=True)
        prep.generate("recovery", backup)
    print("Eject and remount the backup, then press Return to test recovery.", flush=True)
    input()
    if not volume.is_mount():
        raise ValueError("Remount the backup and run setup again")
    prep.check_key("recovery", backup)
    shutil.copyfile(backup / "recovery.pub", ROOT / "recovery.pub")
    deploy = ROOT / "deploy"
    if not deploy.exists():
        subprocess.run(["/usr/bin/ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-C",
                        "dandy-lists-only", "-f", deploy], check=True)
    (ROOT / "known_hosts").write_text(weekly.KNOWN_HOST)
    template = ROOT / "channel.inc"
    template.write_text('constexpr std::string_view kChannelUrl = "";\n'
                        'constexpr std::string_view kChannelKeys = R"()";\n')
    prep.configure(weekly.URL, ROOT / "weekly.pub", ROOT / "recovery.pub", ROOT / "site", template)
    print("Eject and store the backup offline. Next run publish from this kit.")


def api(endpoint, method="GET", **fields):
    args = ["gh", "api", "--hostname", "github.com", "-X", method, endpoint]
    if fields:
        args.extend(["--input", "-"])
    result = subprocess.run(args, input=json.dumps(fields).encode() if fields else None,
                            capture_output=True, timeout=60)
    if result.returncode:
        if b"HTTP 404" in result.stderr:
            return None
        raise ValueError(f"GitHub refused {method} {endpoint}. Check gh auth and repo permissions")
    return json.loads(result.stdout)


def publish():
    """One-time foreground bootstrap. The scheduled job never calls gh."""
    require_mac_tools()
    if not (ROOT / "channel.inc").exists():
        raise ValueError("Run setup first")
    if (api("user") or {}).get("login") != REPO.split("/")[0]:
        raise ValueError("Use your personal dannykim32 GitHub login on this Mac")
    base = "repos/" + REPO
    repo = api(base)
    if repo and (repo["private"] or repo["full_name"] != REPO or repo.get("fork")):
        raise ValueError("Expected the dedicated public repository")
    print("Publish signed data in the public " + REPO + " repository, grant its deploy key write access "
          "and enable GitHub Pages.")
    if input("Type dandy-lists to continue: ").strip() != "dandy-lists":
        raise ValueError("Cancelled")
    if not repo:
        repo = api("user/repos", "POST", name="dandy-lists", private=False, auto_init=False,
                   description="Signed phishing list for opt-in updates in Dandy Browser")
        if not repo or repo["full_name"] != REPO:
            raise ValueError("Create an empty public dandy-lists repository and rerun publish")
    elif (not (ROOT / "pending").exists() and not (ROOT / "site/hosts.txt").exists()
            and api(base + "/branches") != []):
        raise ValueError("First publication requires an empty repository")
    pub = (ROOT / "deploy.pub").read_text().strip()
    keys = api(base + "/keys")
    if keys is None:
        raise ValueError("Need administrator access to configure the deploy key")
    if not any(k["key"].split()[:2] == pub.split()[:2] and not k["read_only"] for k in keys):
        if not api(base + "/keys", "POST", title="Dandy weekly publisher", key=pub, read_only=False):
            raise ValueError("Cannot register deploy key")
    if not (ROOT / "site/hosts.txt").exists() or (ROOT / "pending").exists():
        print(weekly.run(ROOT, first=True), flush=True)
    pages = api(base + "/pages")
    if not pages:
        pages = api(base + "/pages", "POST", source={"branch": "pages", "path": "/"})
    if not pages or pages.get("source", {}).get("branch") != "pages":
        raise ValueError("Set GitHub Pages to deploy the pages branch from /")
    print("Waiting for GitHub Pages to serve the exact signed bytes.", flush=True)
    for _ in range(20):
        try:
            if source.fetch(weekly.URL, limit=feed.MAX_BYTES) == (ROOT / "site/hosts.txt").read_bytes():
                print("Verified the deployed list.")
                return
        except (ValueError, OSError):
            pass
        time.sleep(12)
    raise ValueError("Deployment is pending. Retry enable in a few minutes")


def public_handoff():
    channel = feed.channel(ROOT / "channel.inc")
    if channel.url != weekly.URL or set(channel.keys) != {"weekly", "recovery"}:
        raise ValueError("Unexpected channel")
    print("Return only these two PUBLIC lines to the build Mac:")
    for role in ("weekly", "recovery"):
        print(role, channel.keys[role].hex())


def enable():
    require_mac_tools()
    if PLIST.exists():
        raise ValueError("Already installed. Use status or stop")
    job = launch_agent(ROOT, sys.executable, shutil.which("openssl"))
    # Verify the frozen copy with the same environment used by launchd.
    subprocess.run(job["ProgramArguments"], env=dict(job["EnvironmentVariables"], HOME=str(HOME)),
                   cwd=ROOT, check=True)
    PLIST.parent.mkdir(parents=True, exist_ok=True)
    with PLIST.open("xb") as out:
        plistlib.dump(job, out)
    probe = ROOT / "check-job"
    probe.touch()
    try:
        subprocess.run(["/bin/launchctl", "bootstrap", DOMAIN, PLIST], check=True)
    except Exception:
        PLIST.unlink()
        probe.unlink(missing_ok=True)
        raise
    # Some macOS sessions defer RunAtLoad. Start the check now, without
    # restarting a job that launchd already started.
    if probe.exists():
        subprocess.run(["/bin/launchctl", "kickstart", DOMAIN + "/" + LABEL], check=True)
    for _ in range(120):
        if not probe.exists():
            print("Verified background signing, Git and Pages.")
            public_handoff()
            return
        time.sleep(1)
    raise ValueError("Scheduled but background check is pending. Check status before shipping")


def tick():
    status = ROOT / "status.txt"
    old = status.read_text() if status.exists() else ""
    now = datetime.now(timezone.utc).isoformat()
    try:
        message = weekly.run(ROOT)
    except Exception as error:
        # Never record subprocess arguments, provider contents, or secret material.
        reason = str(error) if type(error) is ValueError else type(error).__name__
        status.write_text(f"Failed {now} {reason[:180]}\n")
        if not old.startswith("Failed"):
            subprocess.run(["/usr/bin/osascript", "-e",
                            'display notification "Check ~/.dandy-list-publisher/status.txt" '
                            'with title "Dandy list refresh failed"'], timeout=15)
        return 1
    status.write_text(f"OK {now} {message}\n")
    return 0


def main():
    os.umask(0o077)
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("setup").add_argument("volume", type=Path)
    commands.add_parser("install").add_argument("volume", type=Path)
    for action in ("publish", "enable", "tick", "status", "stop"):
        commands.add_parser(action)
    args = parser.parse_args()
    if args.command == "install":
        if PLIST.exists():
            raise ValueError("Already installed. Run status to check health and see the public keys")
        if not shutil.which("gh") or (api("user") or {}).get("login") != REPO.split("/")[0]:
            raise ValueError("Sign in to gh on the personal Mac as dannykim32 first")
        if not (ROOT / "channel.inc").exists():
            setup(args.volume)
        publish()
        enable()
    elif args.command == "setup":
        setup(args.volume)
    elif args.command == "publish":
        publish()
    elif args.command == "enable":
        enable()
    elif args.command == "tick":
        return tick()
    elif args.command == "status":
        print((ROOT / "status.txt").read_text().strip())
        check = subprocess.run(["/bin/launchctl", "print", DOMAIN + "/" + LABEL],
                               stdout=subprocess.DEVNULL)
        if check.returncode or (ROOT / "status.txt").read_text().startswith("Failed") or (ROOT / "check-job").exists():
            return 1
        public_handoff()
        return 0
    else:
        subprocess.run(["/bin/launchctl", "bootout", DOMAIN, PLIST], check=True)
        PLIST.unlink()
        (ROOT / "check-job").unlink(missing_ok=True)
        print("Schedule removed. Keys and the last list are intact.")


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, subprocess.SubprocessError) as exc:
        sys.exit(str(exc))

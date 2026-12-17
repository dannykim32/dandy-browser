#!/usr/bin/env python3
"""Catch startup crashes in a real Chromium window with a disposable profile.

This tests startup and first paint only. It does not replace interactive QA.
The test process owns its private profile and may be terminated on completion.
"""

import argparse
from pathlib import Path
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
EXECUTABLE = ROOT / ".chromium/src/out/Personal/Dandy.app/Contents/MacOS/Dandy"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--seconds", type=float, default=10)
    parser.add_argument("--keep-running", action="store_true")
    parser.add_argument("--profile", type=Path, help="Resume an existing profile below .build/profiles")
    args = parser.parse_args()
    if args.seconds < 5 or args.seconds > 60:
        parser.error("Choose 5–60 seconds for a startup smoke check")
    directory = ROOT / ".build/profiles"
    directory.mkdir(parents=True, exist_ok=True)
    if args.profile:
        profile = args.profile.resolve()
        if not profile.is_dir() or directory.resolve() not in profile.parents:
            parser.error("The resumed test profile must be inside .build/profiles")
    else:
        profile = Path(tempfile.mkdtemp(prefix="launch-smoke-", dir=directory))
    log = profile / "startup.log"
    process = None
    try:
        with log.open("wb") as output:
            command = [
                str(EXECUTABLE), "--user-data-dir=" + str(profile),
                "--no-first-run", "--enable-logging=stderr",
            ]
            if not args.profile:
                command.append("about:blank")
            process = subprocess.Popen(command, stdout=output, stderr=subprocess.STDOUT)
            deadline = time.monotonic() + args.seconds
            while time.monotonic() < deadline and process.poll() is None:
                time.sleep(0.1)
            contents = log.read_text(errors="replace")
            if process.poll() is not None or ":FATAL:" in contents:
                print(f"FAIL: browser exited={process.poll()}; log={log}")
                for line in contents.splitlines():
                    if ":FATAL:" in line:
                        print(line)
                return 1
            print(f"PASS: browser remained running for {args.seconds:g}s without a fatal log", flush=True)
            print(f"Test profile: {profile}", flush=True)
            print(f"Process: {process.pid}", flush=True)
            if args.keep_running:
                # Keep the exec session alive during interactive QA. Returning
                # would let terminal-session cleanup terminate the child.
                print("Waiting for interactive QA to close the test browser", flush=True)
                return 0 if process.wait() == 0 else 1
            return 0
    finally:
        if process is not None and process.poll() is None:
            process.terminate()
            try:
                process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=5)


if __name__ == "__main__":
    raise SystemExit(main())

# Copyright 2026 Personal Chromium Authors.
# SPDX-License-Identifier: MPL-2.0
"""Exercise native Mac startup, using a fresh disposable profile for each case."""

import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import time


def run(binary, label, delay=None, first_run=True, new_window=False):
    with tempfile.TemporaryDirectory(prefix="dandy-relaunch-") as folder:
        profile = Path(folder).resolve()
        args = [binary, f"--user-data-dir={profile}", "--use-mock-keychain",
                "--disable-background-networking", "--disable-component-update",
                "--no-default-browser-check", "--disable-sync",
                "--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE 127.0.0.1"]
        if not first_run:
            args.append("--no-first-run")
        # Launch the exact binary. 'open -a' could select the installed copy.
        with subprocess.Popen(args, stdout=subprocess.DEVNULL,
                              stderr=subprocess.DEVNULL) as first:
            try:
                if delay is not None:
                    time.sleep(delay)
                    second = args + (["--new-window"] if new_window else [])
                    subprocess.run(second, timeout=20, check=True,
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                # Give the native windows time to present and register before quit.
                time.sleep(4)
                if first.poll() is not None:
                    raise RuntimeError(f"{label}: initial browser exited early")
            finally:
                if first.poll() is None:
                    first.terminate()
                try:
                    first.wait(timeout=20)
                except subprocess.TimeoutExpired:
                    first.kill()
                    raise
        state = json.loads((profile / "Local State").read_text())
        count = len(state["personal"]["spaces"])
        if count != 1:
            raise RuntimeError(f"{label}: expected one saved Space, found {count}")
        print(f"PASS {label}: one saved Space", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bundle", type=Path)
    binary = parser.parse_args().bundle.resolve() / "Contents/MacOS/Dandy"
    run(binary, "first launch")
    run(binary, "rapid relaunch", delay=0.35)
    run(binary, "rapid relaunch without welcome", delay=0.35, first_run=False)
    run(binary, "relaunch after startup", delay=2)
    run(binary, "explicit new window", delay=2, new_window=True)

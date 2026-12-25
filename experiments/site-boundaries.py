#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Run the same loopback fixture in Firefox and Dandy without WebDriver prefs."""
import argparse
import http.server
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading
import time


def probe(binary, firefox):
    result = {}
    done = threading.Event()

    class Server(http.server.BaseHTTPRequestHandler):
        def log_message(self, *_):
            pass

        def do_POST(self):
            if self.path == "/audit":
                result["ping"] = True
            self.send_response(204)
            self.end_headers()

        def do_GET(self):
            path = self.path
            body = ""
            self.send_response(200)
            self.send_header("Content-Type", "text/html")
            self.send_header("Cache-Control", "no-store")
            if path == "/start":
                self.send_header("Set-Cookie", "marker=yes; Secure; SameSite=None; Path=/")
                body = """<script>localStorage.marker = 'one'; location.replace('/first')</script>"""
            elif path == "/first":
                result["first_party"] = self.headers.get("Cookie") == "marker=yes"
                body = f"""<script>if(localStorage.marker==='one') location.replace('{other}/host')</script>"""
            elif path == "/host":
                body = f"""<iframe src="{origin}/embedded"></iframe>
                <a href="/land" ping="{origin}/audit">Continue</a>
                <script>addEventListener('message', e => {{
                  if (e.origin === '{origin}') document.querySelector('a').click();
                }})</script>"""
            elif path == "/embedded":
                result["third_party"] = self.headers.get("Cookie") == "marker=yes"
                result["gpc"] = self.headers.get("Sec-GPC") == "1"
                body = f"""<script>
                  let state = "blocked";
                  try {{ state = localStorage.marker === "one" ? "shared" : "isolated"; }} catch {{}}
                  fetch('/storage/' + state).then(() => parent.postMessage('ok','{other}'))
                </script>"""
            elif path.startswith("/storage/"):
                result["storage"] = path.split("/")[-1]
            elif path == "/land":
                result["navigation"] = True
                done.set()
            self.end_headers()
            self.wfile.write(body.encode())

    with tempfile.TemporaryDirectory(prefix="dandy-boundary-") as home, \
            http.server.ThreadingHTTPServer(("127.0.0.1", 0), Server) as server:
        origin = f"http://127.0.0.1:{server.server_port}"
        other = origin.replace("127.0.0.1", "localhost")
        threading.Thread(target=server.serve_forever, daemon=True).start()
        profile = Path(home) / "profile"
        profile.mkdir()
        (Path(home) / "Downloads").mkdir()
        args = (["-headless", "-no-remote", "-profile", str(profile)] if firefox else
                ["--headless", "--no-first-run", "--no-default-browser-check",
                 "--use-mock-keychain", "--user-data-dir=" + str(profile)])
        with subprocess.Popen([str(binary), *args, origin + "/start"],
                              env=dict(os.environ, HOME=home, CFFIXED_USER_HOME=home),
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) as process:
            try:
                if not done.wait(25) or not result.get("first_party") or "storage" not in result:
                    raise RuntimeError(f"Missing fixture control: {result}")
                time.sleep(1)
                result.setdefault("ping", False)
            finally:
                process.terminate()
                try:
                    process.wait(timeout=6)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
                server.shutdown()
                # macOS may apply a deny-delete ACL to a new home’s Downloads.
                downloads = Path(home) / "Downloads"
                if os.uname().sysname == "Darwin" and not downloads.is_symlink() and downloads.is_dir():
                    subprocess.run(["chmod", "-N", downloads], check=True)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("browser", choices=["dandy", "firefox"])
    parser.add_argument("executable", type=Path)
    args = parser.parse_args()
    print(json.dumps(probe(args.executable.resolve(), args.browser == "firefox"), sort_keys=True))

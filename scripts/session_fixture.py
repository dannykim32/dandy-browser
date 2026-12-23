#!/usr/bin/env python3
"""Loopback-only synthetic session and password-manager acceptance fixtures."""
import argparse
from http.cookies import SimpleCookie
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from urllib.parse import parse_qs, urlsplit

KEY = "personal_chromium_qa"
VALUES = {"personal", "work", "shared"}
# Public acceptance-test strings; these do not authenticate any real account.
QA_USERNAME = "browser-qa@example.invalid"
QA_PASSWORDS = {"PersonalChromium-Only-01!", "PersonalChromium-Only-02!"}
AUTOFILL_PAGE = '''<!doctype html><meta charset="utf-8"><title>Browser autofill QA</title>
<style>body{font:20px system-ui;margin:48px;max-width:700px}label,input,button{display:block;margin:14px 0}input,button{font:inherit;padding:8px}</style>
<h1>Password manager test</h1>
<p>Dummy credentials only. No real account is authenticated. This local test server does not log or save submitted values.</p>
<form method="post" action="/autofill">
<label for="qa-user">Test username</label>
<input id="qa-user" name="username" autocomplete="username" required>
<label for="qa-password">Test password</label>
<input id="qa-password" name="password" type="password" autocomplete="current-password" required>
<button type="button" id="check">Check filled fields</button>
<p id="result" role="status">Not checked yet.</p>
<button type="submit">Submit dummy login</button>
</form>
<script>
document.getElementById('check').addEventListener('click',()=>{
const user=document.getElementById('qa-user').value;
const password=document.getElementById('qa-password').value;
const version=password==='PersonalChromium-Only-01!'?'initial':password==='PersonalChromium-Only-02!'?'updated':'other or empty';
document.getElementById('result').textContent='Dummy username matches: '+(user==='browser-qa@example.invalid'?'yes':'no')+'. Dummy password version: '+version+'.';
});
</script>'''


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_GET(self):
        url = urlsplit(self.path)
        if url.path == "/autofill":
            self.send_page(AUTOFILL_PAGE)
            return
        seed = parse_qs(url.query).get("value", [None])[0]
        if url.path not in ("/", "/seed") or (url.path == "/seed" and seed not in VALUES):
            self.send_error(404)
            return
        cookies = SimpleCookie()
        cookies.load(self.headers.get("Cookie", ""))
        cookie = cookies.get(KEY)
        value = seed or (cookie.value if cookie and cookie.value in VALUES else "unset")
        storage = f'localStorage.setItem({json.dumps(KEY)}, {json.dumps(seed)});' if seed else ""
        page = f'''<!doctype html><meta charset="utf-8"><title>Session fixture: {value}</title>
<style>body{{font:20px system-ui;margin:48px;max-width:700px}}a{{margin-right:24px}}</style>
<h1>Space session test</h1><p>Synthetic data on localhost only.</p>
<p>HTTP-only cookie: <strong>{value}</strong></p>
<p>Local storage: <strong id="storage"></strong></p>
<p><a href="/seed?value=personal">Set Personal</a>
<a href="/seed?value=work">Set Work</a>
<a href="/seed?value=shared">Set Shared</a></p><p><a href="/">Check session</a></p>
<script>{storage}document.getElementById('storage').textContent=localStorage.getItem({json.dumps(KEY)})||'unset';</script>'''
        self.send_page(page, seed)

    def do_POST(self):
        if urlsplit(self.path).path != "/autofill":
            self.send_error(404)
            return
        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            self.send_error(400)
            return
        if not 0 < length <= 4096:
            self.send_error(400)
            return
        values = parse_qs(self.rfile.read(length).decode("utf-8", errors="replace"))
        accepted = (values.get("username") == [QA_USERNAME]
                    and values.get("password", [None])[0] in QA_PASSWORDS)
        # Never echo submitted values or persist them, even on a failed test.
        result = "Dummy login accepted" if accepted else "Only the documented dummy credentials are accepted"
        self.send_page(f'''<!doctype html><meta charset="utf-8"><title>Browser autofill QA result</title>
<h1>{result}</h1><p>No real account was authenticated and this server did not save submitted values.</p>
<a href="/autofill">Return to empty login form</a>''')

    def send_page(self, page, seed=None):
        data = page.encode()
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        if seed:
            self.send_header("Set-Cookie", f"{KEY}={seed}; Path=/; HttpOnly; SameSite=Strict")
        self.end_headers()
        self.wfile.write(data)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8765)
    options = parser.parse_args()
    server = ThreadingHTTPServer(("127.0.0.1", options.port), Handler)
    print(f"Session fixture: http://127.0.0.1:{server.server_port}/", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()

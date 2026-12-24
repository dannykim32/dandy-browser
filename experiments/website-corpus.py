#!/usr/bin/env python3
"""Compare native page tools and Chrome DevTools MCP on a shared live or replay corpus."""

import argparse
from contextlib import ExitStack
import hashlib
from html.parser import HTMLParser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import re
import select
import subprocess
import sys
from tempfile import TemporaryDirectory
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / ".build"
WORKSPACE = Path(os.environ.get("CHROMIUM_WORKSPACE", ROOT / ".chromium")).expanduser().resolve()
DEFAULT_OUT = Path(os.environ.get("PERSONAL_CHROMIUM_TEST_OUT", WORKSPACE / "src/out/Personal")).expanduser().resolve()
CORPUS = Path(__file__).with_name("page-corpus.json")
LOGIN = {"log in", "sign in", "login", "sign-in", "signin"}


class ReplayHTML(HTMLParser):
    """Remove refresh/navigation metadata, keeping source spelling and markup."""

    def __init__(self):
        super().__init__(convert_charrefs=False)
        self.parts = []

    def handle_starttag(self, tag, attrs):
        if tag != "base" and not (tag == "meta" and "http-equiv" in dict(attrs)):
            self.parts.append(self.get_starttag_text())

    handle_startendtag = handle_starttag

    def handle_endtag(self, tag):
        self.parts.append(f"</{tag}>")

    def handle_data(self, data):
        self.parts.append(data)

    def handle_entityref(self, name):
        self.parts.append(f"&{name};")

    def handle_charref(self, name):
        self.parts.append(f"&#{name};")

    def handle_decl(self, decl):
        self.parts.append(f"<!{decl}>")

    def handle_comment(self, data):
        self.parts.append(f"<!--{data}-->")


def fetch(case, cache):
    target = cache / (case["id"] + ".html")
    if not target.exists():
        tmp = target.with_suffix(".partial")
        result = subprocess.run(
            [
                "curl",
                "--disable",
                "--silent",
                "--show-error",
                "--fail",
                "--location",
                "--proto",
                "=https",
                "--proto-redir",
                "=https",
                "--max-time",
                "30",
                "--max-filesize",
                "6000000",
                "-o",
                str(tmp),
                case["url"],
            ],
            capture_output=True,
            text=True,
        )
        if result.returncode:
            tmp.unlink(missing_ok=True)
            return None, result.stderr.strip()
        tmp.replace(target)
    raw = target.read_bytes()
    parser = ReplayHTML()
    parser.feed(raw.decode("utf-8", errors="replace"))
    parser.close()
    return "".join(parser.parts).encode(), hashlib.sha256(raw).hexdigest()


def server(pages):
    class Replay(BaseHTTPRequestHandler):
        def do_GET(self):
            match = re.fullmatch(r"/case/(\d+)", self.path)
            if self.path == "/":
                body = (
                    b"<!doctype html><title>Corpus start</title><h1>Corpus start</h1>"
                )
            elif match and int(match[1]) < len(pages):
                body = pages[int(match[1])]
            else:
                self.send_error(404)
                return
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header(
                "Content-Security-Policy",
                "default-src 'none'; style-src 'unsafe-inline'; base-uri 'none'; "
                "form-action 'none'; frame-ancestors 'none'; sandbox allow-same-origin",
            )
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *args):
            pass

    http = ThreadingHTTPServer(("127.0.0.1", 0), Replay)
    threading.Thread(target=http.serve_forever, daemon=True).start()
    return http


def compact(value):
    return json.dumps(value, ensure_ascii=False, separators=(",", ":"))


class Client:
    def __init__(self, command, log):
        self.child = subprocess.Popen(
            command,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=log,
            text=True,
        )
        self.seq = 0
        self.pending = bytearray()

    def initialize(self):
        self.request(
            "initialize",
            {
                "protocolVersion": "2025-11-25",
                "capabilities": {},
                "clientInfo": {"name": "Page corpus", "version": "1"},
            },
        )
        self.send({"jsonrpc": "2.0", "method": "notifications/initialized"})

    def send(self, message):
        self.child.stdin.write(compact(message) + "\n")
        self.child.stdin.flush()

    def request(self, method, params):
        self.seq += 1
        self.send(
            {"jsonrpc": "2.0", "id": self.seq, "method": method, "params": params}
        )
        deadline = time.monotonic() + 45
        while time.monotonic() < deadline:
            # A notification and its reply may arrive in the same pipe read.
            # select() on a buffered TextIO can miss the already buffered reply.
            while b"\n" not in self.pending:
                left = deadline - time.monotonic()
                if left <= 0 or not select.select([self.child.stdout], [], [], left)[0]:
                    raise TimeoutError(method)
                chunk = os.read(self.child.stdout.fileno(), 65536)
                if not chunk:
                    raise RuntimeError("MCP transport closed")
                self.pending.extend(chunk)
                if len(self.pending) > 32 * 1024 * 1024:
                    raise RuntimeError("Benchmark MCP result exceeds 32 MiB")
            line, _, self.pending = self.pending.partition(b"\n")
            reply = json.loads(line)
            if reply.get("id") == self.seq:
                if "error" in reply:
                    raise RuntimeError(str(reply["error"]))
                return reply["result"]
        raise TimeoutError(method)

    def tool(self, name, args):
        result = self.request("tools/call", {"name": name, "arguments": args})
        text = "\n".join(c["text"] for c in result["content"] if c["type"] == "text")
        return text, result

    def close(self):
        if self.child.stdin.closed:
            return
        self.child.stdin.close()
        try:
            self.child.wait(timeout=12)
        except subprocess.TimeoutExpired:
            self.child.terminate()
            self.child.wait(timeout=10)
        self.child.stdout.close()


def metric(client, tokenizer):
    sizes = {"calls": 0, "payload_tokens": 0, "wire_result_tokens": 0, "elapsed_ms": 0}

    def call(name, args):
        start = time.perf_counter()
        text, result = client.tool(name, args)
        sizes["elapsed_ms"] += round((time.perf_counter() - start) * 1000, 2)
        sizes["calls"] += 1
        request_tokens = len(
            tokenizer.encode_ordinary(compact({"name": name, "arguments": args}))
        )
        sizes["payload_tokens"] += request_tokens + len(tokenizer.encode_ordinary(text))
        sizes["wire_result_tokens"] += request_tokens + len(
            tokenizer.encode_ordinary(compact(result))
        )
        if result.get("isError"):
            raise RuntimeError(text[:160])
        return text

    return sizes, call


def matches(label, term):
    label, term = label.casefold(), term.casefold()
    return term in label or (term in LOGIN and label in LOGIN)


def focused(call, case):
    kind = case["task"]

    def pages(name, args):
        offset = 0
        while True:
            data = json.loads(
                call(name, {**args, **({"offset": offset} if offset else {})})
            )
            yield data
            if "next_offset" not in data:
                return
            offset = data["next_offset"]

    if kind in ("control", "absent"):
        if kind == "absent" and not any(
            item["name"] == case["page_title"]
            for page in pages("outline_page", {"query": case["page_title"]})
            for item in page["items"]
        ):
            return "unresolved"
        choices = []
        limited = False
        for result in pages("find_controls", {"query": case["query"]}):
            choices.extend(result["items"])
            limited |= result["scan_limited"]
        if kind == "absent":
            return "incomplete" if limited else "pass" if not choices else "wrong"
        return score_labels(
            [c["name"] for c in choices if c["role"] == case["role"]], case
        )
    if kind == "table":
        saw_requested_row = False
        for result in pages("read_section", {"query": case["query"]}):
            for entry in result["items"]:
                if case["section"].casefold() not in entry.get("region", "").casefold():
                    continue
                cells = [cell["text"].casefold() for cell in entry.get("cells", [])]
                if any(case["query"].casefold() in cell for cell in cells):
                    saw_requested_row = True
                    if any(case["expect"].casefold() in cell for cell in cells):
                        return "pass"
        if saw_requested_row:
            return "wrong"
    role = "heading" if kind == "section" else "table"
    args = {"query": case["section"]} if case["section"] else {}
    for result in pages("outline_page", args):
        for item in result["items"]:
            if item["role"] != role:
                continue
            read = {"ref": item["ref"]}
            if kind == "table":
                read["query"] = case["query"]
            for excerpt in pages("read_section", read):
                for entry in excerpt["items"]:
                    if (
                        kind == "section"
                        and case["expect"].casefold()
                        in entry.get("text", "").casefold()
                    ):
                        return "pass"
                    cells = [c["text"].casefold() for c in entry.get("cells", [])]
                    if (
                        kind == "table"
                        and any(case["query"].casefold() in c for c in cells)
                        and any(case["expect"].casefold() in c for c in cells)
                    ):
                        return "pass"
    return "unresolved"


def score_labels(labels, case):
    correct = [name for name in labels if matches(name, case["expect"])]
    if correct:
        return "pass"
    return "wrong" if labels else "unresolved"


def full_snapshot(call, case):
    text = call("take_snapshot", {"pageId": 1})
    lines = text.splitlines()
    if case.get("page_title") and case["page_title"] not in text:
        return "unresolved"
    kind = case["task"]
    if kind in ("control", "absent"):
        roles = (
            r"(?:link|button|textbox|searchbox)"
            if kind == "absent"
            else re.escape(case["role"])
        )
        pattern = re.compile(r"\b" + roles + r' "([^"]*)"')
        labels = [
            m[1]
            for row in lines
            if (m := pattern.search(row)) and matches(m[1], case["query"])
        ]
        if kind == "absent":
            return "pass" if not labels else "wrong"
        return score_labels(labels, case)
    # Only count evidence near the requested row key or within the requested heading.
    if kind == "table":
        for i, line in enumerate(lines):
            if case["query"].casefold() in line.casefold() and any(
                case["expect"].casefold() in row.casefold() for row in lines[i : i + 6]
            ):
                return "pass"
    else:
        # Compact snapshots also express section titles as named regions or
        # section permalinks. Accept nearby evidence following those labels.
        for i, line in enumerate(lines):
            label = re.search(r'\b(?:heading|region|link) "([^"]+)"', line)
            if label and case["section"].casefold() in label[1].casefold():
                if any(
                    case["expect"].casefold() in row.casefold()
                    for row in lines[i : i + 16]
                ):
                    return "pass"
    return "unresolved"


def targeted_script(call, case):
    # A practical focused competitor. The script receives only the task terms,
    # never the expected answer. Charge the whole script on every invocation.
    term = json.dumps(case.get("query", ""), ensure_ascii=False)
    section = json.dumps(case.get("section", ""), ensure_ascii=False)
    kind = case["task"]
    if kind in ("control", "absent"):
        selector = {
            "link": "a[href],[role=link]",
            "button": "button,input[type=submit],[role=button]",
        }.get(case.get("role"), "a[href],button,input,select,[role=button],[role=link]")
        script = """() => Array.from(document.querySelectorAll(SELECTOR))
          .filter(e => e.checkVisibility())
          .map(e => e.getAttribute("aria-label") || (e.type === "submit" ? e.value : "") || e.innerText || "")
          .map(s => s.trim()).filter(s => TERMS.some(q => s.toLowerCase().includes(q)))"""
        terms = (
            sorted(LOGIN)
            if case["query"].casefold() in LOGIN
            else [case["query"].casefold()]
        )
        script = script.replace("SELECTOR", json.dumps(selector)).replace(
            "TERMS", json.dumps(terms, ensure_ascii=False)
        )
    elif kind == "table":
        script = """() => Array.from(document.querySelectorAll("table")).filter(t =>
          !SECTION || (t.caption?.innerText || t.getAttribute("aria-label") || "").toLowerCase().includes(SECTION.toLowerCase()))
          .flatMap(t => Array.from(t.rows).filter(r => r.checkVisibility() && r.innerText.toLowerCase().includes(TERM.toLowerCase()))
          .map(r => Array.from(r.cells, c => c.innerText)))""".replace(
            "SECTION", section
        ).replace("TERM", term)
    else:
        script = """() => { const nodes = [...document.querySelectorAll("h1,h2,h3,h4,h5,h6")];
          const h = nodes.find(e => e.innerText.toLowerCase().includes(SECTION.toLowerCase()));
          if (!h) return ""; const end = nodes.slice(nodes.indexOf(h)+1).find(e => e.tagName <= h.tagName);
          const r = document.createRange(); r.selectNodeContents(document.body); r.setStartAfter(h);
          if (end) r.setEndBefore(end); const w = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
          let text = ""; while (w.nextNode() && text.length < 8000) { const n=w.currentNode;
          if (r.intersectsNode(n) && !n.parentElement.closest("script,style,template,noscript") &&
              n.parentElement.checkVisibility()) text += n.textContent + " "; } return text.slice(0,8000); }""".replace(
            "SECTION", section
        )
    if kind == "absent":
        script = (
            "() => document.title === "
            + json.dumps(case["page_title"])
            + " ? ("
            + script
            + ")() : null"
        )
    text = call("evaluate_script", {"pageId": 1, "function": script})
    body = re.search(r"```json\s*(.*?)\s*```", text, re.S)
    if not body:
        raise RuntimeError("Missing script result")
    value = json.loads(body[1])
    if kind == "control":
        return score_labels(value, case)
    if kind == "absent":
        return "unresolved" if value is None else "pass" if not value else "wrong"
    if kind == "section":
        return "pass" if case["expect"].casefold() in value.casefold() else "unresolved"
    return (
        "pass"
        if any(
            any(case["expect"].casefold() in cell.casefold() for cell in row)
            for row in value
        )
        else "unresolved"
    )


def wait_file(path, child):
    end = time.monotonic() + 105
    while time.monotonic() < end:
        if path.exists() and path.stat().st_size:
            return path.read_text()
        if child.poll() is not None:
            break
        time.sleep(0.05)
    raise RuntimeError("Native fixture did not publish " + path.name)


def main():
    import tiktoken

    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--out", type=Path, default=DEFAULT_OUT)
    p.add_argument("--cache", type=Path, default=BUILD / "agent-corpus-cache")
    p.add_argument(
        "--baseline",
        type=Path,
        default=BUILD / "agent-corpus-deps/node_modules/.bin/chrome-devtools-mcp",
    )
    p.add_argument("--results", type=Path, default=BUILD / "agent-corpus-results.json")
    p.add_argument("--sites", nargs="+")
    p.add_argument(
        "--native-only", action="store_true", help="measure the native interface only"
    )
    p.add_argument(
        "--live",
        action="store_true",
        help="visit public HTTPS pages with a fresh grant per site",
    )
    args = p.parse_args()
    args.cache.mkdir(parents=True, exist_ok=True)
    cases, pages, records = [], [], []
    for spec in json.loads(CORPUS.read_text()):
        if args.sites and spec["id"] not in args.sites:
            continue
        page, receipt = (b"", "") if args.live else fetch(spec, args.cache)
        rec = {"id": spec["id"], "url": spec["url"], "task": spec["task"]}
        records.append(rec)
        if page is None:
            rec["fetch_error"] = receipt
        else:
            rec["mode"] = "live" if args.live else "replay"
            if receipt:
                rec["sha256"] = receipt
            cases.append((spec, rec))
            pages.append(page)
    if not pages:
        raise RuntimeError("No replay pages available")
    tokenizer = tiktoken.get_encoding("o200k_base")
    with ExitStack() as stack:
        scratch = Path(stack.enter_context(TemporaryDirectory(prefix="page-corpus-")))
        http = server(pages)
        stack.callback(http.server_close)
        stack.callback(http.shutdown)
        origin = "http://127.0.0.1:" + str(http.server_port)
        log = stack.enter_context(args.results.with_suffix(".log").open("w"))
        if args.live:
            for i, (case, _) in enumerate(cases):
                (scratch / ("url-" + str(i))).write_text(case["url"])
        native = subprocess.Popen(
            [
                args.out / "workspace_browser_tests",
                "--gtest_filter=WebsiteCorpusBrowserTest.MANUAL_WebsiteCorpus",
                "--test-launcher-jobs=1",
                "--run-manual",
                "--test-launcher-retry-limit=0",
                "--test-launcher-timeout=900000",
                "--ui-test-action-timeout=90000",
                "--personal-corpus-directory=" + str(scratch),
                "--personal-corpus-origin=" + origin,
                "--personal-corpus-count=" + str(len(cases)),
                *(["--personal-corpus-live"] if args.live else []),
            ],
            stdout=log,
            stderr=subprocess.STDOUT,
        )
        stack.callback(lambda: native.poll() is None and native.terminate())
        for i, (case, record) in enumerate(cases):
            endpoint = wait_file(scratch / ("ready-" + str(i)), native)
            if endpoint == "unavailable":
                record["native"] = {"outcome": "navigation error"}
            else:
                ours = Client(
                    [
                        sys.executable,
                        ROOT / "scripts/model_bridge_mcp.py",
                        "--endpoint",
                        endpoint,
                    ],
                    log,
                )
                stack.callback(ours.close)
                ours.initialize()
                sizes, call = metric(ours, tokenizer)
                try:
                    sizes["outcome"] = focused(call, case)
                except (RuntimeError, ValueError, TimeoutError) as exc:
                    sizes.update(outcome="error", error=str(exc)[:180])
                record["native"] = sizes
                ours.close()
                (scratch / ("done-" + str(i))).write_text("1")
            args.results.write_text(json.dumps(records, indent=2) + "\n")
        if native.wait(timeout=45):
            raise RuntimeError("Native corpus test failed; see the run log")
        if args.native_only:
            return
        # A slow third-party tool or website must not hold a native consent
        # session open while measuring an independent browser.
        other = Client(
            [
                args.baseline,
                "--headless",
                "--isolated",
                "--chromeArg=--use-mock-keychain",
                "--no-usage-statistics",
                "--no-performance-crux",
                "--executablePath",
                args.out / "Dandy.app/Contents/MacOS/Dandy",
            ],
            log,
        )
        stack.callback(other.close)
        other.initialize()
        for i, (case, record) in enumerate(cases):
            url = case["url"] if args.live else origin + "/case/" + str(i)
            try:
                _, navigation = other.tool(
                    "navigate_page", {"url": url, "pageId": 1, "timeout": 20000}
                )
                skip_baseline = navigation.get("isError", False)
            except (RuntimeError, TimeoutError):
                skip_baseline = True
            for key, client, task in [
                ("devtools", other, full_snapshot),
                ("script", other, targeted_script),
            ]:
                if skip_baseline:
                    record[key] = {"outcome": "navigation error"}
                    continue
                result, call = metric(client, tokenizer)
                try:
                    result["outcome"] = task(call, case)
                except (RuntimeError, ValueError, TimeoutError) as exc:
                    result.update(outcome="error", error=str(exc)[:180])
                record[key] = result
            print(
                case["id"],
                *(record[key]["outcome"] for key in ("native", "devtools", "script")),
                flush=True,
            )
            args.results.write_text(json.dumps(records, indent=2) + "\n")


if __name__ == "__main__":
    main()

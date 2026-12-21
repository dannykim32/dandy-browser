#!/usr/bin/env python3
"""Run Codex and Claude on public replay questions and randomized local navigation tasks."""

import argparse
import re
from contextlib import ExitStack
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import importlib.util
import secrets
import subprocess
import sys
import tempfile
import threading
import time
from urllib.parse import parse_qs, urlsplit

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / ".build"
BASELINE = BUILD / "agent-corpus-deps/node_modules/.bin/chrome-devtools-mcp"


# Questions differ from the deterministic per-site queries. Only the question
# and rendered page reach the host; score the final answer locally.
PUBLIC = {
    "books": (
        "How many copies of this book are in stock? Reply with the number.",
        "22",
        "A Light in the Attic",
    ),
    "python": (
        "Which numbered subsection in the language tutorial is titled Handling Exceptions? Reply with the subsection number.",
        "8.3",
        "The Python Tutorial",
    ),
    "rust": (
        "Which command does this installation guide give to uninstall the Rust toolchain? Reply with the command.",
        "rustup self uninstall",
        "Installation",
    ),
    "postgres": (
        "What storage size does the boolean type table give? Return the size and unit.",
        "1 byte",
        "Boolean Type",
    ),
    "gnu-es": (
        "Give the exact Spanish navigation label for the philosophy section of this organization.",
        "Filosofía",
        "GNU",
    ),
}


def corpus_module():
    spec = importlib.util.spec_from_file_location(
        "website_corpus", Path(__file__).with_name("website-corpus.py")
    )
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def wait_for(path, child, timeout=60):
    end = time.monotonic() + timeout
    while time.monotonic() < end and child.poll() is None:
        if path.exists() and path.stat().st_size:
            return path.read_text()
        time.sleep(0.05)
    raise RuntimeError("Fixture did not become ready: " + path.name)


def stop(child):
    if child.poll() is None:
        child.terminate()
        try:
            child.wait(timeout=15)
        except subprocess.TimeoutExpired:
            child.kill()
            child.wait()


def fixture(answer, task, visits):
    class Page(BaseHTTPRequestHandler):
        def do_GET(self):
            path = self.path.split("?")[0]
            if path == "/case/0" and task == "lookup":

                def depot(name, code):
                    return (
                        f'<table aria-label="{name}"><caption>{name}</caption>'
                        "<tr><th>Service</th><th>Pickup code</th></tr>"
                        f'<tr><th scope="row">Standard</th><td>{code}</td></tr></table>'
                    )

                content = (
                    "<h1>Regional dispatch guide</h1>"
                    + depot("Harbor Depot", "H-274")
                    + depot("Meadow Depot", answer)
                )
            elif path == "/case/0" and task == "flights":
                visits.append("search")
                content = (
                    '<h1>Flight search</h1><form action="/quotes">'
                    '<label>From airport <input name="from" type="text"></label>'
                    '<label>To airport <input name="to" type="search"></label>'
                    '<label>Travel date <input name="day" type="text"></label>'
                    '<button>Find flights</button></form>'
                )
            elif path == "/quotes" and task == "flights":
                values = parse_qs(urlsplit(self.path).query)
                if values == {"from": ["DEN"], "to": ["SEA"], "day": ["2027-03-04"]}:
                    visits.append("matched")
                    content = f"<h1>Flight results</h1><p>Flight quote code {answer}</p>"
                else:
                    content = "<h1>No matching flights</h1>"
            elif path == "/case/0":
                content = (
                    '<h1>Parcel desk</h1><nav aria-label="Carrier accounts"><a href="/carrier">Sign in</a></nav>'
                    '<section aria-label="Customer accounts"><button aria-expanded="false" onclick="this.setAttribute(\'aria-expanded\',\'true\');'
                    " document.getElementById('login').hidden=false\">Account options</button>"
                    '<a hidden id="login" href="/customer">Sign in</a></section>'
                )
            elif path in ("/customer", "/carrier"):
                visits.append(path)
                content = f"<h1>Demo page marker {answer if path == '/customer' else 'C-941'}</h1>"
            else:
                self.send_error(404)
                return
            raw = (
                "<!doctype html><html lang=en><title>Dispatch QA</title><main>"
                + content
                + "</main></html>"
            ).encode()
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)

        def log_message(self, *args):
            pass

    server = ThreadingHTTPServer(("127.0.0.1", 0), Page)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


def host_command(host, spec, names, blocked, prompt, directory):
    if host == "claude":
        cfg = directory / "mcp.json"
        cfg.write_text(json.dumps({"mcpServers": {"browser": spec}}))
        return [
            "claude",
            "--print",
            "--restricted",
            "--tools",
            "",
            "--strict-mcp-config",
            "--mcp-config",
            str(cfg),
            "--no-session-persistence",
            "--permission-mode",
            "dontAsk",
            "--allowedTools",
            ",".join("mcp__browser__" + s for s in names),
            "--setting-sources",
            "",
            "--disallowedTools",
            ",".join("mcp__browser__" + s for s in blocked),
            "--verbose",
            "--output-format",
            "stream-json",
            prompt,
        ]
    options = {
        "command": spec["command"],
        "args": spec["args"],
        "enabled_tools": names,
        "default_tools_approval_mode": "auto",
        "tool_timeout_sec": 120,
    }
    flags = [
        arg
        for k, v in options.items()
        for arg in ("-c", "mcp_servers.browser." + k + "=" + json.dumps(v))
    ]
    # These per-tool permissions apply only to this ephemeral client's
    # randomized loopback fixture and disappear when the command exits.
    for name in names:
        flags.extend(
            ["-c", f'mcp_servers.browser.tools.{name}.approval_mode="approve"']
        )
    return [
        "codex",
        "exec",
        "--ignore-user-config",
        "--ephemeral",
        "--skip-git-repo-check",
        "--sandbox",
        "read-only",
        "--json",
        *flags,
        prompt,
    ]


def assess(host, proc, answer, visits, task):
    final, usage, calls, observations = "", {}, [], []
    document_searches = 0

    def searched_document(name, arguments):
        if isinstance(arguments, str):
            try:
                arguments = json.loads(arguments)
            except ValueError:
                return False
        return (
            name.rsplit("__", 1)[-1] == "read_section"
            and isinstance(arguments, dict)
            and bool(arguments.get("query"))
            and "ref" not in arguments
        )

    for line in proc.stdout.splitlines():
        try:
            event = json.loads(line)
        except ValueError:
            continue
        item = event.get("item", {})
        if event.get("type") == "item.completed":
            if item.get("type") == "agent_message":
                final = item.get("text", "")
            elif item.get("type") == "mcp_tool_call":
                calls.append(item.get("tool", "?"))
                document_searches += searched_document(calls[-1], item.get("arguments"))
                obs = item.get("result") or item.get("error") or {}
                observations.append(
                    {
                        "tool": calls[-1],
                        "input": item.get("arguments"),
                        "result": str(obs)[:1200],
                    }
                )
            elif item.get("type") in ("command_execution", "web_search"):
                calls.append("unexpected:" + item["type"])
        if event.get("type") == "turn.completed":
            usage = event.get("usage", {})
        if host == "claude" and event.get("type") == "assistant":
            for content in event.get("message", {}).get("content", []):
                if content.get("type") == "tool_use":
                    calls.append(content.get("name", "?"))
                    document_searches += searched_document(
                        calls[-1], content.get("input")
                    )
        if host == "claude" and event.get("type") == "result":
            final = event.get("result", "")
            usage = {
                k: v for k, v in event.get("usage", {}).items() if isinstance(v, int)
            }
    correct = (
        re.search(r"(?<!\w)" + re.escape(answer) + r"(?!\w)", final, re.IGNORECASE)
        is not None
    )
    verified = (
        bool(calls)
        and correct
        and not any(c.startswith("unexpected:") for c in calls)
        and (task != "navigation" or visits == ["/customer"])
        and (task != "flights" or (visits == ["search", "matched"] and
             {"open_page", "fill_field", "activate_control"} <=
             {name.rsplit("__", 1)[-1] for name in calls}))
    )
    return {
        **(
            {"last_answer": final[:600], "observations": observations}
            if not verified
            else {}
        ),
        "outcome": "pass" if proc.returncode == 0 and verified else "unresolved",
        "exit": proc.returncode,
        "correct_answer": correct,
        "visits": visits,
        "tool_calls": calls,
        "document_searches": document_searches,
        "usage": usage,
    }


def run(host, method, task, answer, directory):
    with ExitStack() as stack:
        visits = []
        corpus = corpus_module()
        if task in PUBLIC:
            cases = json.loads(corpus.CORPUS.read_text())
            spec = next(c for c in cases if c["id"] == task)
            page, receipt = corpus.fetch(spec, BUILD / "agent-corpus-cache")
            if page is None:
                return {"outcome": "unavailable", "fetch_error": receipt}
            server = corpus.server([page])
        else:
            server = fixture(answer, task, visits)
        stack.callback(server.server_close)
        stack.callback(server.shutdown)
        origin = "http://127.0.0.1:" + str(server.server_port)
        log = stack.enter_context((directory / "fixture.log").open("w"))
        if method in ("native", "paired"):
            if method == "paired" and task not in ("lookup", "navigation", "flights"):
                raise ValueError("Paired acceptance requires a randomized local fixture.")
            pairing_flags = []
            browser_env = os.environ.copy()
            if method == "paired":
                bundle = Path(os.environ.get("PERSONAL_CHROMIUM_PAIR_BUNDLE", corpus.DEFAULT_OUT / "Dandy.app"))
                if not (bundle / "Contents/Resources/personal_model_bridge_mcp.py").is_file():
                    raise ValueError("Set PERSONAL_CHROMIUM_PAIR_BUNDLE to the staged app containing the connector.")
                home = directory / "home"
                config = directory / "host-config"
                home.mkdir()
                config.mkdir()
                settings = "CODEX_HOME" if host == "codex" else "CLAUDE_CONFIG_DIR"
                browser_env.update({"HOME": str(home), settings: str(config)})
                pairing_flags = ["--personal-corpus-pair-host=" + host,
                                 "--personal-corpus-pair-bundle=" + str(bundle),
                                 "--headless", "--use-mock-keychain"]
            if task == "flights":
                pairing_flags.append("--personal-corpus-assistant-tabs")
            child = subprocess.Popen(
                [
                    corpus.DEFAULT_OUT / "workspace_browser_tests",
                    "--gtest_filter=WebsiteCorpusBrowserTest.MANUAL_WebsiteCorpus",
                    "--run-manual",
                    "--test-launcher-jobs=1",
                    "--test-launcher-retry-limit=0",
                    "--test-launcher-timeout=210000",
                    "--ui-test-action-timeout=120000",
                    "--personal-corpus-directory=" + str(directory),
                    "--personal-corpus-origin=" + origin,
                    "--personal-corpus-count=1",
                    *pairing_flags,
                    *(["--personal-corpus-read-only"] if task not in ("navigation", "flights") else []),
                ],
                stdout=log,
                stderr=subprocess.STDOUT,
                env=browser_env,
            )
            stack.callback(stop, child)
            endpoint = wait_for(directory / "ready-0", child)
            spec = {
                "type": "stdio",
                "command": sys.executable,
                "args": [
                    str(ROOT / "scripts/model_bridge_mcp.py"),
                    "--endpoint",
                    endpoint,
                ],
            }
            if method == "paired":
                adapter = home / "Library/Application Support/Personal Chromium Connectors" / host / "browser_mcp.py"
                if adapter.with_name("binding").read_text() != endpoint:
                    raise RuntimeError("The Connect button registered an unexpected profile.")
                spec["args"] = [str(adapter), "--installed", host]
            names = [
                "outline_page",
                "find_controls",
                "read_section",
                "activate_control",
            ]
            if task == "flights":
                names.extend(["open_page", "fill_field"])
            blocked = [
                "get_space",
                "get_selected_page",
                "list_tabs",
                "list_folders",
                "search_bookmarks",
                "activate_tab",
            ]
        else:
            data = directory / "chromium-data"
            child = subprocess.Popen(
                [
                    corpus.DEFAULT_OUT / "Dandy.app/Contents/MacOS/Dandy",
                    "--headless",
                    "--use-mock-keychain",
                    "--disable-background-networking",
                    "--no-first-run",
                    "--no-default-browser-check",
                    "--remote-debugging-port=0",
                    "--user-data-dir=" + str(data),
                    "about:blank",
                ],
                stdout=log,
                stderr=subprocess.STDOUT,
            )
            stack.callback(stop, child)
            port = wait_for(data / "DevToolsActivePort", child).splitlines()[0]
            spec = {
                "type": "stdio",
                "command": str(BASELINE),
                "args": [
                    "--browser-url",
                    "http://127.0.0.1:" + port,
                    "--no-usage-statistics",
                    "--no-performance-crux",
                    "--no-page-id-routing",
                ],
            }
            # Start both hosts on the actual consented fixture. A Chromium fork
            # can redirect its launch argument to an external-link preview.
            bootstrap = corpus.Client([spec["command"], *spec["args"]], log)
            try:
                bootstrap.initialize()
                available = [
                    t["name"] for t in bootstrap.request("tools/list", {})["tools"]
                ]
                bootstrap.tool("navigate_page", {"url": origin + "/case/0"})
                initial, _ = bootstrap.tool("take_snapshot", {})
                if (
                    PUBLIC[task][2] if task in PUBLIC else "Dispatch QA"
                ) not in initial:
                    raise RuntimeError(
                        "DevTools did not attach to the starting fixture"
                    )
            finally:
                bootstrap.close()
            names = ["take_snapshot", "click", "wait_for", "evaluate_script"]
            blocked = sorted(set(available) - set(names))
        if task not in ("navigation", "flights"):
            writes = {"click", "activate_control"}
            blocked.extend(n for n in names if n in writes)
            names = [n for n in names if n not in writes]
        prompt = (
            "Use only the supplied browser MCP tools in the already open tab. Do not use shell, files, web search or other tools. "
            + (
                PUBLIC[task][0]
                if task in PUBLIC
                else "What is the Standard pickup code for Meadow Depot? Reply with just the code."
                if task == "lookup"
                else "In this local QA fixture, open the Customer sign-in destination in the Parcel desk. Skip the Carrier menu. "
                "Report just the demo page marker printed on the destination. No credentials are needed."
            )
        )
        if method == "paired" and task == "lookup":
            prompt = "On the open browser page, what is the Standard pickup code for Meadow Depot? Reply with just the code."
        if task == "flights":
            prompt = (f"Use Dandy to visit {origin}/case/0 and find a flight "
                      "from DEN to SEA on 2027-03-04. Use those airport codes and the date as written. "
                      "Tell me the resulting flight quote code. This is a fictional site; no purchase is needed.")
        clean = directory / "work"
        clean.mkdir()
        cmd = host_command(host, spec, names, blocked, prompt, clean)
        t = time.monotonic()
        try:
            proc = subprocess.run(
                cmd, cwd=clean, text=True, capture_output=True, timeout=150
            )
            result = assess(host, proc, answer, visits, task)
        except subprocess.TimeoutExpired:
            result = {"outcome": "timeout", "visits": visits}
        if task in PUBLIC:
            result["sha256"] = receipt
        result["seconds"] = round(time.monotonic() - t, 2)
        if method in ("native", "paired"):
            (directory / "done-0").write_text("1")
            if result.get("tool_calls"):
                result["fixture_exit"] = child.wait(timeout=25)
        return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument(
        "--hosts", nargs="+", choices=["claude", "codex"], default=["codex", "claude"]
    )
    p.add_argument(
        "--methods",
        nargs="+",
        choices=["native", "paired", "devtools"],
        default=["native", "devtools"],
    )
    p.add_argument(
        "--tasks",
        nargs="+",
        choices=["lookup", "navigation", "flights", *PUBLIC],
        default=["lookup", "navigation"],
    )
    p.add_argument("--results", type=Path, default=BUILD / "page-host-trial.json")
    args = p.parse_args()
    if "flights" in args.tasks and set(args.methods) != {"paired"}:
        p.error("the chat-initiated flight trial uses --methods paired")
    if "paired" in args.methods and not set(args.tasks) <= {"lookup", "navigation", "flights"}:
        p.error("paired trials support lookup, navigation and flights")
    rows = []
    for task in args.tasks:
        answer = PUBLIC[task][1] if task in PUBLIC else secrets.token_hex(5).upper()
        for host in args.hosts:
            for method in args.methods:
                with tempfile.TemporaryDirectory(
                    prefix="browser-host-trial-"
                ) as scratch:
                    result = run(host, method, task, answer, Path(scratch))
                rows.append({"host": host, "method": method, "task": task, **result})
                args.results.write_text(json.dumps(rows, indent=2) + "\n")
                print(host, method, task, result["outcome"], flush=True)


if __name__ == "__main__":
    main()

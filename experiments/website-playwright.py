#!/usr/bin/env python3
"""Measure Playwright MCP's built-in search and snapshot on the C91 site corpus."""

import argparse
from contextlib import ExitStack
import importlib.util
import json
from pathlib import Path
import re
import tempfile

spec = importlib.util.spec_from_file_location(
    "corpus", Path(__file__).with_name("website-corpus.py")
)
corpus = importlib.util.module_from_spec(spec)
spec.loader.exec_module(corpus)


def score(text, case):
    lines = text.splitlines()
    kind = case["task"]
    if kind in ("control", "absent"):
        roles = r"link|button|textbox|searchbox" if kind == "absent" else case["role"]
        label = re.compile(r"^\s*- (?:" + roles + r') "([^"]*)"')
        names = [
            m[1]
            for line in lines
            if (m := label.search(line)) and corpus.matches(m[1], case["query"])
        ]
        if kind == "absent":
            return "wrong" if names else "pass"
        return corpus.score_labels(names, case)
    expected = case["expect"].casefold()
    for i, line in enumerate(lines):
        if kind == "table":
            row = re.match(r"^(\s*)- row\b", line)
            if not row:
                continue
            # Row keys can be formatted code inside an unnamed cell.
            evidence = [line]
            for following in lines[i + 1 :]:
                entry = re.match(r"^(\s*)- (\w+)", following)
                if entry and (len(entry[1]) <= len(row[1]) or entry[2] == "row"):
                    break
                evidence.append(following)
            if not any(
                case["query"].casefold() in item.casefold() for item in evidence
            ):
                continue
        else:
            title = re.match(r'^\s*- (?:heading|region|link) "([^"]*)"', line)
            if not title or case["section"].casefold() not in title[1].casefold():
                continue
            evidence = lines[i : i + 16]
        if any(expected in item.casefold() for item in evidence):
            return "pass"
    return "unresolved"


def perform(call, case, search):
    if not search:
        result = call("browser_snapshot", {})
    else:
        term = case.get("query") or case["section"]
        args = (
            {"regex": "/log[ -]?in|sign[ -]?in/i"}
            if term.casefold() in corpus.LOGIN
            else {"text": term}
        )
        if "page_title" in case and "- Page Title: " + case["page_title"] not in call(
            "browser_snapshot", {"depth": 1}
        ):
            return "unresolved"
        result = call("browser_find", args)
    if (
        not search
        and "page_title" in case
        and "- Page Title: " + case["page_title"] not in result
    ):
        return "unresolved"
    if "### Error" in result or (
        case["task"] == "absent"
        and search
        and not any(t in result for t in ("No matches", "Found "))
    ):
        return "error"
    return score(result, case)


def main():
    import tiktoken

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--live", action="store_true")
    parser.add_argument("--results", required=True, type=Path)
    parser.add_argument(
        "--server",
        type=Path,
        default=corpus.BUILD / "agent-playwright-deps/node_modules/.bin/playwright-mcp",
    )
    args = parser.parse_args()
    tokenizer = tiktoken.get_encoding("o200k_base")
    records = []
    with ExitStack() as stack:
        tmp = Path(
            stack.enter_context(tempfile.TemporaryDirectory(prefix="site-playwright-"))
        )
        log = stack.enter_context(args.results.with_suffix(".log").open("w"))
        pages, tasks = [], []
        for case in json.loads(corpus.CORPUS.read_text()):
            row = {"id": case["id"]}
            records.append(row)
            body, digest = (
                (b"", "")
                if args.live
                else corpus.fetch(case, corpus.BUILD / "agent-corpus-cache")
            )
            if body is None:
                row["fetch_error"] = digest
                continue
            if digest:
                row["sha256"] = digest
            tasks.append((case, row))
            pages.append(body)
        http = corpus.server(pages)
        stack.callback(http.server_close)
        stack.callback(http.shutdown)
        # The pinned Playwright Chromium launch arguments include --use-mock-keychain on macOS.
        client = corpus.Client(
            [
                args.server,
                "--headless",
                "--isolated",
                "--sandbox",
                "--output-dir",
                tmp,
                "--executable-path",
                corpus.DEFAULT_OUT
                / "Dandy.app/Contents/MacOS/Dandy",
                "--timeout-navigation",
                "20000",
                "--snapshot-mode",
                "none",
            ],
            log,
        )
        stack.callback(client.close)
        client.initialize()
        for i, (case, row) in enumerate(tasks):
            url = (
                case["url"]
                if args.live
                else f"http://127.0.0.1:{http.server_port}/case/{i}"
            )
            try:
                nav, resp = client.tool("browser_navigate", {"url": url})
            except (RuntimeError, TimeoutError) as exc:
                nav, resp = str(exc), {"isError": True}
            for method in ("find", "snapshot"):
                sizes, call = corpus.metric(client, tokenizer)
                if resp.get("isError") or "### Error" in nav:
                    sizes["outcome"] = "navigation error"
                else:
                    try:
                        sizes["outcome"] = perform(call, case, method == "find")
                    except (RuntimeError, ValueError, TimeoutError):
                        sizes["outcome"] = "error"
                row[method] = sizes
            args.results.write_text(json.dumps(records, indent=2) + "\n")
            print(
                case["id"],
                row["find"]["outcome"],
                row["snapshot"]["outcome"],
                flush=True,
            )


if __name__ == "__main__":
    main()

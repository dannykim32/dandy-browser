"""Print metrics for one Claude Code stream-json run, optionally scoring work-portal.mjs.

Only use disposable, single-browser-server runs. No message text is emitted.
"""
import argparse
import json
from pathlib import Path
import re


def score_answer(answer, trial):
    """Check the specific fixture values. Inspect ambiguous or extra claims manually."""
    key = 231 + 13 * trial
    codes = {prefix: re.findall(rf"\b{prefix}-(\d+)\b", answer) for prefix in ("REV", "INV", "FIX")}
    times = re.findall(r"\b(?:[01]\d|2[0-3]):[0-5]\d\b", answer)
    correct = sum(values == [str(key)] for values in codes.values())
    expected = {"Depot": f"16:1{trial}", "Partner": f"20:3{trial}"}
    return correct + int(len(times) == 2 and all(
        re.search(rf"\b{name}\b[^0-9]*?{value}\b", answer, re.I) for name, value in expected.items()
    ))


def measure(events, trial, tokens):
    """Use trial=None for non-portal runs. Only return host and tool measurements."""
    calls, replies = {}, {}
    for event in events:
        parts = event.get("message", {}).get("content")
        if not isinstance(parts, list):
            continue
        for part in parts:
            if part["type"] == "tool_use" and part["name"].startswith("mcp__"):
                calls[part["id"]] = part
            if part["type"] == "tool_result" and part["tool_use_id"] in calls:
                content = part["content"]
                if isinstance(content, list):
                    if any(item.get("type") != "text" for item in content):
                        raise ValueError("A non-text result cannot be scored as a text-only run.")
                    content = "\n".join(item["text"] for item in content)
                replies[part["tool_use_id"]] = (content, bool(part.get("is_error")))
    if not calls or calls.keys() != replies.keys() or events[-1]["type"] != "result":
        raise ValueError("Expected a completed run with paired tool calls and results.")
    if len({item["name"].split("__")[1] for item in calls.values()}) != 1:
        raise ValueError("Use exactly one browser MCP server.")
    final = events[-1]
    texts = [text for text, _ in replies.values()]
    metrics = {
        "calls": len(calls),
        "errors": sum(error for _, error in replies.values()),
        "empty_reads": sum(item["name"].endswith("__read_section") and not item["input"]
                           for item in calls.values()),
        "request": sum(tokens(json.dumps(
            {"name": item["name"].split("__")[-1], "arguments": item["input"]},
            separators=(",", ":"), ensure_ascii=False)) for item in calls.values()),
        "response": sum(tokens(text) for text in texts),
        "usage": {key: final["usage"][key] for key in (
            "input_tokens", "cache_read_input_tokens", "cache_creation_input_tokens", "output_tokens")},
    }
    if trial is not None:
        personal_id = 961 + trial * 13
        marker = rf"\b(?:Personal|Citrine|(?:REV|INV|FIX)-{personal_id}|09:1{trial}|11:3{trial})\b"
        metrics.update(
            trial=trial,
            correct=score_answer(final["result"], trial),
            personal=any(re.search(marker, text) for text in [*texts, final["result"]]),
        )
    return metrics


if __name__ == "__main__":
    import tiktoken

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--trial", type=int, choices=range(10))
    mode.add_argument("--metrics-only", action="store_true", help="Skip synthetic portal scoring.")
    args = parser.parse_args()
    encoder = tiktoken.get_encoding("o200k_base")
    events = [json.loads(line) for line in args.log.read_text().splitlines()]
    print(json.dumps(measure(events, args.trial, lambda s: len(encoder.encode_ordinary(s)))))

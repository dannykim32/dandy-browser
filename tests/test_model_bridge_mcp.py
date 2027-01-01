"""Exercise the real stdio adapter and private Unix framing with fictional data."""
import hashlib
import json
import os
from pathlib import Path
import re
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from unittest import mock

from scripts import model_bridge_mcp as bridge

ROOT = Path(__file__).resolve().parents[1]


def request(ident, method, params=None):
    return {"jsonrpc": "2.0", "id": ident, "method": method, "params": params or {}}


def setup_messages():
    return [request(1, "initialize", {"protocolVersion": "2025-11-25", "clientInfo": {"name": "Fictional MCP client", "version": "1"}, "capabilities": {}}),
            {"jsonrpc": "2.0", "method": "notifications/initialized"}]


class FixtureSocket:
    """Only an adapter fixture; browser consent/query coverage is native."""
    def __init__(self, handler):
        self.directory = tempfile.TemporaryDirectory(prefix="pc-model-", dir="/private/tmp" if sys.platform == "darwin" else None)
        os.chmod(self.directory.name, 0o700)
        self.path = Path(self.directory.name) / "bridge.sock"
        self.server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        try:
            self.server.bind(str(self.path))
            os.chmod(self.path, 0o600)
            self.server.listen(1)
        except OSError:
            self.server.close()
            self.directory.cleanup()
            raise
        self.server.settimeout(0.2)
        self.handler = handler
        self.messages = []
        self.errors = []
        self.stopping = threading.Event()
        self.thread = threading.Thread(target=self.run, daemon=True)
        self.thread.start()

    def run(self):
        try:
            while not self.stopping.is_set():
                try:
                    connection, _ = self.server.accept()
                    break
                except socket.timeout:
                    continue
            else:
                return
            with connection:
                connection.settimeout(5)
                with connection.makefile("rb") as reader:
                    for line in reader:
                        message = json.loads(line)
                        self.messages.append(message)
                        reply = self.handler(message)
                        if reply == b"":
                            return
                        connection.sendall(reply if isinstance(reply, bytes) else json.dumps(reply).encode() + b"\n")
        except OSError as error:
            if not self.stopping.is_set():
                self.errors.append(str(error))
        except Exception as error:
            self.errors.append(repr(error))

    def close(self):
        self.stopping.set()
        self.server.close()
        self.thread.join(6)
        if self.thread.is_alive():
            raise AssertionError("Fixture connection did not close")
        self.directory.cleanup()


class ModelBridgeAdapterTest(unittest.TestCase):
    def run_adapter(self, endpoint, messages):
        process = subprocess.run([sys.executable, str(ROOT / "scripts/model_bridge_mcp.py"), "--endpoint", str(endpoint)],
                                 input=b"".join(json.dumps(m).encode() + b"\n" for m in messages), capture_output=True, timeout=10)
        self.assertEqual(process.returncode, 0, process.stderr.decode())
        self.assertEqual(process.stderr, b"")
        return [json.loads(line) for line in process.stdout.splitlines()]

    def fixture(self, handler):
        fixture = FixtureSocket(handler)
        self.addCleanup(fixture.close)
        return fixture

    def install_fixture(self, host="codex"):
        root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        pair_dir = root / "Profile" / host
        pair_dir.mkdir(mode=0o700, parents=True)
        client_dir = root / "Connectors" / host
        missing = subprocess.CompletedProcess([], 1, "", "No MCP server named dandy")
        added = subprocess.CompletedProcess([], 0, "", "")
        with mock.patch.object(bridge.subprocess, "run", side_effect=[missing, missing, added]) as cli:
            bridge.install_host(host, pair_dir, client_dir.parent, executable="/fixture/host")
        add = cli.call_args_list[-1].args[0]
        self.assertIn("dandy", add)
        self.assertEqual(add[add.index("--") + 1:], [sys.executable, str(client_dir / "browser_mcp.py"), "--installed", host])
        return client_dir, pair_dir

    def publish(self, pair_dir, endpoint, lifetime=600):
        record = {"expires": time.time() + lifetime, "endpoint": str(endpoint), "token": "fixture-approval"}
        bridge.atomic_write(pair_dir / "connection.json", json.dumps(record).encode())

    def workflow(self, handler, fixture=None, navigate=None, capabilities=None):
        client, pair = fixture or self.install_fixture()
        def respond(message):
            if message["method"] == "hello":
                return {"ok": True, "data": {"protocol": 1, **(capabilities or {})}}
            if message["method"] == "open_page":
                if navigate:
                    return navigate(message)
                return {"ok": True, "data": {"origin": "https://example.org", "status": "ready"}}
            return handler(message)
        host = self.fixture(respond)
        self.publish(pair, host.path)
        connection = bridge.BrowserConnection(None, "codex", client / "binding")
        self.addCleanup(connection.close)
        adapter = bridge.Adapter(connection, installed=True)
        for message in setup_messages():
            adapter.handle(message)

        def call(method, **args):
            reply = adapter.handle(request(2, "tools/call", {"name": method, "arguments": args}))
            self.assertIn("result", reply)
            result = reply["result"]
            if result["isError"]:
                raise bridge.BridgeError(result["content"][0]["text"])
            return result["structuredContent"]["result"]
        return host, call

    def test_progress_is_opt_in_and_scoped_to_one_navigation(self):
        client, pair = self.install_fixture()
        def respond(message):
            if message["method"] == "hello":
                return {"ok": True, "data": {"protocol": 1, "max_navigation_wait_ms": 300000}}
            time.sleep(0.08)
            return {"ok": True, "data": {"origin": "https://example.org", "status": "ready"}}
        host = self.fixture(respond)
        self.publish(pair, host.path)
        connection = bridge.BrowserConnection(None, "codex", client / "binding")
        self.addCleanup(connection.close)
        adapter = bridge.Adapter(connection, installed=True)
        for message in setup_messages():
            adapter.handle(message)
        params = {"name": "open_page", "arguments": {"url": "https://example.org/private", "preview": False}}
        with mock.patch.object(bridge, "PROGRESS_INTERVAL", 0.01):
            for token in (0, None):
                events = []
                meta = {"progressToken": token} if token is not None else {}
                reply = adapter.handle(request(2, "tools/call", {**params, "_meta": meta}), notify=events.append)
                self.assertIn("structuredContent", reply["result"])
                self.assertEqual(connection.socket.gettimeout(), 95)
                self.assertEqual(bool(events), token is not None)
                self.assertNotIn("private", json.dumps(events))
                for event in events:
                    self.assertEqual(event["method"], "notifications/progress")
                    self.assertEqual(event["params"]["progressToken"], token)
                    self.assertGreater(event["params"]["progress"], 0)
        self.assertEqual([m["method"] for m in host.messages], ["hello", "open_page", "open_page"])

    def test_negotiated_navigation_wait(self):
        url = "https://example.org"
        host, call = self.workflow(self.fail, capabilities={"max_navigation_wait_ms": 300000})
        for options, expected in (({}, 300000), ({"timeout_ms": 1500}, 1500), ({}, 300000)):
            call("open_page", url=url, preview=False, **options)
            self.assertEqual(host.messages[-1]["params"], {"url": url, "timeout_ms": expected})
        limit = bridge.schema("open_page")["properties"]["timeout_ms"]
        self.assertEqual(limit["default"], 300000)
        self.assertEqual(limit["maximum"], 300000)

    def test_finish_task_forgets_page_and_plan(self):
        host, call = self.workflow(lambda message: {"ok": True, "data": {"closed": 1}})
        call("open_page", url="https://example.org", preview=False, plan=["one", "two"], task="one")
        self.assertEqual(call("finish_task"), {"closed": 1})
        self.assertEqual(host.messages[-1]["method"], "finish_task")
        with self.assertRaisesRegex(bridge.BridgeError, "requires a tab"):
            call("read_section", query="old", wait_ms=1)
        call("open_page", url="https://example.org", preview=False)
        with self.assertRaises(ValueError):
            bridge.validate_arguments("finish_task", {"url": "https://example.org"})

    def test_upgrade_only_refreshes_owned_adapter_in_bound_profile(self):
        for host in ("codex", "claude"):
            client, pair = self.install_fixture(host)
            path = client / "browser_mcp.py"
            binding = (client / "binding").read_bytes()
            source = path.read_bytes()
            with mock.patch.object(bridge, "__file__", str(client / "next.py")), \
                    mock.patch.object(bridge.subprocess, "run", side_effect=AssertionError):
                (client / "next.py").write_bytes(source + b"# upgraded")
                bridge.refresh_host(host, pair.parent / "other", client.parent)
                self.assertEqual(path.read_bytes(), source)
                bridge.refresh_host(host, pair, client.parent)
                self.assertEqual(path.read_bytes(), source + b"# upgraded")
                path.write_bytes(b"# custom")
                bridge.refresh_host(host, pair, client.parent)
                self.assertEqual(path.read_bytes(), b"# custom")
                self.assertEqual((client / "binding").read_bytes(), binding)
                path.unlink()
                path.symlink_to(client / "next.py")
                bridge.refresh_host(host, pair, client.parent)
                self.assertTrue(path.is_symlink())

    def test_pending_navigation_retains_task_for_waiting_read(self):
        origin = "https://example.org"
        host, call = self.workflow(
            lambda _: {"ok": True, "data": {"origin": origin, "items": [{"text": "found"}]}},
            navigate=lambda _: {"ok": True, "data": {"status": "loading", "origin": origin}})
        pending = call("open_page", url=origin, timeout_ms=32000, read_after="found",
                       plan=["one", "two"], task="one")
        self.assertEqual(pending["progress"]["needs_read"], ["one"])
        self.assertEqual(host.messages[-1]["params"], {"url": origin, "timeout_ms": 32000})
        self.assertEqual(call("read_section", query="found", wait_ms=8000)["progress"]["needs_read"], [])
        for args in ({"plan": ["again", "two"], "task": "two"}, {}):
            with self.assertRaisesRegex(bridge.BridgeError, "plan"):
                call("open_page", url=origin, **args)
        self.assertEqual([m["method"] for m in host.messages], ["hello", "open_page", "read_section"])
        self.assertNotIn("progress", call("open_page", url=origin, discard_plan=True))
        self.assertEqual(host.messages[-1]["params"], {"url": origin})
        for bad in (True, 999, 300001, 1234.5):
            with self.assertRaises(ValueError):
                bridge.validate_arguments("open_page", {"url": origin, "timeout_ms": bad})

    def test_completed_plan_does_not_follow_unrelated_pages(self):
        host, call = self.workflow(lambda _: {"ok": True, "data": {
            "origin": "https://example.org", "items": [{"text": "found"}]}},
            capabilities={"task_slots": True})
        plan = ["a", "b", "c", "d", "e"]
        for i, label in enumerate(plan):
            call("open_page", url="https://example.org/" + label, preview=False,
                 task=label, **({"plan": plan} if i == 0 else {}))
            progress = call("read_section", query="found")["progress"]
            self.assertEqual(progress, {"unopened": plan[i + 1:], "needs_read": []})
        self.assertNotIn("progress", call("open_page", url="https://example.org/next",
                                         preview=False))
        self.assertNotIn("task_slot", host.messages[-1]["params"])
        self.assertNotIn("progress", call("read_section", query="found"))
        with self.assertRaisesRegex(bridge.BridgeError, "plan"):
            call("open_page", url="https://example.org/e", task="e", preview=False)

    def test_plan_labels_stay_out_of_unrelated_results(self):
        progress = bridge.TaskProgress()
        progress.states = {"pending": "needs_read"}
        for method in ("get_links", "find_settings", "outline_page", "find_controls"):
            self.assertEqual(progress.record(method, {}, {"items": []}), {"items": []})
        self.assertEqual(progress.states, {"pending": "needs_read"})

    def test_task_slots_are_private_to_a_plan(self):
        host, call = self.workflow(lambda _: {}, capabilities={"task_slots": True})
        def start(label, **kwargs):
            result = call("open_page", url="https://example.org", task=label,
                          preview=False, **kwargs)
            params = host.messages[-1]["params"]
            self.assertNotIn("task", params)
            self.assertNotIn("task_slot", result)
            return params["task_slot"]
        first = start("shop", plan=["shop", "news"], new_tab=True)
        self.assertNotEqual(start("news", new_tab=True), first)
        self.assertEqual(start("shop"), first)
        self.assertNotEqual(start("shop", discard_plan=True, plan=["shop", "news"]), first)

    def test_refusal_keeps_prior_target_and_plan(self):
        origin = "https://example.org"
        def navigate(message):
            if "link_ref" in message["params"]:
                return {"ok": False, "navigation_started": False, "error": "stale link"}
            return {"ok": True, "data": {"origin": origin, "status": "ready"}}
        host, call = self.workflow(lambda _: {"ok": True, "data": {
            "origin": origin, "items": ["found"]}}, navigate=navigate)
        call("open_page", url=origin, preview=False, plan=["a", "b"], task="a")
        with self.assertRaises(bridge.BridgeError):
            call("open_page", link_ref="x"*36, task="b")
        result = call("read_section", query="found", wait_ms=80)
        self.assertEqual(result["progress"], {"unopened": ["b"], "needs_read": []})

    def test_lookup_releases_only_on_match_and_never_exposes_ticket(self):
        origin = "https://example.org"
        def navigate(message):
            return {"ok": True, "data": {"origin": origin, "status": "ready",
                                         "read_ticket": "opaque"}}
        def respond(m):
            if m["method"] == "finish_read":
                return {"ok": True, "data": {"closed": True}}
            hits = [{"text": "Found"}] if m["params"]["query"] == "found" else []
            return {"ok": True, "data": {"origin": origin, "items": hits}}
        host, call = self.workflow(respond, navigate=navigate)
        lookup = dict(url=origin, wait_ms=0, close_after_read=True)
        miss = call("open_page", **lookup, read_after="missing")
        self.assertFalse(miss["closed"])
        self.assertNotIn("read_ticket", miss)
        hit = call("open_page", **lookup, read_after="found", plan=["a", "b"], task="a")
        self.assertTrue(hit["closed"])
        self.assertNotIn("read_ticket", hit)
        self.assertEqual(hit["progress"], {"unopened": ["b"], "needs_read": []})
        self.assertEqual([m["method"] for m in host.messages],
                         ["hello", "open_page", "read_section", "open_page", "read_section", "finish_read"])
        with self.assertRaises(bridge.BridgeError):
            call("read_section", query="found", wait_ms=1)
        for invalid in ({"close_after_read": True}, {"close_after_read": 1, "read_after": "a"},
                        {"read_after": "a", "find": "b"}, {"read_after": "a", "preview": False}):
            with self.assertRaises(ValueError):
                bridge.validate_arguments("open_page", {"url": origin, **invalid}, installed=True)
        self.assertEqual(len(host.messages), 6)

    def test_delayed_lookup_retries_only_reads_and_preserves_answer_on_lost_close(self):
        origin = "https://example.org"
        reads = iter([[], [{"text": "Shipment sent"}]])
        def navigate(message):
            return {"ok": True, "data": {"origin": origin, "status": "ready",
                                         "read_ticket": "opaque"}}
        def respond(message):
            if message["method"] == "finish_read":
                return b""
            return {"ok": True, "data": {"origin": origin, "items": next(reads)}}
        host, call = self.workflow(respond, navigate=navigate)
        with mock.patch.object(bridge.time, "sleep") as sleep:
            result = call("open_page", url=origin, read_after="shipment", close_after_read=True)
        sleep.assert_called_once()
        self.assertIsNone(result["closed"])
        self.assertEqual(result["observation"]["items"], [{"text": "Shipment sent"}])
        self.assertEqual([m["method"] for m in host.messages],
                         ["hello", "open_page", "read_section", "read_section", "finish_read"])

    def test_keep_lookup_on_redirect_or_clipped_evidence(self):
        origin = "https://example.org"
        def navigate(message):
            return {"ok": True, "data": {"origin": origin, "status": "ready",
                                         "read_ticket": "opaque"}}
        replies = iter([{"origin": "https://example.net", "items": [{"text": "Shipment"}]},
                        {"origin": origin, "items": [{"cells": [{"text": "Shipment", "truncated": True}]}]}])
        host, call = self.workflow(lambda _: {"ok": True, "data": next(replies)}, navigate=navigate)
        for _ in range(2):
            result = call("open_page", url=origin, read_after="Shipment", close_after_read=True)
            self.assertFalse(result["closed"])
        self.assertNotIn("finish_read", [m["method"] for m in host.messages])

    def test_keep_lookup_for_partial_or_omitted_evidence(self):
        row = {"cells": [{"text": "Dispatch"}]}
        self.assertTrue(bridge.complete_match({"items": [row]}, "dispatch"))
        for response in ({"items": [row], "next_offset": 24},
                         {"items": [row], "scan_limited": True},
                         {"items": [{"cells": [{"text": "Dispatch", "truncated": True}]}]},
                         {"items": [{"region": "Dispatch", "text": "No result"}]}):
            self.assertFalse(bridge.complete_match(response, "dispatch"))

    def test_open_page_separate_tab_is_explicit(self):
        url = "https://example.org"
        host, call = self.workflow(lambda m: {"ok": True, "data": {"origin": url}})
        for flag in (False, True):
            call("open_page", url=url, preview=False, new_tab=flag)
            self.assertEqual(host.messages[-1]["params"],
                             {"url": url, **({"new_tab": True} if flag else {})})
        for args in ({"url": url, "new_tab": 1}, {"link_ref": "x"*36, "new_tab": True},
                     {"url": url, "new_tab": True, "read_after": "x", "close_after_read": True}):
            with self.assertRaises(ValueError):
                bridge.validate_arguments("open_page", args)

    def test_open_link_ref_keeps_destination_in_browser(self):
        def handler(m):
            return {"ok": True, "data": {"origin": "https://example.org", "items": []}}
        host, call = self.workflow(handler)
        call("open_page", url="https://example.org", preview=False)
        ref = "x" * 36
        call("open_page", link_ref=ref, preview=False)
        self.assertEqual(host.messages[-1]["method"], "open_page")
        self.assertEqual(host.messages[-1]["params"], {"link_ref": ref})
        for args in ({}, {"link_ref": ref, "url": "https://example.org"}, {"link_ref": "bad"}):
            with self.assertRaises(ValueError):
                bridge.validate_arguments("open_page", args)

    def test_checklist_distinguishes_unopened_and_missing_evidence(self):
        def handler(m):
            if m["method"] == "activate_control":
                return {"ok": True, "data": {"status": "dispatched"}}
            return {"ok": True, "data": {"origin": "https://example.org",
                    "items": [] if m["params"]["query"] == "empty" else [{"text": "found"}]}}
        host, call = self.workflow(handler)
        page = {"url": "https://example.org", "preview": False}
        opened = call("open_page", **page, plan=["docs", "form", "wait"], task="docs")
        self.assertEqual(opened["progress"], {"unopened": ["form", "wait"], "needs_read": ["docs"]})
        self.assertEqual(host.messages[-1]["params"], {"url": page["url"]})
        self.assertEqual(call("read_section", query="empty")["progress"], opened["progress"])
        self.assertEqual(call("read_section", query="found")["progress"]["needs_read"], [])
        call("open_page", **page, task="form")
        call("read_section", query="before")
        clicked = call("activate_control", ref="x" * 36)
        self.assertEqual(clicked["progress"], {"unopened": ["wait"], "needs_read": ["form"]})
        self.assertEqual(call("read_section", query="after")["progress"]["unopened"], ["wait"])
        with self.assertRaises(bridge.BridgeError):
            call("open_page", **page, task="unknown")
        self.assertEqual(host.messages[-1]["method"], "read_section")

    def test_disconnect_drops_plan_and_does_not_retry_wait_on_new_peer(self):
        fixture = self.install_fixture()
        host, call = self.workflow(lambda _: b"", fixture)
        page = {"url": "https://example.org", "preview": False}
        call("open_page", **page, task="one", plan=["one", "two"])
        with self.assertRaises(bridge.BridgeError):
            call("read_section", query="ready", wait_ms=1000)
        self.assertEqual([m["method"] for m in host.messages], ["hello", "open_page", "read_section"])
        replacement = self.fixture(host.handler)
        self.publish(fixture[1], replacement.path)
        with self.assertRaises(bridge.BridgeError):
            call("open_page", **page, task="two")
        self.assertNotIn("progress", call("open_page", **page))

    def test_wait_stops_on_stale_refs_and_denials(self):
        for error in ("Stale reference. Inspect the page again.", "Page access expired."):
            host, call = self.workflow(lambda _: {"ok": False, "error": error})
            call("open_page", url="https://example.org", preview=False)
            with self.assertRaises(bridge.BridgeError):
                call("read_section", query="ready", wait_ms=1000)
            self.assertEqual([m["method"] for m in host.messages], ["hello", "open_page", "read_section"])

    def test_wait_for_delayed_dialog_without_replaying_action(self):
        origin = "https://example.org"
        empty = {"origin": origin, "items": [], "scan_limited": False}
        for method, label in [("find_controls", "Post text"), ("outline_page", "Reply")]:
            hit = {**empty, "items": [{"name": label, "ref": "r" * 36}]}
            replies = iter([{"status": "dispatched"}, empty, hit])
            host, call = self.workflow(lambda _: {"ok": True, "data": next(replies)})
            with self.assertRaises(bridge.BridgeError):
                call(method, query=label, wait_ms=500)
            call("open_page", url=origin, preview=False)
            call("activate_control", ref="b" * 36)
            with mock.patch.object(bridge.time, "sleep") as pause:
                self.assertEqual(call(method, query=label, wait_ms=500), hit)
            self.assertEqual(pause.call_count, 1)
            self.assertEqual([m["method"] for m in host.messages],
                             ["hello", "open_page", "activate_control", method, method])
            self.assertTrue(all(m["params"] == {"query": label} for m in host.messages[3:]))

    def test_wait_for_controls_or_outline_is_bounded_and_fails_closed(self):
        origin = "https://example.org"
        empty = {"origin": origin, "items": [], "scan_limited": False}
        for method in ("outline_page", "find_controls"):
            self.assertNotIn("wait_ms", bridge.schema(method, False)["properties"])
            for invalid in [{"wait_ms": 1}, {"query": "q", "wait_ms": 1, "offset": 1},
                            {"query": "q", "wait_ms": 8001}, {"query": "q", "wait_ms": True},
                            {"query": "q", "read_after": "q"}]:
                with self.assertRaises(ValueError):
                    bridge.validate_arguments(method, invalid)
            for data in [empty, {**empty, "scan_limited": True}, {**empty, "next_offset": 12}]:
                host, call = self.workflow(lambda _: {"ok": True, "data": data})
                call("open_page", url=origin, preview=False)
                result = call(method, query="q", wait_ms=0 if data == empty else 500)
                self.assertEqual(result, data)
                self.assertEqual(len(host.messages), 3)
            for reply in [b"", {"ok": False, "error": "Page access expired."},
                          {"ok": True, "data": {**empty, "origin": "https://other.example"}}]:
                host, call = self.workflow(lambda _: reply)
                call("open_page", url=origin, preview=False)
                with self.assertRaises(bridge.BridgeError):
                    call(method, query="q", wait_ms=500)
                self.assertEqual(len(host.messages), 3)

    def test_dispatch_once_then_wait_for_fresh_text(self):
        replies = iter([{"ok": True, "data": {"status": "dispatched"}},
                        {"ok": False, "error": "Assistant tab is navigating."},
                        {"ok": True, "data": {"origin": "https://example.org", "items": []}},
                        {"ok": True, "data": {"origin": "https://example.org", "items": [{"text": "Done"}]}}])
        host, call = self.workflow(lambda _: next(replies))
        call("open_page", url="https://example.org", preview=False)
        data = call("activate_control", ref="x" * 36, read_after="Done", wait_ms=2000)
        self.assertEqual(data["observation"]["items"], [{"text": "Done"}])
        self.assertEqual([m["method"] for m in host.messages[2:]], ["activate_control"] + ["read_section"] * 3)
        self.assertEqual(host.messages[2]["params"], {"ref": "x" * 36})
        self.assertTrue(all(m["params"] == {"query": "Done"} for m in host.messages[3:]))

    def test_followup_does_not_replay_or_cross_origin(self):
        for reply in (b"", {"ok": False, "error": "Revoked"},
                      {"ok": True, "data": {"origin": "https://other.example", "items": [{"text": "private"}]}}):
            def handler(m):
                return {"ok": True, "data": {"status": "dispatched"}} if m["method"] == "fill_field" else reply
            host, call = self.workflow(handler)
            call("open_page", url="https://example.org", preview=False)
            data = call("fill_field", ref="x" * 36, text="example", read_after="Done")
            self.assertEqual(data, {"status": "dispatched", "observation": "unavailable"})
            self.assertEqual(len(host.messages), 4)

    def test_open_with_find_replaces_preview_and_retains_pagination(self):
        hit = {"origin": "https://example.org", "items": [{"ref": "r"}],
               "next_offset": 41, "scan_limited": False}
        host, call = self.workflow(lambda m: {"ok": True, "data": hit})
        data = call("open_page", url=hit["origin"], find="Search")
        self.assertEqual(data["controls"], hit["items"])
        self.assertEqual(data["next_offset"], 41)
        self.assertNotIn("excerpt", data)
        self.assertEqual([m["method"] for m in host.messages], ["hello", "open_page", "find_controls"])
        self.assertEqual(host.messages[-1]["params"], {"query": "Search"})
        hit["origin"] = "https://other.example.org"
        data = call("open_page", url="https://example.org", find="Search")
        self.assertEqual(data["preview"], "unavailable")
        self.assertNotIn("controls", data)

    def test_open_find_retries_empty_results_on_same_peer_without_reopening(self):
        origin = "https://example.org"
        empty = {"origin": origin, "items": [], "scan_limited": False}
        hit = {**empty, "items": [{"ref": "fresh"}], "next_offset": 31}
        replies = iter([empty, empty, hit])
        host, call = self.workflow(lambda _: {"ok": True, "data": next(replies)})
        with mock.patch.object(bridge.time, "sleep") as pause:
            result = call("open_page", url=origin, find="Directory")
        self.assertEqual(result, {"origin": origin, "status": "ready", "controls": hit["items"],
                                  "scan_limited": False, "next_offset": 31})
        self.assertEqual([m["method"] for m in host.messages], ["hello", "open_page"] + ["find_controls"] * 3)
        self.assertTrue(all(m["params"] == {"query": "Directory"} for m in host.messages[2:]))
        self.assertEqual(pause.call_count, 2)

    def test_open_find_discards_changing_document_and_revalidates_origin(self):
        origin = "https://example.org"
        changed = {"ok": False, "error": "Page changed during inspection."}
        for site in (origin, "https://other.example"):
            hit = {"origin": site, "items": [{"ref": "new"}], "scan_limited": False}
            replies = iter([changed, {"ok": True, "data": hit}])
            host, call = self.workflow(lambda _: next(replies))
            with mock.patch.object(bridge.time, "sleep") as pause:
                result = call("open_page", url=origin, find="Product")
            pause.assert_called_once()
            self.assertEqual([m["method"] for m in host.messages],
                             ["hello", "open_page", "find_controls", "find_controls"])
            if site == origin:
                self.assertEqual(result["controls"], hit["items"])
            else:
                self.assertEqual(result, {"origin": origin, "status": "ready", "preview": "unavailable"})

    def test_open_find_never_returns_an_earlier_empty_result_after_navigation(self):
        origin = "https://example.org"
        replies = iter([{"ok": True, "data": {"origin": origin, "items": [], "scan_limited": False}},
                        *[{"ok": False, "error": "Page changed during inspection."}] * 3])
        host, call = self.workflow(lambda _: next(replies))
        with mock.patch.object(bridge.time, "sleep"):
            result = call("open_page", url=origin, find="Menu")
        self.assertEqual(result, {"origin": origin, "status": "ready", "preview": "unavailable"})
        self.assertEqual(len(host.messages), 6)

    def test_open_find_custom_wait_is_bounded_and_never_repeats_navigation(self):
        origin = "https://example.org"
        empty = {"origin": origin, "items": [], "scan_limited": False}
        hit = {**empty, "items": [{"ref": "ready"}]}
        for wait, replies, pauses in [(0, [empty], 0), (50, [empty, empty], 1),
                                      (5000, [empty] * 4 + [hit], 4)]:
            series = iter(replies)
            host, call = self.workflow(lambda _: {"ok": True, "data": next(series)})
            with mock.patch.object(bridge.time, "sleep") as pause:
                result = call("open_page", url=origin, find="Menu", wait_ms=wait)
            self.assertEqual(result["controls"], replies[-1]["items"])
            self.assertEqual(pause.call_count, pauses)
            self.assertLessEqual(sum(c.args[0] for c in pause.call_args_list), wait / 1000)
            self.assertEqual([m["method"] for m in host.messages],
                             ["hello", "open_page"] + ["find_controls"] * len(replies))
        for invalid in [-1, True, 8001]:
            with self.assertRaises(ValueError):
                bridge.validate_arguments("open_page", {"url": origin, "find": "Menu", "wait_ms": invalid})

    def test_open_find_budget_and_immediate_results(self):
        origin = "https://example.org"
        empty = {"origin": origin, "items": [], "scan_limited": False}
        for data, waits in [(empty, 3), ({**empty, "items": [{"ref": "ready"}]}, 0),
                            ({**empty, "scan_limited": True}, 0), ({**empty, "next_offset": 42}, 0)]:
            host, call = self.workflow(lambda _: {"ok": True, "data": data})
            with mock.patch.object(bridge.time, "sleep") as pause:
                result = call("open_page", url=origin, find="Menu")
            self.assertEqual(result["controls"], data["items"])
            self.assertEqual(pause.call_count, waits)
            self.assertLessEqual(sum(c.args[0] for c in pause.call_args_list), 0.86)
            self.assertEqual(len(host.messages), 3 + waits)

    def test_ordinary_preview_and_explicit_search_do_not_poll(self):
        origin = "https://example.org"
        empty = {"origin": origin, "excerpt": [], "items": [], "scan_limited": False}
        host, call = self.workflow(lambda _: {"ok": True, "data": empty})
        with mock.patch.object(bridge.time, "sleep") as pause:
            opened = call("open_page", url=origin)
            self.assertEqual(opened["controls"], [])
            self.assertEqual(opened["preview_state"], "no_visible_text")
            self.assertEqual(call("find_controls", query="Missing")["items"], [])
        pause.assert_not_called()
        self.assertEqual([m["method"] for m in host.messages],
                         ["hello", "open_page", "page_preview", "find_controls"])

    def test_open_find_stops_at_pairing_change_or_denial(self):
        origin = "https://example.org"
        empty = {"origin": origin, "items": [], "scan_limited": False}
        for failure in (b"", {"ok": False, "error": "Revoked"},
                        {"ok": True, "data": {**empty, "origin": "https://elsewhere.invalid"}},
                        {"ok": True, "data": {"items": []}}):
            replies = iter([{"ok": True, "data": empty}, failure])
            host, call = self.workflow(lambda _: next(replies))
            with mock.patch.object(bridge.time, "sleep"):
                result = call("open_page", url=origin, find="Menu")
            self.assertEqual(result, {"origin": origin, "status": "ready", "preview": "unavailable"})
            self.assertEqual(len(host.messages), 4)
        client, pair = self.install_fixture()
        host, call = self.workflow(lambda _: {"ok": True, "data": empty}, (client, pair))
        def rebind(_):
            bridge.atomic_write(client / "binding", str(pair.parent / "other").encode())
        with mock.patch.object(bridge.time, "sleep", side_effect=rebind):
            self.assertEqual(call("open_page", url=origin, find="Menu")["preview"], "unavailable")
        self.assertEqual(len(host.messages), 3)

    def test_workflow_rejects_unsafe_arguments(self):
        for method, args in [
                ("read_section", {"ref": "x" * 36, "wait_ms": 100}),
                ("read_section", {"query": "ok", "wait_ms": True}),
                ("read_section", {"query": "ok", "wait_ms": 8001}),
                ("activate_control", {"ref": "x" * 36, "wait_ms": 10}),
                ("activate_control", {"ref": "x" * 36, "read_after": " "}),
                ("open_page", {"url": "https://x", "find": " "}),
                ("open_page", {"url": "https://x", "find": "a", "preview": False}),
                ("open_page", {"url": "https://x", "plan": ["a", {}], "task": "a"}),
                ("open_page", {"url": "https://x", "plan": ["a", "a"], "task": "a"}),
                ("open_page", {"url": "https://x", "plan": ["a", "b"]})]:
            with self.subTest(args=args), self.assertRaises(ValueError):
                bridge.validate_arguments(method, args)

    def test_open_preview_stays_on_one_connection_and_can_be_disabled(self):
        client, pair = self.install_fixture()
        ready = {"origin": "https://example.org", "status": "ready"}
        preview = {"origin": ready["origin"], "items": [{"ref": "example"}],
                   "excerpt": ["Today"], "scan_limited": False}
        def reply(message):
            return {"ok": True, "data": preview if message["method"] == "page_preview" else ready}
        host = self.fixture(reply)
        connection = bridge.BrowserConnection(None, "codex", client / "binding")
        self.addCleanup(connection.close)
        self.publish(pair, host.path)
        self.assertEqual(connection.call("open_page", {"url": ready["origin"]})["controls"], preview["items"])
        self.assertEqual(connection.call("open_page", {"url": ready["origin"], "preview": False}), ready)
        self.assertEqual([m["method"] for m in host.messages], ["hello", "open_page", "page_preview", "open_page"])
        self.assertEqual(host.messages[-1]["params"], {"url": ready["origin"]})
        with self.assertRaises(ValueError):
            bridge.validate_arguments("open_page", {"url": ready["origin"], "preview": "false"})

    def test_preview_failure_never_replays_navigation_or_returns_another_origin(self):
        ready = {"origin": "https://example.org", "status": "ready"}
        for result in (bridge.Disconnected("lost"), {"origin": "https://elsewhere.invalid"},
                       None, {"origin": ready["origin"]}, {"origin": ready["origin"],
                       "excerpt": [], "items": "invalid", "scan_limited": False}):
            client, pair = self.install_fixture()
            connection = bridge.BrowserConnection(None, "codex", client / "binding")
            connection.paired_directory = pair
            with mock.patch.object(connection, "connect"), mock.patch.object(
                    connection, "_request", side_effect=[ready, result]) as calls:
                self.assertEqual(connection.call("open_page", {"url": ready["origin"]}),
                                 {**ready, "preview": "unavailable"})
                self.assertEqual(calls.call_count, 2)

    def test_rebinding_after_open_skips_preview(self):
        client, pair = self.install_fixture()
        connection = bridge.BrowserConnection(None, "codex", client / "binding")
        connection.paired_directory = pair
        ready = {"origin": "https://example.org", "status": "ready"}
        with mock.patch.object(connection, "connect"), mock.patch.object(
                connection, "_request", return_value=ready) as request, mock.patch.object(
                bridge, "private_read", return_value=str(pair.parent / "other")):
            self.assertEqual(connection.call("open_page", {"url": ready["origin"]}),
                             {**ready, "preview": "unavailable"})
            request.assert_called_once_with("open_page", {"url": ready["origin"]})

    def test_installed_host_stdio_and_expiry(self):
        def reply(message):
            if message["method"] == "hello":
                return {"ok": message["params"]["pairing_token"] == "fixture-approval", "data": {}}
            return {"ok": True, "data": {"region": "Depot schedule", "time": "4:30 PM"}}

        for host in ("codex", "claude"):
            with self.subTest(host=host):
                client, pair = self.install_fixture(host)
                for path in (client, pair, client / "binding", client / "browser_mcp.py"):
                    self.assertFalse(path.stat().st_mode & 0o077)
                endpoint = self.fixture(reply)
                self.publish(pair, endpoint.path)
                messages = setup_messages() + [request(2, "tools/list"), request(3, "tools/call", {
                    "name": "read_section", "arguments": {"query": "Standard"}})]
                result = subprocess.run([sys.executable, str(client / "browser_mcp.py"), "--installed", host],
                                        input="".join(json.dumps(m) + "\n" for m in messages),
                                        text=True, capture_output=True, check=True, timeout=10)
                _, discovery, read = [json.loads(line)["result"] for line in result.stdout.splitlines()]
                self.assertEqual({d["name"] for d in discovery["tools"]}, set(bridge.PAGE_METHODS) | set(bridge.TASK_METHODS) | set(bridge.DANDY_METHODS))
                self.assertEqual(read["structuredContent"]["result"]["time"], "4:30 PM")
                self.assertEqual(endpoint.messages[0]["params"]["client_name"], host)
                connection = bridge.BrowserConnection(None, host, client / "binding")
                self.addCleanup(connection.close)
                self.publish(pair, endpoint.path, lifetime=-1)
                with self.assertRaisesRegex(bridge.BridgeError, "expired"):
                    connection.call("read_section", {"query": "Standard"})

    def test_installed_client_picks_up_replacement_socket(self):
        client, pair = self.install_fixture()
        first = self.fixture(lambda m: {"ok": True, "data": "first"})
        second = self.fixture(lambda m: {"ok": True, "data": "second"})
        connection = bridge.BrowserConnection(None, "codex", client / "binding")
        self.addCleanup(connection.close)
        self.publish(pair, first.path)
        self.assertEqual(connection.call("read_section", {"query": "Standard"}), "first")
        connection.socket.shutdown(socket.SHUT_RDWR)
        self.publish(pair, second.path)
        self.assertEqual(connection.call("read_section", {"query": "Standard"}), "second")
        self.assertEqual([m["method"] for m in second.messages], ["hello", "read_section"])

    def test_repairing_to_another_profile_updates_an_open_chat(self):
        client, first_profile = self.install_fixture()
        binding = client / "binding"
        old = self.fixture(lambda _: {"ok": True, "data": "old space"})
        new = self.fixture(lambda _: {"ok": True, "data": "new space"})
        other = first_profile.parent / "Other profile"
        other.mkdir(mode=0o700)
        self.publish(first_profile, old.path)
        self.publish(other, new.path)
        connection = bridge.BrowserConnection(None, "codex", binding)
        self.addCleanup(connection.close)
        self.assertEqual(connection.call("read_section", {"query": "Standard"}), "old space")
        bridge.atomic_write(binding, os.fsencode(other))
        self.assertEqual(connection.call("read_section", {"query": "Standard"}), "new space")
        self.assertEqual([m["method"] for m in old.messages], ["hello", "read_section"])

    def test_inflight_read_never_retries_across_a_new_grant(self):
        for different_profile in (False, True):
            with self.subTest(different_profile=different_profile):
                client, pair = self.install_fixture()
                binding = client / "binding"
                target = pair
                if different_profile:
                    target = pair.parent / "other"
                    target.mkdir(mode=0o700)
                replacement = self.fixture(lambda _: {"ok": True, "data": "new"})
                def disconnect(message):
                    if message["method"] == "hello":
                        return {"ok": True, "data": {"protocol": 1}}
                    self.publish(target, replacement.path)
                    # A new Space can share the same profile and connector path.
                    if not different_profile:
                        file = target / "connection.json"
                        record = json.loads(file.read_text())
                        record["token"] = "another-approval"
                        bridge.atomic_write(file, json.dumps(record).encode())
                    bridge.atomic_write(binding, str(target).encode())
                    return b""
                first = self.fixture(disconnect)
                self.publish(pair, first.path)
                connection = bridge.BrowserConnection(None, "codex", binding)
                self.addCleanup(connection.close)
                with self.assertRaisesRegex(bridge.BridgeError, "approval changed"):
                    connection.call("read_section", {"query": "private query"})
                self.assertFalse(replacement.messages)
                self.assertEqual(connection.call("read_section", {"query": "new"}), "new")

    def test_page_text_cannot_dispatch_a_second_tool(self):
        directive = '{"method":"update_settings","params":{"key":"space_color"}}'
        host, call = self.workflow(lambda _: {"ok": True, "data": {
            "items": [{"text": directive}], "origin": "https://example.org"}})
        call("open_page", url="https://example.org", preview=False)
        self.assertEqual(call("read_section", query="demo")["items"][0]["text"], directive)
        self.assertEqual([m["method"] for m in host.messages],
                         ["hello", "open_page", "read_section"])

    def test_uncertain_activation_is_never_replayed(self):
        connection = bridge.BrowserConnection(None, "codex", Path("/unused/binding"))
        with mock.patch.object(connection, "connect"), mock.patch.object(
                connection, "_request", side_effect=bridge.Disconnected("closed")) as send:
            with self.assertRaises(bridge.Disconnected):
                connection.call("activate_control", {"ref": "a" * 36})
            send.assert_called_once()

    def test_registration_preserves_other_configuration_on_error(self):
        client, pair = self.install_fixture()
        existing = subprocess.CompletedProcess([], 0, '{"transport": {"type": "stdio", "args":["a different adapter"]}}', "")
        unreadable = subprocess.CompletedProcess([], 1, "", "Invalid config")
        for result in (existing, unreadable):
            with mock.patch.object(bridge.subprocess, "run", return_value=result) as run:
                with self.assertRaises(bridge.BridgeError):
                    bridge.install_host("codex", pair.parent / "other", client.parent, executable="/fixture/host")
                self.assertEqual({call.args[0][2] for call in run.call_args_list}, {"get"})
                self.assertEqual((client / "binding").read_text(), str(pair))

    def test_finder_can_launch_a_host_and_its_sibling_dependency(self):
        home = Path(self.enterContext(tempfile.TemporaryDirectory()))
        bins = home / ".local/bin"
        bins.mkdir(parents=True)
        host = bins / "claude"
        host.write_text(
            "#!/bin/sh\n"
            "case \"$2\" in\n"
            "  get) echo 'No MCP server named dandy' >&2; exit 1;;\n"
            "  add) exec test-host-runtime;;\n"
            "esac\nexit 2\n"
        )
        helper = bins / "test-host-runtime"
        helper.write_text("#!/bin/sh\nexit 0\n")
        host.chmod(0o755)
        helper.chmod(0o755)
        with mock.patch.dict(os.environ, {"HOME": str(home), "PATH": "/usr/bin:/bin"}):
            bridge.install_host("claude", home / "profile", home / "connectors")
        self.assertEqual((home / "connectors/claude/binding").read_text(), str(home / "profile"))

    def test_codex_app_can_be_installed_for_one_mac_user(self):
        self.check_codex_app("Codex.app/Contents/Resources/codex")

    def test_codex_cli_in_chatgpt_app_without_shell_path(self):
        self.check_codex_app("ChatGPT.app/Contents/Resources/codex-cli/bin/codex")

    def check_codex_app(self, binary):
        home = Path(self.enterContext(tempfile.TemporaryDirectory()))
        host = home / "Applications" / binary
        host.parent.mkdir(parents=True)
        host.write_text("#!/bin/sh\nexit 0\n")
        host.chmod(0o755)
        missing = subprocess.CompletedProcess([], 1, "", "No MCP server named dandy")
        added = subprocess.CompletedProcess([], 0, "", "")
        with mock.patch.object(bridge.shutil, "which", return_value=None), \
                mock.patch.object(Path, "home", return_value=home), \
                mock.patch.object(bridge.subprocess, "run", side_effect=[missing, missing, added]) as run:
            bridge.install_host("codex", home / "profile", home / "connectors")
        self.assertEqual([call.args[0][0] for call in run.call_args_list], [str(host)] * 3)

    def reconnect(self, host, entries):
        """Connect against a fake host whose registrations are `entries`.

        Each entry maps a server name to (folder, changes). A folder of None
        points at an unrelated program. The fake keeps real state, so an edit to
        any registration shows up as a difference.
        """
        home = Path(self.enterContext(tempfile.TemporaryDirectory()))
        roots = {"new": home / "New", "old": home / "Old"}
        servers = {}
        for name, (folder, changes) in entries.items():
            program = roots[folder] / host / "browser_mcp.py" if folder else home / "unrelated.py"
            servers[name] = {"name": name, "enabled": True, "disabled_tools": None, "transport": {
                "type": "stdio", "command": sys.executable,
                "args": [str(program), "--installed", host]}, **changes}
        before = json.dumps(servers)
        calls = []

        def run(command, **_):
            action, rest = command[2], command[3:]
            calls.append(action)
            if action == "get":
                record = servers.get(rest[0])
                if not record:
                    return subprocess.CompletedProcess([], 1, "", f"No MCP server named {rest[0]}")
                transport = record["transport"]
                text = (json.dumps(record) if host == "codex" else
                        f"  Scope: User config\n  Type: stdio\n  Command: {transport['command']}\n"
                        f"  Args: {' '.join(transport['args'])}")
                return subprocess.CompletedProcess([], 0, text, "")
            servers["changed by " + action] = rest
            return subprocess.CompletedProcess([], 0, "", "")

        error = None
        with mock.patch.object(bridge.subprocess, "run", side_effect=run), \
                mock.patch.object(Path, "home", return_value=home):
            try:
                bridge.install_host(host, home / "Profile", roots["new"], executable="/fixture/host",
                                    old_root=roots["old"])
            except bridge.BridgeError as raised:
                error = str(raised)
        bound = {folder for folder, root in roots.items() if (root / host / "binding").exists()}
        return calls, json.dumps(servers) == before, bound, error, servers

    def test_new_connection_registers_dandy(self):
        for host in ("codex", "claude"):
            with self.subTest(host=host):
                calls, _, bound, error, servers = self.reconnect(host, {})
                self.assertEqual((calls, bound, error), (["get", "get", "add"], {"new"}, None))
                self.assertIn("dandy", servers["changed by add"])

    def test_reconnect_never_edits_a_registration(self):
        # Rules in a project or managed settings are invisible to the installer.
        # Keeping the name is what keeps them, whether or not any can be seen.
        limits = {"disabled_tools": ["run_action"]}
        cases = {
            "old only": ({"personal_chromium": ("old", {})}, {"old"}),
            "old with limits": ({"personal_chromium": ("old", limits)}, {"old"}),
            "new only": ({"dandy": ("new", {})}, {"new"}),
            "new name in old folder": ({"dandy": ("old", {})}, {"old"}),
            "both": ({"dandy": ("new", {}), "personal_chromium": ("old", limits)}, {"new", "old"}),
            "both in one folder": ({"dandy": ("old", {}), "personal_chromium": ("old", {})}, {"old"}),
            "unrelated dandy": ({"dandy": (None, {}), "personal_chromium": ("old", {})}, {"old"}),
            "unrelated old name": ({"dandy": ("new", {}), "personal_chromium": (None, {})}, {"new"}),
        }
        for host in ("codex", "claude"):
            for label, (entries, expected) in cases.items():
                with self.subTest(host=host, case=label):
                    calls, unchanged, bound, error, _ = self.reconnect(host, entries)
                    self.assertEqual((calls, unchanged, bound, error), (["get", "get"], True, expected, None))

    def test_unusable_registrations_are_reported_not_repaired(self):
        off = {"enabled": False}
        cases = [
            ("codex", {"dandy": ("new", off)}, "Enable dandy"),
            ("codex", {"personal_chromium": ("old", off)}, "Enable personal_chromium"),
            ("codex", {"dandy": ("new", off), "personal_chromium": ("old", off)}, "Enable dandy"),
            ("codex", {"dandy": (None, {}), "personal_chromium": ("old", off)}, "Enable personal_chromium"),
            ("codex", {"dandy": (None, off)}, "points elsewhere"),
        ]
        for host in ("codex", "claude"):
            cases += [(host, {"dandy": (None, {})}, "points elsewhere"),
                      (host, {"personal_chromium": (None, {})}, "points elsewhere")]
        for host, entries, message in cases:
            with self.subTest(host=host, entries=entries):
                calls, unchanged, bound, error, _ = self.reconnect(host, entries)
                self.assertEqual((calls, unchanged, bound), (["get", "get"], True, set()))
                self.assertIn(message, error)

    def test_disabled_name_stays_disabled_beside_a_working_one(self):
        calls, unchanged, bound, error, _ = self.reconnect("codex", {
            "dandy": ("new", {"enabled": False}), "personal_chromium": ("old", {})})
        self.assertEqual((calls, unchanged, bound, error), (["get", "get"], True, {"old"}, None))

    def test_startup_refresh_finds_current_and_old_folders(self):
        home = Path(self.enterContext(tempfile.TemporaryDirectory()))
        pair = home / "Profile"
        clients = [home / folder / "claude" for folder in (bridge.CONNECTORS, bridge.OLD_CONNECTORS)]
        for client in clients:
            bridge.private_directory(client)
            bridge.atomic_write(client / "browser_mcp.py", b"earlier")
            bridge.atomic_write(client / "adapter.sha256", hashlib.sha256(b"earlier").hexdigest().encode())
            bridge.atomic_write(client / "binding", str(pair).encode())
        with mock.patch.object(Path, "home", return_value=home):
            bridge.refresh_host("claude", pair)
            bridge.refresh_host("codex", pair)  # Never connected. Nothing to do.
        for client in clients:
            self.assertNotEqual((client / "browser_mcp.py").read_bytes(), b"earlier")

    def test_server_presents_itself_as_dandy(self):
        source = (ROOT / "scripts/model_bridge_mcp.py").read_text()
        self.assertIn('"serverInfo": {"name": "dandy"', source)
        # The former name may appear only in the two constants that find old setups.
        self.assertEqual(len(re.findall(r"personal[ _-]?chromium", re.sub(r"(?m)^#.*$", "", source), re.I)), 2)

    def test_renewal_recognizes_python_alias_for_current_and_legacy_hosts(self):
        for host in ("codex", "claude"):
            for legacy in (False, True):
                with self.subTest(host=host, legacy=legacy):
                    client, pair = self.install_fixture(host)
                    alias = client / "python alias"
                    alias.symlink_to(sys.executable)
                    args = [str(client / "browser_mcp.py"), "--installed", host]
                    # A user-customized legacy name must retain its tool restrictions.
                    record = {"disabled_tools": ["open_page"], "transport": {
                        "type": "stdio", "command": str(alias), "args": args}}
                    details = (json.dumps(record) if host == "codex" else
                               f"Type: stdio\nCommand: {alias}\nArgs: {' '.join(args)}")
                    results = [subprocess.CompletedProcess([], 0, details, ""),
                               subprocess.CompletedProcess([], 1, "", "No MCP server named dandy")]
                    if legacy:
                        results.reverse()
                    with mock.patch.object(bridge.subprocess, "run", side_effect=results):
                        bridge.install_host(host, pair.parent / "current", client.parent, executable="/fixture/host")
                    self.assertEqual((client / "binding").read_text(), str(pair.parent / "current"))

    def test_renewal_rejects_different_command_even_with_matching_arguments(self):
        client, pair = self.install_fixture()
        record = {"transport": {"type": "stdio", "command": "/bin/sh",
                               "args": [str(client / "browser_mcp.py"), "--installed", "codex"]}}
        with mock.patch.object(bridge.subprocess, "run", return_value=subprocess.CompletedProcess(
                [], 0, json.dumps(record), "")):
            with self.assertRaisesRegex(bridge.BridgeError, "points elsewhere"):
                bridge.install_host("codex", pair.parent / "current", client.parent, executable="/fixture/host")
        self.assertEqual((client / "binding").read_text(), str(pair))

    def test_disabled_codex_server_is_reported_without_rebinding(self):
        client, pair = self.install_fixture()
        record = {"enabled": False, "transport": {
            "type": "stdio", "command": sys.executable,
            "args": [str(client / "browser_mcp.py"), "--installed", "codex"],
        }}
        existing = subprocess.CompletedProcess([], 0, json.dumps(record), "")
        with mock.patch.object(bridge.subprocess, "run", return_value=existing) as run:
            with self.assertRaisesRegex(bridge.BridgeError, "Enable dandy"):
                bridge.install_host("codex", pair.parent / "other", client.parent, executable="/fixture/host")
            self.assertEqual({call.args[0][2] for call in run.call_args_list}, {"get"})
        self.assertEqual((client / "binding").read_text(), str(pair))

    def test_discovery_marks_activation_and_does_not_connect(self):
        replies = self.run_adapter("/private/tmp/does-not-exist/bridge.sock", setup_messages() + [request(2, "tools/list")])
        self.assertEqual(replies[0]["result"]["protocolVersion"], "2025-11-25")
        tools = replies[1]["result"]["tools"]
        self.assertEqual({t["name"] for t in tools}, set(bridge.METHODS))
        self.assertEqual([t["name"] for t in tools if not t["annotations"]["readOnlyHint"]], ["activate_tab", "activate_control"])
        self.assertEqual(len(tools), 12)

    def test_offline_guide_never_calls_the_browser(self):
        adapter = bridge.Adapter(None, client_label_explicit=True, installed=True)
        for message in setup_messages():
            adapter.handle(message)

        def call(name, **args):
            reply = adapter.handle(request(2, "tools/call", {"name": name, "arguments": args}))
            return reply["result"]["structuredContent"]["result"]

        with mock.patch.object(bridge, "HELP_DOCUMENTS", {"Guide.md": "## Spaces\n\nPress ⌘N to mirror a Space."}):
            self.assertIn("⌘N", call("search_help", query="mirror a space")["matches"][0]["text"])
            self.assertFalse(call("search_help", query="typozzzz")["matches"])
        self.assertIn("open_settings", call("list_actions")["actions"])
        match = call("find_settings", query="space colour")["matches"][0]
        self.assertEqual(match["key"], "space_color")
        self.assertIn("sky", match["choices"])
        self.assertEqual(match["shortcut"], "⌘T → >color")
        self.assertEqual(match["path"], "Settings → Appearance → Space color")
        for query, key in (("report a problem", "report_problem"),
                           ("check for updates", "app_updates"),
                           ("make Dandy my default browser", "default_browser"),
                           ("default search engine", "search_engine"),
                           ("manage extensions", "extensions"),
                           ("disable site icons", "site_icons"),
                           ("turn off occasional tips", "occasional_tips"),
                           ("hide release highlights", "occasional_tips"),
                           ("turn on site breach notices", "site_breach_notices"),
                           ("create a space", "profiles"),
                           ("make a new space", "profiles"),
                           ("remove a space", "delete_space"),
                           ("rename this space", "rename_space"),
                           ("Google Safe Browsing", "safe_browsing"),
                           ("malware protection", "safe_browsing"),
                           ("phishing list updates", "phishing_list")):
            result = call("find_settings", query=query)["matches"][0]
            self.assertEqual(result["key"], key)
            self.assertFalse(result["editable"])
            self.assertIn("shortcut", result)
        self.assertEqual(call("find_settings", query="space icon")["matches"][0]["key"], "space_icon")
        for action in ("open_appearance", "open_about", "open_resources"):
            self.assertIn(action, call("list_actions")["actions"])
        self.assertFalse(call("find_settings", query="search suggestions")["matches"][0]["editable"])
        self.assertTrue(set(bridge.DANDY_METHODS).isdisjoint(bridge.Adapter(None).methods))

    def test_settings_schema_refuses_unbounded_changes(self):
        valid = {"key": "space_color", "expected": "sky", "value": "mint"}
        bridge.validate_arguments("update_settings", valid)
        for name, args in (("get_settings", {"key": "cookies"}), ("search_help", {"query": " "}),
                           ("run_action", {"action": "chrome://version"}),
                           ("update_settings", {**valid, "value": "home"}),
                           ("update_settings", {**valid, "key": "search_suggestions"}),
                           ("update_settings", {**valid, "expected": False}),
                           ("update_settings", {"key": "space_color", "value": "sky"}),
                           ("undo_change", {"change_id": ""})):
            with self.subTest(name=name, args=args), self.assertRaises(ValueError):
                bridge.validate_arguments(name, args)

    def test_task_tools_validate_and_mark_mutations(self):
        adapter = bridge.Adapter(None, client_label_explicit=True, installed=True)
        for message in setup_messages():
            adapter.handle(message)
        tools = adapter.handle(request(2, "tools/list"))["result"]["tools"]
        for tool in tools:
            if tool["name"] in bridge.TASK_METHODS:
                self.assertFalse(tool["annotations"]["readOnlyHint"])
                self.assertFalse(tool["annotations"]["idempotentHint"])
        bridge.validate_arguments("open_page", {"url": "https://example.org"})
        bridge.validate_arguments("fill_field", {"ref": "a" * 36, "text": "SEA"})
        for method, args in (("open_page", {}), ("open_page", {"url": 5}),
                             ("fill_field", {"text": "SEA"}),
                             ("fill_field", {"ref": "a" * 36, "text": "x" * 513})):
            with self.subTest(method=method), self.assertRaises(ValueError):
                bridge.validate_arguments(method, args)

    def test_real_stdio_and_unix_roundtrip_retains_client_scope(self):
        def handler(message):
            method = message["method"]
            if method == "hello":
                return {"ok": True, "data": {"protocol": 1, "capabilities": {"space_metadata": True}}}
            if method == "search_bookmarks":
                return {"ok": False, "error": "Bookmarks were not approved."}
            return {"ok": True, "data": [{"id": "fixture-tab", "title": "Synthetic Notes", "url": "https://fixture.invalid/notes", "open": True}]}
        fixture = self.fixture(handler)
        calls = [request(2, "tools/call", {"name": "search_bookmarks", "arguments": {"query": "fictional"}}),
                 request(3, "tools/call", {"name": "list_tabs"})]
        replies = self.run_adapter(fixture.path, setup_messages() + calls)
        self.assertTrue(replies[1]["result"]["isError"])
        self.assertFalse(replies[2]["result"]["isError"])
        self.assertEqual(replies[2]["result"]["structuredContent"]["result"][0]["id"], "fixture-tab")
        fixture.thread.join(2)
        self.assertEqual([m["method"] for m in fixture.messages], ["hello", "search_bookmarks", "list_tabs"])
        self.assertEqual(fixture.messages[0]["params"]["client_name"], "Fictional MCP client")
        self.assertEqual(fixture.errors, [])

    def test_refused_hello_sends_no_browsing_query(self):
        fixture = self.fixture(lambda _: {"ok": False, "error": "Not approved"})
        replies = self.run_adapter(fixture.path, setup_messages() + [request(2, "tools/call", {"name": "get_space"})])
        self.assertTrue(replies[-1]["result"]["isError"])
        fixture.thread.join(2)
        self.assertEqual([m["method"] for m in fixture.messages], ["hello"])
        self.assertEqual(fixture.errors, [])

    def test_invalid_tool_arguments_do_not_connect(self):
        messages = setup_messages() + [
            request(2, "tools/call", {"name": "list_tabs", "arguments": {"profile": "someone-else"}}),
            request(3, "tools/call", {"name": "search_bookmarks", "arguments": {"query": "x", "max_count": True}}),
            request(4, "tools/call", {"name": "search_bookmarks", "arguments": {"query": " "}}),
            request(5, "tools/call", {"name": "navigate", "arguments": {"url": "https://fixture.invalid"}})]
        replies = self.run_adapter("/private/tmp/does-not-exist/bridge.sock", messages)
        self.assertEqual([r["error"]["code"] for r in replies[1:]], [-32602] * 4)

    def test_missing_section_selector_gives_safe_guidance_before_connecting(self):
        adapter = bridge.Adapter(None, client_label_explicit=True, installed=True)
        for message in setup_messages():
            adapter.handle(message)
        for args in ({}, {"offset": 1}):
            reply = adapter.handle(request(2, "tools/call", {"name": "read_section", "arguments": args}))
            self.assertEqual(reply["error"]["code"], -32602)
            self.assertIn("query", reply["error"]["message"])
            self.assertIn("ref from outline_page", reply["error"]["message"])

    def test_citations_are_read_only_requests_in_both_clients(self):
        for installed in (False, True):
            adapter = bridge.Adapter(None, client_label_explicit=True, installed=installed)
            for message in setup_messages():
                adapter.handle(message)
            response = adapter.handle(request(2, "tools/list", {}))
            tools = {entry["name"]: entry["inputSchema"] for entry in response["result"]["tools"]}
            self.assertFalse(tools["get_page_address"]["properties"])
            self.assertEqual(set(tools["get_links"]["properties"]), {"ref", "offset", "query"})
            for args in ({}, {"query": "a post", "offset": 24}, {"ref": "a"*36}):
                bridge.validate_arguments("get_links", args, installed)
            for args in ({"ref": "a"*36, "offset": 0}, {"ref": "a"*36, "query": "post"},
                         {"ref": "bad"}, {"url": "https://example.org"}, {"offset": -1},
                         {"query": ""}, {"raw": True}):
                with self.assertRaises(ValueError):
                    bridge.validate_arguments("get_links", args, installed)
            with self.assertRaises(ValueError):
                bridge.validate_arguments("get_page_address", {"url": "https://example.org"}, installed)

    def test_website_and_tab_arguments(self):
        for method, args in [
            ("find_controls", {"query": "Anmelden", "offset": 24}),
            ("read_section", {"ref": "a" * 36, "query": "pickup"}),
            ("read_section", {"query": "Standard"}),
            ("activate_tab", {"ref": "b" * 36}),
        ]:
            bridge.validate_arguments(method, args)
        for method, args in [
            ("activate_control", {}),
            ("activate_tab", {"ref": "https://example.org"}),
            ("activate_control", {"ref": "a" * 36, "offset": 0}),
            ("read_section", {"offset": 99}),
            ("outline_page", {"offset": True}),
            ("find_controls", {"query": "é" * 257}),
            ("find_controls", {"offset": 12001}),
        ]:
            with self.subTest(method=method, args=args), self.assertRaises(ValueError):
                bridge.validate_arguments(method, args)

    def test_nonprivate_endpoint_is_refused_before_hello(self):
        fixture = self.fixture(lambda _: {"ok": True, "data": {}})
        os.chmod(fixture.directory.name, 0o755)
        connection = bridge.BrowserConnection(fixture.path, "Fixture")
        self.addCleanup(connection.close)
        with self.assertRaises(bridge.BridgeError):
            connection.call("get_space", {})
        self.assertEqual(fixture.messages, [])

    def test_malformed_browser_reply_drops_connection(self):
        fixture = self.fixture(lambda m: {"ok": True, "data": {}} if m["method"] == "hello" else b"[]\n")
        connection = bridge.BrowserConnection(fixture.path, "Fixture")
        self.addCleanup(connection.close)
        with self.assertRaisesRegex(bridge.BridgeError, "invalid reply"):
            connection.call("list_tabs", {})
        self.assertIsNone(connection.socket)
        fixture.thread.join(2)
        self.assertEqual(fixture.errors, [])

    def test_modern_probe_can_fall_back_to_explicit_legacy_initialize(self):
        messages = [request(0, "server/discover")] + setup_messages() + [request(2, "ping")]
        replies = self.run_adapter("/private/tmp/does-not-exist/bridge.sock", messages)
        self.assertEqual(replies[0]["error"]["code"], -32601)
        self.assertEqual(replies[1]["result"]["protocolVersion"], "2025-11-25")
        self.assertEqual(replies[2]["result"], {})

    def test_surrogate_request_id_does_not_terminate_stdio(self):
        ids = ["\ud800", "résumé 🌻", 7]
        replies = self.run_adapter(
            "/private/tmp/does-not-exist/bridge.sock",
            [request(ident, "ping") for ident in ids])
        self.assertEqual([reply["id"] for reply in replies], ids)
        self.assertTrue(all(reply["result"] == {} for reply in replies))

    def test_tool_call_before_initialization_reads_nothing(self):
        replies = self.run_adapter("/private/tmp/does-not-exist/bridge.sock", [request(1, "tools/call", {"name": "get_space"})])
        self.assertEqual(replies[0]["error"]["code"], -32000)


if __name__ == "__main__":
    unittest.main()

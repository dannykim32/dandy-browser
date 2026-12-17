"""Exercise the real stdio adapter and private Unix framing with fictional data."""
import json
import os
from pathlib import Path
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
        missing = subprocess.CompletedProcess([], 1, "", "No MCP server named personal_chromium")
        added = subprocess.CompletedProcess([], 0, "", "")
        with mock.patch.object(bridge.subprocess, "run", side_effect=[missing, added]) as cli:
            bridge.install_host(host, pair_dir, client_dir.parent, executable="/fixture/host")
        add = cli.call_args_list[-1].args[0]
        self.assertIn("personal_chromium", add)
        self.assertEqual(add[add.index("--") + 1:], [sys.executable, str(client_dir / "browser_mcp.py"), "--installed", host])
        return client_dir, pair_dir

    def publish(self, pair_dir, endpoint, lifetime=600):
        record = {"expires": time.time() + lifetime, "endpoint": str(endpoint), "token": "fixture-approval"}
        bridge.atomic_write(pair_dir / "connection.json", json.dumps(record).encode())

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
                self.assertEqual({d["name"] for d in discovery["tools"]}, set(bridge.PAGE_METHODS) | set(bridge.TASK_METHODS))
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
                run.assert_called_once()
                self.assertEqual((client / "binding").read_text(), str(pair))

    def test_finder_can_launch_a_host_and_its_sibling_dependency(self):
        home = Path(self.enterContext(tempfile.TemporaryDirectory()))
        bins = home / ".local/bin"
        bins.mkdir(parents=True)
        host = bins / "claude"
        host.write_text(
            "#!/bin/sh\n"
            "case \"$2\" in\n"
            "  get) echo 'No MCP server named personal_chromium' >&2; exit 1;;\n"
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
        home = Path(self.enterContext(tempfile.TemporaryDirectory()))
        host = home / "Applications/Codex.app/Contents/Resources/codex"
        host.parent.mkdir(parents=True)
        host.write_text("#!/bin/sh\nexit 0\n")
        host.chmod(0o755)
        missing = subprocess.CompletedProcess([], 1, "", "No MCP server named personal_chromium")
        added = subprocess.CompletedProcess([], 0, "", "")
        with mock.patch.object(bridge.shutil, "which", return_value=None), \
                mock.patch.object(Path, "home", return_value=home), \
                mock.patch.object(bridge.subprocess, "run", side_effect=[missing, added]) as run:
            bridge.install_host("codex", home / "profile", home / "connectors")
        self.assertEqual([call.args[0][0] for call in run.call_args_list], [str(host), str(host)])

    def test_disabled_codex_server_is_reported_without_rebinding(self):
        client, pair = self.install_fixture()
        record = {"enabled": False, "transport": {
            "type": "stdio", "command": sys.executable,
            "args": [str(client / "browser_mcp.py"), "--installed", "codex"],
        }}
        existing = subprocess.CompletedProcess([], 0, json.dumps(record), "")
        with mock.patch.object(bridge.subprocess, "run", return_value=existing) as run:
            with self.assertRaisesRegex(bridge.BridgeError, "Enable personal_chromium"):
                bridge.install_host("codex", pair.parent / "other", client.parent, executable="/fixture/host")
            run.assert_called_once()
        self.assertEqual((client / "binding").read_text(), str(pair))

    def test_discovery_marks_activation_and_does_not_connect(self):
        replies = self.run_adapter("/private/tmp/does-not-exist/bridge.sock", setup_messages() + [request(2, "tools/list")])
        self.assertEqual(replies[0]["result"]["protocolVersion"], "2025-11-25")
        tools = replies[1]["result"]["tools"]
        self.assertEqual({t["name"] for t in tools}, set(bridge.METHODS))
        self.assertEqual([t["name"] for t in tools if not t["annotations"]["readOnlyHint"]], ["activate_tab", "activate_control"])
        self.assertEqual(len(tools), 10)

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

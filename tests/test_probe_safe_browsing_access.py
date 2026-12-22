import io
import json
import unittest
from contextlib import redirect_stdout
from unittest import mock

from scripts import probe_safe_browsing_access as access


class FakeResponse:
    def __init__(self, status, body):
        self.status = status
        self.body = body

    def read(self, limit):
        return self.body[:limit]


class FakeConnection:
    def __init__(self, host, timeout, responses, requests):
        self.host = host
        self.responses = responses
        self.requests = requests

    def request(self, method, path, body=None, headers=None):
        self.requests.append((self.host, method, path, body, headers))

    def getresponse(self):
        return self.responses.pop(0)

    def close(self):
        pass


class SafeBrowsingAccessProbeTest(unittest.TestCase):
    def test_valid_list_key_and_denied_download_are_reported_without_key(self):
        secret = "test-secret-never-print"
        responses = [
            FakeResponse(200, b"{}"),
            FakeResponse(403, json.dumps({"error": {
                "status": "PERMISSION_DENIED",
                "details": [{"reason": "ACCESS_DENIED"}],
            }}).encode()),
        ]
        requests = []
        factory = lambda host, timeout: FakeConnection(host, timeout, responses, requests)
        result = access.probe(lambda: secret, factory)
        self.assertEqual(result["list_http"], 200)
        self.assertEqual(result["download_http"], 403)
        self.assertTrue(result["download_access_denied"])
        self.assertFalse(result["real_download_verdict_tested"])
        self.assertEqual([item[0] for item in requests], [access.LIST_HOST, access.DOWNLOAD_HOST])
        self.assertEqual(requests[1][3], b"")
        self.assertNotIn(secret, json.dumps(result))

    def test_provider_error_text_is_not_echoed(self):
        responses = [FakeResponse(200, b"{}"), FakeResponse(403, b'{"error":{"status":"private content"}}')]
        factory = lambda host, timeout: FakeConnection(host, timeout, responses, [])
        result = access.probe(lambda: "secret", factory)
        self.assertNotIn("private content", json.dumps(result))

    def test_main_suppresses_keychain_error_text(self):
        output = io.StringIO()
        with mock.patch.object(access, "probe", side_effect=RuntimeError("secret-key")), redirect_stdout(output):
            self.assertEqual(access.main(), 2)
        self.assertNotIn("secret-key", output.getvalue())

    def test_main_only_accepts_a_non_denied_response_with_a_working_list_key(self):
        with mock.patch.object(access, "probe", return_value={
            "list_http": 200, "download_http": 400, "download_access_denied": False
        }), redirect_stdout(io.StringIO()):
            self.assertEqual(access.main(), 0)
        with mock.patch.object(access, "probe", return_value={
            "list_http": 403, "download_http": 400, "download_access_denied": False
        }), redirect_stdout(io.StringIO()):
            self.assertEqual(access.main(), 2)


if __name__ == "__main__":
    unittest.main()

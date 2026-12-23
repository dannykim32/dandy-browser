"""Check local Safe Browsing key access without exporting the key or user data.

Run from the repository root with ``python3 -m scripts.probe_safe_browsing_access``.
The first request checks the documented v4 list API. The second sends an empty
body to Chromium's inherited download-verdict endpoint; it checks access only,
not whether a real download would receive a verdict. HTTP 403 is the known gap.
"""

import http.client
import json
from urllib.parse import quote

from scripts.launch_local_preview import load_key


LIST_HOST = "safebrowsing.googleapis.com"
DOWNLOAD_HOST = "sb-ssl.google.com"
ALLOWED_RPC_STATUSES = frozenset({"PERMISSION_DENIED", "UNAUTHENTICATED"})
ALLOWED_REASONS = frozenset({"ACCESS_DENIED", "API_KEY_INVALID", "API_KEY_SERVICE_BLOCKED"})


def _send(connection_factory, host, method, path, body=None, headers=None):
    connection = connection_factory(host, timeout=15)
    try:
        connection.request(method, path, body=body, headers=headers or {})
        response = connection.getresponse()
        return response.status, response.read(65536)
    finally:
        connection.close()


def probe(key_loader=load_key, connection_factory=http.client.HTTPSConnection):
    key = quote(key_loader(), safe="")
    list_status, _ = _send(
        connection_factory, LIST_HOST, "GET", "/v4/threatLists?key=" + key
    )
    download_status, body = _send(
        connection_factory,
        DOWNLOAD_HOST,
        "POST",
        "/safebrowsing/clientreport/download?key=" + key,
        body=b"",
        headers={"Content-Type": "application/octet-stream"},
    )
    result = {
        "list_http": list_status,
        "download_http": download_status,
        "download_access_denied": download_status == 403,
        "real_download_verdict_tested": False,
    }
    if download_status == 403:
        try:
            error = json.loads(body).get("error", {})
            rpc_status = error.get("status")
            details = error.get("details", [])
            reason = details[0].get("reason") if details else None
            if rpc_status in ALLOWED_RPC_STATUSES:
                result["rpc_status"] = rpc_status
            if reason in ALLOWED_REASONS:
                result["reason"] = reason
        except (ValueError, TypeError, AttributeError, IndexError):
            pass
    return result


def main():
    try:
        result = probe()
    except Exception as error:
        print(json.dumps({"probe": "failed", "type": type(error).__name__}))
        return 2
    print(json.dumps(result, sort_keys=True))
    if result["download_access_denied"]:
        return 1
    # An empty body can legitimately be rejected as malformed; neither a 400
    # nor a 200 proves that a real download verdict works.
    if result["list_http"] == 200 and result["download_http"] in (200, 400):
        return 0
    return 2


if __name__ == "__main__":
    raise SystemExit(main())

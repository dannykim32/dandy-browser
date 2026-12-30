# SPDX-License-Identifier: MPL-2.0
"""Run installed Codex and Claude Code CLIs with disposable homes. Python 3.11+."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import tomllib


def connector(app):
    return (app / "Contents/Resources/personal_model_bridge_mcp.py").resolve(strict=True)


def check(host, home, old, new):
    cli = shutil.which(host)
    if not cli:
        raise RuntimeError(f"Install {host} first")
    codex, claude = home / ".codex", home / ".claude"
    for directory in codex, claude:
        directory.mkdir(mode=0o700)
    env = dict(PATH=os.environ["PATH"], HOME=str(home), CFFIXED_USER_HOME=str(home),
               CODEX_HOME=str(codex), CLAUDE_CONFIG_DIR=str(claude), LANG="en_US.UTF-8",
               CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC="1")

    def run(*args, success=True):
        result = subprocess.run(args, env=env, cwd=home, capture_output=True,
                                text=True, timeout=45)
        if (result.returncode == 0) != success:
            raise AssertionError((host, result.returncode, result.stderr[:240]))
        return result.stdout + result.stderr

    def pair(script, target, refresh=False, success=True):
        mode = "--refresh-host" if refresh else "--install-host"
        return run(sys.executable, "-I", "-S", script, mode, host, "--pair-dir", target,
                   success=success)

    original = home / "original"
    other = home / "other"
    pair(old, original)
    if host == "codex":
        config = codex / "config.toml"
        with config.open("a") as stream:
            stream.write('\ndisabled_tools = ["open_page"]\n')
    else:
        config = claude / "settings.json"
        rules = {"permissions": {"deny": ["mcp__dandy__open_page"]}}
        config.write_text(json.dumps(rules))

    def verify(source, target):
        if host == "codex":
            servers = tomllib.loads(config.read_text())["mcp_servers"]
            seen = json.loads(run(cli, "mcp", "get", "dandy", "--json"))
            assert seen["disabled_tools"] == ["open_page"]
            adapter = Path(seen["transport"]["args"][0])
        else:
            assert "Connected" in run(cli, "mcp", "get", "dandy")
            assert json.loads(config.read_text()) == rules
            servers = json.loads((claude / ".claude.json").read_text())["mcpServers"]
            adapter = Path(servers["dandy"]["args"][0])
        assert list(servers) == ["dandy"]
        assert adapter.resolve().is_relative_to(home.resolve())
        assert adapter.read_bytes() == source.read_bytes()
        assert (adapter.parent / "binding").read_text() == str(target)

    verify(old, original)
    before = config.read_bytes()
    pair(new, other, refresh=True)
    verify(old, original)
    pair(new, original, refresh=True)
    verify(new, original)
    assert config.read_bytes() == before
    pair(new, other)
    verify(new, other)
    print(host, "PASS binding isolation, refresh, reconnect, one registration and tool restrictions")
    if host == "codex":
        with config.open("a") as stream:
            stream.write("enabled = false\n")
        disabled = config.read_bytes()
        assert "Enable dandy" in pair(new, original, success=False)
        assert config.read_bytes() == disabled
        verify(new, other)
        print("codex PASS disabled server stays disabled")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("previous", type=Path)
    parser.add_argument("candidate", type=Path)
    args = parser.parse_args()
    old, new = connector(args.previous), connector(args.candidate)
    assert old.read_bytes() != new.read_bytes(), "Use distinct adapter versions"
    for client in ("codex", "claude"):
        with tempfile.TemporaryDirectory(prefix="dandy-upgrade-") as tmp:
            check(client, Path(tmp), old, new)

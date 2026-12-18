#!/usr/bin/env python3
"""Host diagnostic CLI: valid JSON, structural distinction and input rejection."""
import json
import subprocess
import sys

exe = sys.argv[1]
p = subprocess.run([exe, "--gfm", "-"], input="# ação\n\n[link](https://example.test)\n- [x] OK\n".encode(),
                   check=True, capture_output=True)
d = json.loads(p.stdout)
assert d["nodes"][0]["kind"] == "document"
assert any(n["text"] == "ação" for n in d["nodes"])
assert any(n["kind"] == "link" and n["target"] == "https://example.test" for n in d["nodes"])
assert any(n["task"] == 2 for n in d["nodes"])
for i, node in enumerate(d["nodes"]):
    assert i == node["id"]
    if node["parent"] is not None:
        assert node["parent"] < i
p = subprocess.run([exe, "-"], input=b"\xff", capture_output=True)
assert p.returncode != 0 and b"invalid UTF-8" in p.stderr and not p.stdout
print("CLI JSON and malformed UTF-8 checks passed")

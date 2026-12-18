#!/usr/bin/env python3
"""Fetch hash-pinned spec corpora and optional host reference renderer outside git."""
import argparse
import hashlib
from pathlib import Path
import urllib.request

FILES = {
    # Specs: CC-BY-SA 4.0. Reference renderer: MD4C MIT license.
    "commonmark-0.31.2.txt": (
        "https://raw.githubusercontent.com/commonmark/commonmark-spec/0.31.2/spec.txt",
        "257c41ad946f7a1414a499aca402a1aa8fdac3678532266611348c1cf54f4b80"),
    "gfm-0.29.txt": (
        "https://raw.githubusercontent.com/github/cmark-gfm/0.29.0.gfm.13/test/spec.txt",
        "7d8e5814befec287ac116786d81ff14e0adc9b13295b4494649e995408fd871c"),
    "md4c-html.c": (
        "https://raw.githubusercontent.com/mity/md4c/7fc1815a5eeba2af7d6120a76202bf59f3b6e6e4/src/md4c-html.c",
        "bf6f4f856e7352526c08b22916d1a840054b027a28f2b2a89482f50bf23e55b0"),
    "md4c-html.h": (
        "https://raw.githubusercontent.com/mity/md4c/7fc1815a5eeba2af7d6120a76202bf59f3b6e6e4/src/md4c-html.h",
        "6a045ecec5d8cf17a771654a31af06641df195d7ea8486a140a121b6c6e0191f"),
    "gfm-extensions.txt": (
        "https://raw.githubusercontent.com/github/cmark-gfm/0.29.0.gfm.13/test/extensions.txt",
        "a2a45e98be9fca95f564f927265a0f63beea6cae5369d1cf4bde44caa51b2a3a"),
}

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dir", type=Path, default=Path("build/deps/specs"))
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    for name, (url, digest) in FILES.items():
        path = args.dir / name
        if path.is_file():
            data = path.read_bytes()
        elif args.check:
            parser.error(f"missing corpus {path}; use make conformance-deps")
        else:
            with urllib.request.urlopen(url, timeout=45) as response:
                data = response.read(1024 * 1024 + 1)
        if hashlib.sha256(data).hexdigest() != digest:
            parser.error(f"hash mismatch: {path}")
        if not path.exists():
            args.dir.mkdir(parents=True, exist_ok=True)
            with path.open("xb") as f:
                f.write(data)
    print("Verified three pinned corpora and two MD4C reference renderer files")

if __name__ == "__main__":
    main()

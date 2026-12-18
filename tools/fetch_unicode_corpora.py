#!/usr/bin/env python3
"""Fetch and verify the complementary Unicode 15.1 conformance corpora."""
import argparse
import hashlib
from pathlib import Path
import urllib.request

ROOT = "https://www.unicode.org/Public/15.1.0/ucd/"
FILES = {
    "BidiTest.txt": (
        "BidiTest.txt",
        "23413900dddcd2a246440f1f0cf27a3e1e62b3d0aebfa8f44ce241f5950fe956"),
    "LineBreakTest.txt": (
        "auxiliary/LineBreakTest.txt",
        "ae7af38ceb2d34e8382b43f08abce0835b1d44aba3b98a1d17ea8f5252284376"),
}
LIMIT = 10 * 1024 * 1024


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dir", type=Path, default=Path("build/deps/ucd-15.1"))
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true")
    mode.add_argument("--source-dir", type=Path,
                      help="read an offline UCD directory instead of downloading")
    args = parser.parse_args()
    for name, (relative, digest) in FILES.items():
        path = args.dir / name
        if path.is_file():
            with path.open("rb") as source:
                data = source.read(LIMIT + 1)
        elif args.check:
            parser.error(f"missing corpus {path}; use make unicode-corpus-deps")
        elif args.source_dir:
            with (args.source_dir / relative).open("rb") as source:
                data = source.read(LIMIT + 1)
        else:
            with urllib.request.urlopen(ROOT + relative, timeout=60) as source:
                data = source.read(LIMIT + 1)
        if len(data) > LIMIT or hashlib.sha256(data).hexdigest() != digest:
            parser.error(f"size or hash mismatch: {path}")
        if not path.exists():
            args.dir.mkdir(parents=True, exist_ok=True)
            with path.open("xb") as dest:
                dest.write(data)
    print("Verified Unicode 15.1 BidiTest and LineBreakTest")


if __name__ == "__main__":
    main()

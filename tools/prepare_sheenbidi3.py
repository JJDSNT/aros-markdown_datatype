#!/usr/bin/env python3
"""Reproduce the single upstream OOM fix on the pinned 3.0.0 file.

The dependency cache remains pristine. Only the generated build override
is modified. Backport of Tehreer/SheenBidi commit
67b6f9d1489fb9222a9f46bba12649d4e7e3bfef (#61).
"""
import argparse
import hashlib
from pathlib import Path

BEFORE = "c536dd9e8df486a9b91125baffaa39bbe395c6c952a64c8be0aa1f3b17386791"
AFTER = "6e8f0371e905d4def79b7a9957dc9bdf4ecdb37892ed98667691e8b11cf9756e"
OLD = b"        paragraph->fixedLevels = pointers[LEVELS];\n"
NEW = OLD + b"        paragraph->_algorithm = NULL;\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    source = args.source.read_bytes()
    if hashlib.sha256(source).hexdigest() != BEFORE or source.count(OLD) != 1:
        parser.error("unexpected source; refusing to apply backport")
    patched = source.replace(OLD, NEW)
    if hashlib.sha256(patched).hexdigest() != AFTER:
        parser.error("unexpected patched hash")
    if args.check:
        if not args.output.is_file() or args.output.read_bytes() != patched:
            parser.error("unexpected build override; remove it and rebuild")
    else:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_bytes(patched)
        print("Applied upstream SheenBidi #61 to isolated 3.0.0 build override")


if __name__ == "__main__":
    main()

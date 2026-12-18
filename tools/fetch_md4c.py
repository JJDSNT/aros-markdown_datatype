#!/usr/bin/env python3
"""Fetch and verify the exact MD4C dependency, outside git."""
import argparse
import hashlib
from pathlib import Path
import sys
import urllib.request

REVISION = "7fc1815a5eeba2af7d6120a76202bf59f3b6e6e4"
BASE = "https://raw.githubusercontent.com/mity/md4c/" + REVISION + "/"
FILES = {
    "src/md4c.c": "b9102e0ddfdfd494fdda903f79c554ffaab7e87b4eeb85b4c113057dee3e0728",
    "src/md4c.h": "d0c14762f1eac3cd9d1c08c3a287b61d93ee2382e5a22ee48f5a6f3ad2c2349d",
    "src/entity.c": "7ea50d695d9210958e01b12b3e4d1db78d783d03d95b040fd7d2d9cfe1f1d39c",
    "src/entity.h": "99a8952be6629e4114947cb61a901bf4f73b10d84d1ac5e17ad8299dfbad708e",
    "LICENSE.md": "e547c9a66c120b19f9838a1f7c2f51137f5c71ba27b70c3611b673f2cdb4e02e",
}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--dir", type=Path, default=Path("build/deps/md4c"))
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    for name, digest in FILES.items():
        target = args.dir / Path(name).name
        if target.is_file():
            data = target.read_bytes()
        elif args.check:
            p.error(f"missing pinned file {target}; use make deps")
        else:
            with urllib.request.urlopen(BASE + name, timeout=45) as response:
                data = response.read(1024 * 1024 + 1)
            if len(data) > 1024 * 1024:
                p.error(f"unexpected file size: {name}")
        if hashlib.sha256(data).hexdigest() != digest:
            p.error(f"hash mismatch: {target}; inspect/remove it before fetching again")
        if not target.exists():
            args.dir.mkdir(parents=True, exist_ok=True)
            with target.open("xb") as f:
                f.write(data)
    print(f"Verified MD4C {REVISION} ({len(FILES)} files)")


if __name__ == "__main__":
    main()

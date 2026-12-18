#!/usr/bin/env python3
"""Fetch and verify the exact libunibreak dependency, outside git."""
import argparse
import hashlib
from pathlib import Path
import sys
import urllib.request

REVISION = "304585d8e2d63187507368d612c3d5fff1486368"
BASE = "https://raw.githubusercontent.com/adah1972/libunibreak/" + REVISION + "/"
FILES = {
    "src/unibreakbase.c": "aa44089bcde4bf6cedb387af7bed3ba58d02d3a2c1202b306812a0be74bc0834",
    "src/unibreakdef.c": "7fc13aa5fe1614d70d86dd2de3f8ef767f9568cf8188fe2e70fc2848e00e5774",
    "src/linebreak.c": "871556f59cd8ea5463a7d8f49c0bc916bc28df0fe2ae7b7d1fed8864f814d447",
    "src/linebreakdata.c": "b215da37bd17e61e10f9442271d2a01bcf031d2a7b950d1d2aa1e7c379cbf185",
    "src/linebreakdef.c": "e600628eb3e074df7a6af0b0f10edd8b2b0819c902361cd363b94e0072100206",
    "src/eastasianwidthdef.c": "34d2ac4b0d476a965a155dc94972f612cd542ff56ab0d15eed7aff66fd13c022",
    "src/emojidef.c": "4baf8f003201d49cbf78d58c0938eb28e19121095314724e8dedbb610bae327f",
    "src/graphemebreak.c": "4ee14b31a103f9ae33ac88af274b7fd401c3a1b71085c753bf8b98da3fc6f015",
    "src/unibreakbase.h": "69f4729ed0fb341b058b2b45dabccb0760de6dbdf4e637357ce21e9eb20d6f2c",
    "src/unibreakdef.h": "c273521ef0ff914bd7ec9322fe1e99ff1aba0e4b0dff21b7ef1ad05bebbb6d76",
    "src/linebreak.h": "f4b78d8482778014dfb9e84eba8ee17299f45232715c1b04fe3876841820794a",
    "src/linebreakdef.h": "72e80d6720cec5b294d9f37b710babbcab7f827c7d64c94e2c68ab4f353a39d8",
    "src/eastasianwidthdef.h": "242d5f8718905b560d1d483587fff15ccc33bab17d022961848183c1d6ce827d",
    "src/graphemebreak.h": "13ba816b68992d4091b3fef4ec16ad897ea6a73650a0ddd2ab259b0d83adb2a8",
    "src/graphemebreakdef.h": "e55526ba3ab5bb695de01c8b67e34ccf593b0fc27da0e902644c4033d0382c9d",
    "src/emojidef.h": "d14675c270334b046288f647a060186066b4d6d1905a457459d58388879efabe",
    "src/indicconjunctbreakdef.h": "a0259a06431c3446ee48ab0c69afd1ede71643a28963169d5cde9ff782e75b97",
    "src/eastasianwidthdata.c": "bf101c5b1203fc5b4bcecd32a1060ef941d9cb517fba2b785509c8e2149f0b64",
    "src/emojidata.c": "5b9dcd51716871e1f5f8a65a8856f52b5140b1b626304f50e288c230cb7723e5",
    "src/graphemebreakdata.c": "25082e4fb949998cdf9cf66264a7889830df60be14b6c374f4cdc35f85158300",
    "src/indicconjunctbreakdata.c": "836353832e01836ccab45ca1fb6af04df35c3c9984bbf19f21696da042da7d2d",
    "src/GraphemeBreakTest.txt": "ed9c5e92fd0911ccbeeb63c97cb19c519ea272ff1112ce843abd991582dd848f",
    "LICENCE": "0c57e2ec42ece17791a75d2f9b2f8e0663181be008667a507f765b3ef22522db",
}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--dir", type=Path, default=Path("build/deps/unibreak"))
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    for name, digest in FILES.items():
        target = args.dir / Path(name).name
        if target.is_file():
            data = target.read_bytes()
        elif args.check:
            p.error(f"missing pinned file {target}; use make unicode-deps")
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
    print(f"Verified libunibreak {REVISION} ({len(FILES)} files)")


if __name__ == "__main__":
    main()

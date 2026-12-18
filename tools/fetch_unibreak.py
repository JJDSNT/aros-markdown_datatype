#!/usr/bin/env python3
"""Fetch and verify the exact libunibreak dependency, outside git."""
import argparse
import hashlib
from pathlib import Path
import sys
import urllib.request

REVISIONS = {"6.1": "304585d8e2d63187507368d612c3d5fff1486368",
             "8.0.1": "ff24f284a567a006c183b3507b6c650d6ec68b94"}
FILES_6 = {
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


FILES_8 = {
    "src/unibreakbase.c": "aa44089bcde4bf6cedb387af7bed3ba58d02d3a2c1202b306812a0be74bc0834",
    "src/unibreakdef.c": "9d0f2a973ee07e748091ec18e09131ab7109899ae15b17fa769c93794a7fd58e",
    "src/linebreak.c": "30c4cc858d9feb354f62de44b29ac89c397bdfc7dddb25bb46f0f558f286862a",
    "src/linebreakdata.c": "d2a1008ad93a15c15389e5cdd3c2d21b5e03820ed9daeee5a5a902ef56649719",
    "src/linebreakdef.c": "105b926c59ed3b1a87e2c7a19ba68adaec69032b501d0c61d9a7043f534bd62b",
    "src/eastasianwidthdef.c": "f609d5915e4cf7572765e66aaa8bda6d315cc8ec89e01085c92683a2b1edd42d",
    "src/emojidef.c": "4baf8f003201d49cbf78d58c0938eb28e19121095314724e8dedbb610bae327f",
    "src/graphemebreak.c": "dc1101bb96af875571ab05f91e94d1772f741c65ac02df553f257fdfb0e74804",
    "src/unibreakbase.h": "3880a7c664fe6eec033950935ec99c297d9c44fe154fbd6972b4d8a55fd20976",
    "src/unibreakdef.h": "2cffd22ab7ed6a69f819905e30b2214891518c2b601d566e75186a0047095b40",
    "src/linebreak.h": "394d9879d87d6a9930a42a9256c0b732417bbac30d051138b1a0da7c18347538",
    "src/linebreakdef.h": "5b5c1470331752a11b340eea2c0f48b7f04bd908c20864d475f05aec498a9906",
    "src/eastasianwidthdef.h": "181068f45ca8a6ada6acf3567caee7d86ce12a30c077949b1e7dc3738b4d2707",
    "src/graphemebreak.h": "1709206d2834b738adea536d09c89860f94fb9c448fcc02492a1adcd07c13421",
    "src/graphemebreakdef.h": "315874919d7d9bf3729871c0be1b5550d7ff18cc12d3b5d0c1fb626e8c4be246",
    "src/emojidef.h": "d14675c270334b046288f647a060186066b4d6d1905a457459d58388879efabe",
    "src/indicconjunctbreakdef.h": "a0259a06431c3446ee48ab0c69afd1ede71643a28963169d5cde9ff782e75b97",
    "src/eastasianwidthdata.c": "cfdc4c2abb651092cfa92fa8004a8dc7ae1e82841912720cb2b627b02534fab7",
    "src/emojidata.c": "b33ed203eb6bacfc7c9598a726a41c64ab67032b767bc676aecc430a207faeb6",
    "src/graphemebreakdata.c": "fbab281189b6a8a50d96c3361f2b9f22a37c92624ca6f4060edff7d169a20979",
    "src/indicconjunctbreakdata.c": "c69d1b5119fe53323e36913534378ea2ef91e0aa7839719cb5cf1c18e4c5250d",
    "src/GraphemeBreakTest.txt": "e2d134d2c52919bace503ebb6a551c1855fe1a1faec18478c78fff254a1793ec",
    "src/LineBreakTest.txt": "e69884e0dde6a8724873f885d68c52dc14518abf9ae4ca9e2283b8773db3b752",
    "LICENCE": "0c57e2ec42ece17791a75d2f9b2f8e0663181be008667a507f765b3ef22522db",
    "src/linebreakauxdata.c": "09b9327653433d22cc1c3ff4cbdd176abe577286365275cc70617a79adea29db",
}

FILES = {"6.1": FILES_6, "8.0.1": FILES_8}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--version", choices=REVISIONS, default="8.0.1")
    p.add_argument("--dir", type=Path)
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    if args.dir is None:
        args.dir = Path("build/deps/unibreak" if args.version == "6.1"
                        else "build/deps/unibreak-" + args.version)
    revision = REVISIONS[args.version]
    base = "https://raw.githubusercontent.com/adah1972/libunibreak/" + revision + "/"
    files = FILES[args.version]
    for name, digest in files.items():
        limit = 4 * 1024 * 1024 if name == "src/LineBreakTest.txt" else 1024 * 1024
        target = args.dir / Path(name).name
        if target.is_file():
            with target.open("rb") as source:
                data = source.read(limit + 1)
        elif args.check:
            p.error(f"missing pinned file {target}; use make unicode-deps")
        else:
            with urllib.request.urlopen(base + name, timeout=60) as response:
                data = response.read(limit + 1)
        if len(data) > limit:
            p.error(f"unexpected file size: {name}")
        if hashlib.sha256(data).hexdigest() != digest:
            p.error(f"hash mismatch: {target}; inspect/remove it before fetching again")
        if not target.exists():
            args.dir.mkdir(parents=True, exist_ok=True)
            with target.open("xb") as f:
                f.write(data)
    print(f"Verified libunibreak {args.version} {revision} ({len(files)} files)")


if __name__ == "__main__":
    main()

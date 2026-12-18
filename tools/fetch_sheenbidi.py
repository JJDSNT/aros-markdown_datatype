#!/usr/bin/env python3
"""Fetch and verify the exact SheenBidi dependency, outside git."""
import argparse
import hashlib
from pathlib import Path
import sys
import urllib.request

REVISION = "e667eb3a63ee704194f8d94834d8e12b18db5b21"
BASE = "https://raw.githubusercontent.com/Tehreer/SheenBidi/" + REVISION + "/"
FILES = {
    "Headers/SBAlgorithm.h": "cc28b32046a14e1b89394f8464bc9f79ed827593f530ab4cb53148bac1aa641b",
    "Headers/SBBase.h": "3db0426c9232069b67bd0bf1d1876df16f99a200f390f0a86b57a15c62fe3e40",
    "Headers/SBBidiType.h": "304cbbeb2f9558f076ae64aabc7297c261c3b2f676d95350e408582d6423df97",
    "Headers/SBCodepoint.h": "5f62e02edee4e4036a94df61e2bb488a6a870dc71c3b8dfbf87e58a2d8638c46",
    "Headers/SBCodepointSequence.h": "11fc1e65a4b3a00c7dcfe5401aff961be627e3e554a0b9c8979a7e41b207cd87",
    "Headers/SBConfig.h": "e63aab2c96f4a1e44817472ca04658c03fd66cd2bef4c765da24de07adf72f18",
    "Headers/SBGeneralCategory.h": "45d648c3f138056b1153472851493c880c9ef3b403abe3d4ace388afc84b71a7",
    "Headers/SBLine.h": "940d3d75d2027976e05b327cb263fac2e0f4d8b39dbca077feed7ccbc2808aa9",
    "Headers/SBMirrorLocator.h": "5f9b2b6670d25215122362592af29e60f67a6348edb00855fd5df0d919b8bdf0",
    "Headers/SBParagraph.h": "f908525c76519b297e17e2d9533f582e88cf61237dec4fc94a1c1f31eae8adf9",
    "Headers/SBRun.h": "7329a06d6424843c1138db618e831bca24a52a2d4a59eb9a4ecb128c22fd75f2",
    "Headers/SBScript.h": "3b8df312d4556b64ade045105f7e3dfceb6588ab12c73656aec91cd544ea6e9e",
    "Headers/SBScriptLocator.h": "de952ec56c68a9225da261853a6307ca377c9bc7edbb2291b30d2dbd91110295",
    "Headers/SheenBidi.h": "4f9d36799db3c9e42c72714a6c6eabce52a2b1089c3a65ca49b6db74e94f1f4d",
    "LICENSE": "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30",
    "README.md": "434a27408c1ebee06a10b6f04627ac52191bc7abb5a152f6aab9b44974019bb7",
    "Source/BidiChain.c": "3f0cdab1808116c2c765ab4ff5a1ccae38757d5df0439cc01e88460930334342",
    "Source/BidiChain.h": "5099d7d67049540941fbcc6b8da16cb8907db477145c1a8bc575f40a36f283f1",
    "Source/BidiTypeLookup.c": "4ab9d021ea843c534d6f67ce75a4d7417d4fe3af8ee40bbcd1a0513c99d89e97",
    "Source/BidiTypeLookup.h": "70fcaaeff739d48d19db3d9ede3e3fd1192ef3a2e0db7ed9798dda18bc043745",
    "Source/BracketQueue.c": "ccfbb67908c07fe81a6c46d12cf3f2a9a8518c08a72b3c94a25fb8de5cea862e",
    "Source/BracketQueue.h": "9681b4fb2ff5751e4152cbc794ce1ca7d4c2c9710d4bd0526fdb6c8db66eb2a2",
    "Source/BracketType.h": "b032c4edfde2d50b07b26ddbff5c066dfb2311505cff590d2060138dca9e4ee6",
    "Source/GeneralCategoryLookup.c": "4f013c052a242b70ec558f1d57f5bb1300b0609ec9d38775c9769231293a841b",
    "Source/GeneralCategoryLookup.h": "1cb9498839943e53ab72d6d3d6ae8738acccd9ae76a8b2909477f978223ba167",
    "Source/IsolatingRun.c": "39de92280aed0973438def464b778288b4a10b14341b0be30819de12f75d9b4f",
    "Source/IsolatingRun.h": "13438f35583ab006f37f27710431a9b309fd7e82ecc14d70deca64921b94d18a",
    "Source/LevelRun.c": "69a4499b9fdd134149e2b9569cf17abceeb6c87c7990cb3c33935f052f7b63cd",
    "Source/LevelRun.h": "44fa5db8f2afb9a5749140903d61d03e7ed028bfcf4c36ec250849694cbf22a8",
    "Source/PairingLookup.c": "29b91248f8bed8817cca0a0515c64d3e4b1649a4d3fd954a989705e72d61b0f5",
    "Source/PairingLookup.h": "0bab7d2c9d0379557265d8becafb7b194ce5a6b3d3070c822e91e7be4ada7983",
    "Source/RunExtrema.h": "0830de21ae916107663748a53368dd8c9b30dabf3dfc8aea6d2af1e8f5ec3a2b",
    "Source/RunKind.h": "ab5b8950a6f0981225b8fe00722f62a46b89b7b0bcef48a7680ab3ecfcff954c",
    "Source/RunQueue.c": "1283c7630d03014ea7b12d861635c8d6b8ce9f2b2117a5f0dff2e6d89de4ce97",
    "Source/RunQueue.h": "f5170ed6d923010b20ca838c27e04bac44048aaa83e4cd79b79d76ece141f15b",
    "Source/SBAlgorithm.c": "78bfecaeefabc57b59ec58844b4c1c70f1a0d51cda40beda1b14cad6e3ac00d7",
    "Source/SBAlgorithm.h": "70530f428a9052c01f6532f05b2b8a6ab6dd1380c4c1e24dabe0c145751e3f9b",
    "Source/SBAssert.h": "c46f509445555b650c36473ab5308c0b3441962347ba356ae08dbe8d3c6a0c28",
    "Source/SBBase.c": "1355b1a70340a3e188d34c71ce5d612812eaa89d88e56231384eb3f913ae0873",
    "Source/SBBase.h": "23deb9d9ff01a165fab84471fc81715887ddcce3db56a9cb79e14d10f6fb8d33",
    "Source/SBCodepointSequence.c": "9165ed85080e8d444c524acdfe76f8819e287186cbd20e893e07bb4f52e5f854",
    "Source/SBCodepointSequence.h": "80cee7de49d09e714dd83174dec70dd84075deeeeb79ca4bf16737b5ad34d9cd",
    "Source/SBLine.c": "3a48035f3e660093eadf575c3593631fa26262cab2478e62761de3d48a84f187",
    "Source/SBLine.h": "6aa2f515ece2d3ebe833d50ece67255afd7abc1e544740ac12bd788f9348e46d",
    "Source/SBLog.c": "56d02ead3d364870991ffe94ffbe2a3178b2c5a7f27c21eece6cc2f5b4375bf7",
    "Source/SBLog.h": "b51ac4ec9e6ae4023fc948556888a603f481ec1254a534c88c99e29016aa35d4",
    "Source/SBMirrorLocator.c": "1a11760a7990481fe5ce76d506afc6e3191e370de7f847a53217fa1d857c1a10",
    "Source/SBMirrorLocator.h": "65ca83cfb985dc551fcffc771fac14fe15e820a24b26776dd6db99d9b5d02efb",
    "Source/SBParagraph.c": "375e8642f0e23e529ae2e23cbc1a32489e82f512accbfc4568e72adf043a3e1c",
    "Source/SBParagraph.h": "acb6f0dcc99b4343665b03997b639b67d261e372ccacf27d6b4d57c7af0fde73",
    "Source/SBScriptLocator.c": "5db15d6f8f9798bc278f6a01eee531faa5b75199ee02e27640d2188d011f15f7",
    "Source/SBScriptLocator.h": "077dcecdb9ff16ff61460bc17987f37a35fa7e3f316a74b770113564463bf1eb",
    "Source/ScriptLookup.c": "5814e2a93ea768e35c9db9bedf0598d6f639234694cc6b7f83165c9e3262cd5b",
    "Source/ScriptLookup.h": "d4d9160119d9ec5c4126515df3e2e8ad50f0d38995eedcd9c6c5ad7b807e8366",
    "Source/ScriptStack.c": "da12d38f335ce1c520393e878fa2cdfd9edec6ac8d56e80a21d7d7f63eddf73c",
    "Source/ScriptStack.h": "cbfc21b11f0c81bdca862c7298883a8cb8871b2f0d3d3176da6faea25ad12fa3",
    "Source/SheenBidi.c": "4f645bb31889fd148cffd436a32dd76714fee71492d0cefb5fb72e4d6d579146",
    "Source/StatusStack.c": "faa458e33f3e891e458666294e421a79c988c9f5b0e7b0752d03a732cb3cb141",
    "Source/StatusStack.h": "372f24d4453a2daa98eb21f3b65afc6eba4ede486422ca72e017e7763882a7ef",
    "Tools/Unicode/BidiCharacterTest.txt": "18507f7ec57ec8155b7771dbc88f3e3201ad08eba4dba70e4e095ef628020fa8",
    "meson.build": "79d0a12bf85bf953b561ce9a17aa1301dd274e969a56ff617ec26e5c7590a00e"
}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--dir", type=Path, default=Path("build/deps/sheenbidi"))
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    for name, digest in FILES.items():
        target = args.dir / name
        if target.is_file():
            data = target.read_bytes()
        elif args.check:
            p.error(f"missing pinned file {target}; use make bidi-deps")
        else:
            with urllib.request.urlopen(BASE + name, timeout=45) as response:
                data = response.read(8 * 1024 * 1024 + 1)
            if len(data) > 8 * 1024 * 1024:
                p.error(f"unexpected file size: {name}")
        if hashlib.sha256(data).hexdigest() != digest:
            p.error(f"hash mismatch: {target}; inspect/remove it before fetching again")
        if not target.exists():
            target.parent.mkdir(parents=True, exist_ok=True)
            with target.open("xb") as f:
                f.write(data)
    print(f"Verified SheenBidi {REVISION} ({len(FILES)} files)")


if __name__ == "__main__":
    main()

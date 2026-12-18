#!/usr/bin/env python3
"""Fetch and verify the exact SheenBidi dependency, outside git."""
import argparse
import hashlib
from pathlib import Path
import sys
import urllib.request

REVISIONS = {"2.7": "e667eb3a63ee704194f8d94834d8e12b18db5b21",
             "3.0.0": "cfe430e7375a7845b679adae9d51dac6deaa8858"}
FILES_2 = {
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
    "Tools/Unicode/DerivedBidiClass.txt": "b57884c59a3a5348d86faed39965bbddb4e4493d3c16c1ec378ec26bfb5821be",
    "meson.build": "79d0a12bf85bf953b561ce9a17aa1301dd274e969a56ff617ec26e5c7590a00e"
}


FILES_3 = {
    "CMakeLists.txt": "daee9fbe879640371853991ef019e36b8f26084354b51e57afa0914bb47ae43b",
    "Headers/SheenBidi/SBAlgorithm.h": "4a20df385c4274ea7f9c065e6a509615c784554a28b1d6cb765ff4859ef920ed",
    "Headers/SheenBidi/SBAllocator.h": "babf97cce84bfe5305e53802311c57f58a6f48b957b1f61dbde69e898d1af941",
    "Headers/SheenBidi/SBAttributeInfo.h": "b62635e3365c41ce6393f4c09c86f69dc230dc945a846a50ad4a1e00deab8fc8",
    "Headers/SheenBidi/SBAttributeList.h": "325aefc4fd318ebe183dd3527f07cf095f7c5d9bf2fe27cdbd6360c4bf784d97",
    "Headers/SheenBidi/SBAttributeRegistry.h": "0b314620c9cacde7ece0b18ea7ac2349e4e5ae7e5957bc0b44f094aa2493afb1",
    "Headers/SheenBidi/SBBase.h": "377ead469704564097a54c65fd74f7c50ec678ed9d30fd187e344f576e024be4",
    "Headers/SheenBidi/SBBidiType.h": "f5686674559043dbca3f71d80692a18dca819778f6fa07ff3224df29b0a153e5",
    "Headers/SheenBidi/SBCodepoint.h": "0510b35d7ddbcc206ddfce5fd5b2a14a077acbdd2ea9687cab25e983ec6cf084",
    "Headers/SheenBidi/SBCodepointSequence.h": "d9cd1b843609b83861b8cb72d09f947a654a8590d292ae900421d6c38d288ca0",
    "Headers/SheenBidi/SBConfig.h": "4879a705a9f1c35f46d6389e00f332f228c6371948dd670cfd333c7938acc087",
    "Headers/SheenBidi/SBGeneralCategory.h": "f7b88fb7b2d983d0b932b022d9649c8ae237322c47f2e38267269c5aab97aec3",
    "Headers/SheenBidi/SBLine.h": "b1bb40f0ccd36f33ae4dbefe53e93600b96812d523fc50054b6574df1e3c7250",
    "Headers/SheenBidi/SBMirrorLocator.h": "a86ff4c1f87142c929b82a15a0fd1143042c2c19146dbfaeac2bfcf7de2d68ba",
    "Headers/SheenBidi/SBParagraph.h": "1e1470c1f0b73a39765af02df564ad12b2541c4d0d50328ac7880d97c96a93a3",
    "Headers/SheenBidi/SBRun.h": "4307649a69345fff3eca219ed60e3806128273c58d424b2ec8a524e7e6d9f7f4",
    "Headers/SheenBidi/SBScript.h": "e9ef9bf62715ac0057fe7978f048d8195b40926640ffd78d271c50606c2b14ac",
    "Headers/SheenBidi/SBScriptLocator.h": "1f239a2dd29411355200eee502604295a82e73cb6a6915c6ff1c318ef7c32f51",
    "Headers/SheenBidi/SBText.h": "d0b0ee58ff028268cafabcafc67c49ecdcc3a17c9cd536a2fb0d3fdf5645e071",
    "Headers/SheenBidi/SBTextConfig.h": "b5e3749a305a0502c94bfa2e54142434ff50e8ee1c1874fd3e6b3521e7cf2bfe",
    "Headers/SheenBidi/SBTextIterators.h": "3fcc96283e34f030de4acd953ec4eb455b98db895f2179fdef827c224b22353d",
    "Headers/SheenBidi/SBTextType.h": "48ee6ff92709aaaaab798db886936882b374c07642c5fe6486df3a40067e3107",
    "Headers/SheenBidi/SBVersion.h": "53631523a4d47ecdee97f5309df6024fcf943e7ef4312cc9ea30df37cce8b489",
    "Headers/SheenBidi/SheenBidi.h": "44a644a72edf2300838d32c3e32aa14a7cb66b584fb9da643b8311aa21991cbe",
    "LICENSE": "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30",
    "README.md": "34376a693954902b6b587d29d008d07e8ac29e4e553e8319d2f1d5ab7e3ae1c8",
    "Source/API/SBAlgorithm.c": "1c92ab90d2e4ab56be4ddaea65b7ff731e49b1d533f8f9955e2b77355b9833e6",
    "Source/API/SBAlgorithm.h": "9655de8ccb0ddaef4867e62f7827e7c4c1ce33b072d5dc6ad484d96aef00a8df",
    "Source/API/SBAllocator.c": "d4631e0f2edff1e06f3b54b356e008e52098991148b95874c97b7d61c616709f",
    "Source/API/SBAllocator.h": "3fb56f067246b9e30b6b4d9b3cdf6e4f6986d1f49e3be8a17f3249e28bff8d4e",
    "Source/API/SBAssert.h": "c46f509445555b650c36473ab5308c0b3441962347ba356ae08dbe8d3c6a0c28",
    "Source/API/SBAttributeInfo.h": "1326d9499760020a9ac3629b10259ff52c39acc5870c90e0719fd2acfbb7d8c3",
    "Source/API/SBAttributeList.c": "3b5f72d3917f3b625de09ee1253542d32124dc548d5605feecaa096109a05816",
    "Source/API/SBAttributeList.h": "023cbe58292db3f4c54681bf81e7ea31e38b902a1e6cbc6e255347a40e4a30c7",
    "Source/API/SBAttributeRegistry.c": "a95b9d9e664e217458ba7a5e9c955717c725cf97c4dc148f0ca6221f12df5e3b",
    "Source/API/SBAttributeRegistry.h": "77c354b7e71b92b5c2f200b86d792ef694e939fc18e4872b60f5f34aa3d48593",
    "Source/API/SBBase.c": "ba5431141e3e945870130819a1a97e69f6b82d0bb9639140fcbe67bce4df96be",
    "Source/API/SBBase.h": "ee08120ecb6bda5cdca1436aff811b982c7cab73d79d0b921ce9679c09b33d0b",
    "Source/API/SBCodepoint.c": "d2dd1b551c9a99b9f2478a5207046ef343e5cdd91984e7efffeb5afca18d4000",
    "Source/API/SBCodepoint.h": "224ab384da012cbedeb9aa8e1a055962631c0b6af7d6cf5e44da36bd02676d90",
    "Source/API/SBCodepointSequence.c": "ac0b309d2ca25581358f4293b3056349b5a49eea81258cbeeabcb36397d173cd",
    "Source/API/SBCodepointSequence.h": "89180e3dfa96e7f6449b9f9e6737a156372bff4ae16df1554a79e2181be0b8eb",
    "Source/API/SBLine.c": "20427edc4c1809956590eb10898d916d12bd88685722fa61ff46847bee42bea9",
    "Source/API/SBLine.h": "9c4135414cb22f290dfd06e1c68ed64e3fa297a61d554487888a6350b02a9a95",
    "Source/API/SBLog.c": "e5f4ba49b04e7c98c0cacd2549af0ce8599bf1be6282dfd2c87b046cbf196a16",
    "Source/API/SBLog.h": "db0ab146971e4c722478264d4c79947dfdb1a56afd0037780078f347ba885250",
    "Source/API/SBMirrorLocator.c": "0ae902ccc1fc40b290a6e256c60de41fe8f726d5107b1a857c6a661067d2b403",
    "Source/API/SBMirrorLocator.h": "7cbcc24728d8c5a47f1e1a37ae1b3300b4bd26e5c3624b3a0d565fb4e6160d7c",
    "Source/API/SBParagraph.c": "c536dd9e8df486a9b91125baffaa39bbe395c6c952a64c8be0aa1f3b17386791",
    "Source/API/SBParagraph.h": "f53af4c4cdcf0e305a02f7e39f8e61d236b852c93118f8d5e040f732ca3d63c0",
    "Source/API/SBScriptLocator.c": "464304369575312d9991abc44f4a312e343f452b56e1f204a310b797b1855088",
    "Source/API/SBScriptLocator.h": "6bf89e95d9df604b1768c1ddcdee2184ed831b6ab955fbd95ff559c2256cc4c3",
    "Source/API/SBText.c": "b1b63a787bc616b2bb5d593d338317c988444ddbeb8d2007943bd0d5a6bd8e22",
    "Source/API/SBText.h": "d52cc3266cbc5c068d13567dde2aca9d7585e2859032075217957e43a237b7c6",
    "Source/API/SBTextConfig.c": "8ebc3c2debe765e7ace33115ef5517df76c1f6f1f83124ba237e66ecd0aa1f47",
    "Source/API/SBTextConfig.h": "4cdef53fc7c8658fb49cdddc1e965211f44cea06d0b42fd0fbd893c29ff26157",
    "Source/API/SBTextIterators.c": "8bd6e4f5d9ea38cd1c9a4dda07e71781a89053a09f2e1b6b453eb122c6dbcf2b",
    "Source/API/SBTextIterators.h": "0a2d7b6a01e84552e3dc726b03bdc9a558d942996f82ba22d7edf67fb236c65f",
    "Source/Core/AtomicFlag.h": "ae81ea8c856476be88424c50b8d8881b3d3a54f42041a060b303591eceacb2e3",
    "Source/Core/AtomicPointer.h": "added9bf90b0567dc6223540cf43dfde61dc7cfd74a1dfe7680d56e28c7b76ad",
    "Source/Core/AtomicUInt.h": "d28d4de3b6e6f0787bca036633b2fca2155e9045b8ce8c89ea44102342935c4c",
    "Source/Core/List.c": "559c1cb2711199b3b4559277fe0fef01fd06a889710b56eacee6c8447970d950",
    "Source/Core/List.h": "e0b1e54154503ae866356b207d36570eb6ea9033c01a344d57f2ee4ab9e5ae64",
    "Source/Core/Memory.c": "d2666c9609998fe81247c68c428ef5b6156b2b49e8b5ee060961c8f41bfbc7c7",
    "Source/Core/Memory.h": "7b0414e6598b2ea1fe919c9aeeb26c38aa6dbbc5c79b11ec996b0c2e89cebbd3",
    "Source/Core/Object.c": "702fdf5e5674f77d49f60c6231d22b60ee58b250d40763e6dd86881baa02e791",
    "Source/Core/Object.h": "76e596844990e7844b0fa6d18da8684a55435e997f569ca71c5d2772cc7d2998",
    "Source/Core/Once.c": "fe1c688de7efe43e21d6d513f8ddd73f86fccbc020adbd5abf5919947babeb28",
    "Source/Core/Once.h": "80d3a072a9da0a7bb1fc9824a8f1b4d781e067293da634d427f28e70379d547f",
    "Source/Core/ThreadFence.h": "15fd9628e8449fc310d304a39befab6773022c256fa3bf2ff570e896cf13c260",
    "Source/Core/ThreadLocalStorage.h": "081add559c4177ae477f44de5b0e1c9bf04f674e4f2843cce6af76706000fb67",
    "Source/Data/BidiTypeLookup.c": "866bfe9a0f444dd7989b2120864ed9e59a108091f018c430a484e84f2275bdc3",
    "Source/Data/BidiTypeLookup.h": "071ac7b0e76e06fec89df65642270a6c6d228cadc61493351083ff0bd8941549",
    "Source/Data/GeneralCategoryLookup.c": "cd289a1dc6dc2fca255f491c47100abe49e83f66c34803f49b27e8bc9c5153f1",
    "Source/Data/GeneralCategoryLookup.h": "5e855420850acb3b4bcb14a64021449177eff2ef51cd5644946398f435d8857b",
    "Source/Data/PairingLookup.c": "29b91248f8bed8817cca0a0515c64d3e4b1649a4d3fd954a989705e72d61b0f5",
    "Source/Data/PairingLookup.h": "0d6f8c1fa0c0d58a11e484a9567e53bd28e057d5a96737246caa4793ee1c6436",
    "Source/Data/ScriptLookup.c": "9674c0798885f3ea74c0a653c366aada1e5e2c8713080df5d7d555013a4e81b8",
    "Source/Data/ScriptLookup.h": "aa61b01f3c92d8dacddefe947fe7e72bf90a0469527348b05a67de066bb3721b",
    "Source/Script/ScriptStack.c": "ae93226940cde07c56c41d407bfc4a8c52ef5b38c8b0fea8dfa79818cca776d4",
    "Source/Script/ScriptStack.h": "71fc72fcd3629176c71e1441dea7c6d47820a6e3e7a5998aa804d7d87f8f4176",
    "Source/SheenBidi.c": "14f1708e5afda180ee89f263d2833ecebc8c92be33ee79a62eb860d950419ae2",
    "Source/Text/AttributeDictionary.c": "9413886a9fa23dd5a5929e2609a45ced2ca8e7149591f917ef5c7631136bac32",
    "Source/Text/AttributeDictionary.h": "697f4808fa02f54fcbe732dbec8f805eea4dfcb6e2a13ce17eb99331dc94363e",
    "Source/Text/AttributeManager.c": "da8fd1d776649e773a88bef3d55e781680858061079fd2cc65807c4ac3b24dc9",
    "Source/Text/AttributeManager.h": "ac08475cbefcd967f222f85896ad5b6081ba5f323f6649341f6a54f2b161506e",
    "Source/UBA/BidiChain.c": "a2fbe39f618841813a2269c1f0ee6ce7bbb9bd39d218b9fd90fa005640654913",
    "Source/UBA/BidiChain.h": "44f9ab34cdb6d59eb1888bed4f8f50e7ba6387de0d14733767b13db87c79f4a5",
    "Source/UBA/BracketQueue.c": "7de2f72d33d57c12630f06652cbc12f2955cd66aac0375beee2abd2f578f1f24",
    "Source/UBA/BracketQueue.h": "ec65cc30bd1766fe05998a1486797925d2c393cfd319d0916742d6659bbd2254",
    "Source/UBA/BracketType.h": "490af81068cadd03102af545ceedaac627e77e01dce7a3b1c51dd0e0b335f666",
    "Source/UBA/IsolatingRun.c": "1225ff3474433f43d38962ca7f4b6a6b3e79d8294a875bef5735aa830f19bf25",
    "Source/UBA/IsolatingRun.h": "5b258701b3f104db59951159fb9adbb2a432f618d000fdfe7fb3002d1ab5e713",
    "Source/UBA/LevelRun.c": "50c51699da7aea5cf79c5530230844e5e74661fbce277ea19bf6a299fceb7062",
    "Source/UBA/LevelRun.h": "afba5a6c63884f9f426b78a9bcc02f244fe50b7ba945a064d77d662c7baa3e35",
    "Source/UBA/RunExtrema.h": "23da5d0492e46e5c993db4051f72a022cd47e5f10bf99be5d249a272aa889722",
    "Source/UBA/RunKind.h": "b68f3b8a9533b644b9ab3e8def4efa946d29410926b712f941320c812dd6d95b",
    "Source/UBA/RunQueue.c": "c48b7f65c6027f30b295978c6cfb4558a01b2f5bd8d71880d508574fd9309860",
    "Source/UBA/RunQueue.h": "0066113585362ba76efa96e6844ebcacae5caf4198c4166813e68d9c8cf352a8",
    "Source/UBA/StatusStack.c": "e5cc2a6310e0b504f518568b48e95ef2616026bd17ec035f7c774de99cd7f325",
    "Source/UBA/StatusStack.h": "348774283d029f4afa64b95ba9fe04240d754587b483a8bcc345e1d6e78c6261",
    "Tools/Unicode/BidiCharacterTest.txt": "a3e6e905ab5afbe318a96df5401d0372a04cd73ef139ab5e3cf0ae241c255488",
    "Tools/Unicode/BidiTest.txt": "888bdfc8090652272d1f859cdb00ae659e2dc6c26740be61ef1d03998a687620",
    "Tools/Unicode/DerivedBidiClass.txt": "4867b4b7f0731ed1bfcd34cc6251211ff1542541fce0734b6fbda139ee80b3a4",
}

FILES = {"2.7": FILES_2, "3.0.0": FILES_3}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--version", choices=REVISIONS, default="3.0.0")
    p.add_argument("--dir", type=Path)
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    if args.dir is None:
        args.dir = Path("build/deps/sheenbidi" if args.version == "2.7"
                        else "build/deps/sheenbidi-" + args.version)
    revision = REVISIONS[args.version]
    base = "https://raw.githubusercontent.com/Tehreer/SheenBidi/" + revision + "/"
    files = FILES[args.version]
    for name, digest in files.items():
        target = args.dir / name
        if target.is_file():
            with target.open("rb") as source:
                data = source.read(8 * 1024 * 1024 + 1)
        elif args.check:
            p.error(f"missing pinned file {target}; use make bidi-deps")
        else:
            with urllib.request.urlopen(base + name, timeout=60) as response:
                data = response.read(8 * 1024 * 1024 + 1)
        if len(data) > 8 * 1024 * 1024:
            p.error(f"unexpected file size: {name}")
        if hashlib.sha256(data).hexdigest() != digest:
            p.error(f"hash mismatch: {target}; inspect/remove it before fetching again")
        if not target.exists():
            target.parent.mkdir(parents=True, exist_ok=True)
            with target.open("xb") as f:
                f.write(data)
    print(f"Verified SheenBidi {args.version} {revision} ({len(files)} files)")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Type-detection cases for the native descriptor.
detection.py make DIR            write the case files and DIR/list
detection.py check BEFORE AFTER  compare guest results with expectations
"""
import pathlib, sys

PNG = b"\x89PNG\r\n\x1a\n" + b"\0" * 80
# file name: (content, type expected once the descriptor is installed)
# None: must be classified exactly as before the descriptor was installed.
CASES = {
    "english.md": ("# Title\n\nPlain English text with **bold** and more words here.\n", "Markdown"),
    "pt-lower.md": ("# Introdução\n\nAvaliação do projeto: não há conclusões ainda.\n", "Markdown"),
    "pt-upper.md": ("# AVALIAÇÃO\n\nÉ o título do documento em português.\n", "Markdown"),
    "dash.md": ("# Title — subtitle\n\nSome “quoted” text here for the test.\n", "Markdown"),
    "russian.md": ("# Привет мир\n\nЭто документ.\n", "Markdown"),
    "japanese.md": ("# 日本語の文書\n\nこれは文書です。\n", "Markdown"),
    "arabic.md": ("# مرحبا بالعالم\n\nهذا مستند.\n", "Markdown"),
    "emoji.md": ("# Hello 🎉\n\nPlain text follows here.\n", "Markdown"),
    "bom.md": ("\ufeff# Title\n\nPlain English text.\n", "Markdown"),
    "crlf.md": ("# Title\r\n\r\nPlain English text.\r\n", "Markdown"),
    "long.markdown": ("# Título\n\nConteúdo.\n", "Markdown"),
    "UPPER.MD": ("# Title\n\nText.\n", "Markdown"),
    "tiny.md": ("a", "Markdown"),
    "frontmatter.md": ("---\ntitle: Ação\n---\n\nText\n", "Markdown"),
    "html-start.md": ("<h1>Título</h1>\n\nText\n", "Markdown"),
    # Text that starts with another type's two- or three-letter signature.
    "sig-p1.md": ("P1 incident report\n\nText.\n", "Markdown"),
    "sig-dos.md": ("DOS commands — reference\n", "Markdown"),
    "sig-id3.md": ("ID3 tags explained\n", "Markdown"),
    "sig-bm.md": ("BM25 ranking in plain words, with a longer first line.\n", "Markdown"),
    # Unrelated files must keep their type.
    "english.txt": ("Plain English text.\n", None),
    "russian.txt": ("Привет мир, это документ.\n", None),
    "notes.md.txt": ("# Title\n\nText.\n", None),
    "README": ("# Title\n\nText.\n", None),
    "page.html": ("<html><body>Text</body></html>\n", None),
    "amd": ("# Title\n\nText.\n", None),
    "image.png": (PNG, None),
    "data.bin": (bytes(range(256)), None),
    # IFF is recognised before any extension is considered.
    "iff.md": (b"FORM" + (100).to_bytes(4, "big") + b"ILBM" + b"\0" * 96, None),
}


def make(directory):
    root = pathlib.Path(directory)
    root.mkdir(parents=True, exist_ok=True)
    for name, (content, _) in CASES.items():
        (root / name).write_bytes(content if isinstance(content, bytes) else content.encode())
    (root / "list").write_text("".join(f"SYS:cases/{n}\n" for n in CASES))


def read(path):
    rows = {}
    for line in pathlib.Path(path).read_text(encoding="latin-1").splitlines():
        fields = line.split("\t")
        rows[fields[0].split("/")[-1]] = fields[1:]
    return rows


def check(before_path, after_path):
    before, after = read(before_path), read(after_path)
    failed = 0
    for name, (_, expected) in CASES.items():
        old, new = before.get(name), after.get(name)
        if not old or not new:
            ok = False
        elif expected is None:
            ok = old[:4] == new[:4] and new[0] not in ("NONE", "Markdown")
        else:
            ok = new[:4] == [expected, "markdown", "text", "mkdn"]
        failed += not ok
        print(f"{'PASS' if ok else 'FAIL'} {name:16} {' / '.join(old or ['missing']):42} -> {' / '.join(new or ['missing'])}")
    print(f"{len(CASES) - failed}/{len(CASES)} detection cases passed")
    return 1 if failed else 0


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "make":
        make(sys.argv[2])
    elif len(sys.argv) == 4 and sys.argv[1] == "check":
        sys.exit(check(sys.argv[2], sys.argv[3]))
    else:
        sys.exit(__doc__)

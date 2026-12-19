#!/usr/bin/env python3
"""Viewing checks for markdown.datatype.
viewing.py make INPUTS                    write the documents
viewing.py check INPUTS OUT TEST_TEXTROWS compare guest results with the host
"""
import pathlib, re, subprocess, sys

FIXTURE = pathlib.Path(__file__).parent.parent / "fixtures" / "native.md"
# Opened without a window: (content, must open)
OPEN = {
    "utf8.md": ("# Avaliação — teste\n".encode(), True),
    "latin1.md": ("# Avaliação\n\nTexto antigo.\n".encode("latin-1"), True),
    "empty.md": (b"", False),  # datatypes.library gives no type to empty files
    "nul.md": (b"# Text\0with NUL\n", False),
    "bytes.md": (bytes(range(256)) * 4, False),
    "png.md": (b"\x89PNG\r\n\x1a\n" + b"\0" * 80, False),
}


def make(inputs):
    (inputs / "open").mkdir(parents=True)
    for name, (content, _) in OPEN.items():
        (inputs / "open" / name).write_bytes(content)
    (inputs / "open" / "list").write_text("".join(f"SYS:open/{n}\n" for n in OPEN))
    text = FIXTURE.read_bytes()
    (inputs / "view.md").write_bytes(text)
    (inputs / "large.md").write_bytes(text * 250)


def check(inputs, out, tool):
    results = []

    def report(ok, what, detail=""):
        results.append(ok)
        print(f"{'PASS' if ok else 'FAIL'} {what}{': ' + detail if detail else ''}")

    opened = {}
    for line in (out / "open.txt").read_text(encoding="latin-1").splitlines():
        fields = line.split("\t")
        opened[fields[0].split("/")[-1]] = fields[-1]
    for name, (_, must) in OPEN.items():
        got = opened.get(name, "missing")
        report((got == "ok") == must and got != "missing", f"open {name}", got)

    for name in ("view", "large"):
        source = inputs / f"{name}.md"
        log = (out / f"{name}.log").read_text()
        report("\ncomplete" in log, f"{name}: every step finished")
        seen = {}
        for m in re.finditer(r"^(\w+) width=(\d+) digit=(\d+) proportional=(\d) rows=(\d+) total=(-?\d+) visible=(-?\d+) top=(-?\d+)$", log, re.M):
            part, (width, digit, prop, rows, total, visible, top) = m[1], map(int, m.groups()[1:])
            seen[part] = width
            want = subprocess.run([tool, source, str(width), str(digit)], check=True, capture_output=True).stdout
            got = (out / f"{name}-{part}.txt").read_bytes()
            report(not prop and got == want, f"{name}: {part} lines equal the host's", f"{rows} rows at {width} px")
            place = {"wide": top == 0, "scrolled": top == 5}.get(part, 0 <= top <= max(0, total - visible))
            report(rows == total and 0 < visible and place, f"{name}: {part} scroll range", f"top {top}, visible {visible} of {total}")
        report(len(seen) == 4 and seen.get("narrow", 0) < seen.get("wide", 0) == seen.get("again"), f"{name}: resized", str(seen))
        report((out / f"{name}.raw").read_bytes() == source.read_bytes(), f"{name}: raw save equals the source")
    clips = b"".join(p.read_bytes() for p in (out / "clips").rglob("*") if p.is_file())
    report(b"FTXT" in clips and "Fim do documento \"com aspas\"... EUR".encode("latin-1") in clips, "copy reaches the clipboard", f"{len(clips)} bytes")
    for line in (out / "stress.txt").read_text().splitlines():
        m = re.match(r"(\S+) rounds=(\d+) lost=(-?\d+)", line)
        report(bool(m) and int(m[3]) < 65536, "repeated open and dispose", line)
    report((out / "multiview.rc").read_text().strip() == "0", "MultiView shows the document title")
    print(f"{sum(results)}/{len(results)} viewing checks passed")
    return 0 if all(results) else 1


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "make":
        make(pathlib.Path(sys.argv[2]))
    elif len(sys.argv) == 5 and sys.argv[1] == "check":
        sys.exit(check(pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3]), sys.argv[4]))
    else:
        sys.exit(__doc__)

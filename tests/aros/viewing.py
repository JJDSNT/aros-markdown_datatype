#!/usr/bin/env python3
"""Viewing checks for markdown.datatype.
viewing.py make INPUTS                    write the documents
viewing.py check INPUTS OUT TEST_TEXTROWS compare guest results with the host
"""
import pathlib, re, subprocess, sys

FIXTURES = pathlib.Path(__file__).parent.parent / "fixtures"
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
    text = (FIXTURES / "native.md").read_bytes()
    (inputs / "view.md").write_bytes(text)
    (inputs / "large.md").write_bytes(text * 250)
    (inputs / "view.mdfault").write_bytes(text)
    (inputs / "wide.md").write_bytes((FIXTURES / "native-wide.md").read_bytes())
    (inputs / "short.md").write_bytes(b"# Topo\n\nfim aqui\n")
    (inputs / "norows.md").write_bytes(b"\n\n")


# Text on the clipboard after each selection
MOUSE = {
    "drag-runs": "documento nativo",
    "drag-rows": "Markdown no AROS\\n\\nUm documento ",
    "drag-up": "Markdown no AROS\\n\\nUm documento ",
    "double-click": "projeto",
    "after-resize": "Markdown ",
}
MOUSE_SURVIVE = ("held", "held-resize", "held-release", "below-text", "no-rows")


def printout(runs, digit):
    """What text.datatype prints for these runs: gaps as spaces, then text."""
    out, row, end = b"", 0, 0
    for run in runs.splitlines():
        r, x, width, _, text = run.split(b"\t", 4)
        if int(r) != row:
            out += b"\n"
            row, end = int(r), 0
        out += b" " * ((int(x) - end) // digit) + text
        end = int(x) + int(width)
    return out + b"\n"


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

    def host_runs(source, width, font):
        return subprocess.run([tool, source, str(width), out / f"{font}.font"], check=True, capture_output=True).stdout

    logline = re.compile(r"^(\w+) ((?:\w+=-?\d+ ?)+)$", re.M)
    for name in ("view", "large", "wide"):
        source = inputs / f"{name}.md"
        log = (out / f"{name}.log").read_text()
        report("\ncomplete" in log, f"{name}: every step finished")
        seen = {}
        for m in logline.finditer(log):
            part, v = m[1], {k: int(n) for k, n in re.findall(r"(\w+)=(-?\d+)", m[2])}
            seen[part] = v["width"]
            want = host_runs(source, v["width"], name)
            got = (out / f"{name}-{part}.txt").read_bytes()
            report(got == want, f"{name}: {part} lines equal the host's", f"{v['rows']} rows at {v['width']} px")
            top, visible, total = v["top"], v["visible"], v["total"]
            place = {"wide": top == 0, "scrolled": top == min(5, max(0, total - visible)) or top == 5}.get(part, 0 <= top <= max(0, total - visible))
            report(v["rows"] == total and 0 < visible and place, f"{name}: {part} scroll range", f"top {top}, visible {visible} of {total}")
            edge = max(int(r.split(b"\t")[1]) + int(r.split(b"\t")[2]) for r in want.splitlines())
            unit = v["digit"]
            report(v["unit"] == unit and v["hvisible"] == v["width"] // unit and 0 <= v["htotal"] * unit - edge < unit and
                   v["htop"] == (v["htotal"] - v["hvisible"] if part == "right" else 0),
                   f"{name}: {part} horizontal range", f"{v['hvisible']} of {v['htotal']} in units of {unit} px")
        report(seen.get("narrow", 0) < seen.get("wide", 0) == seen.get("again"), f"{name}: resized", str(seen))
        report((out / f"{name}.raw").read_bytes() == source.read_bytes(), f"{name}: raw save equals the source")
        if name == "wide":
            report("proportional=1" in log and "right" in seen, "wide: proportional font, scrolled to the right edge")

    log = (out / "print.log").read_text()
    m = logline.search(log)
    v = {k: int(n) for k, n in re.findall(r"(\w+)=(-?\d+)", m[2])}
    want = printout(host_runs(inputs / "view.md", v["width"], "print"), v["digit"])
    for part in ("direct", "async"):
        got = (out / f"print-{part}.prt").read_bytes()
        report(got == want, f"print {part} equals the document", f"{len(got)} bytes")
    n = int(re.search(r"layouts-while-printing=(\d+)", log)[1])
    report("\ncomplete" in log and n > 0, "layouts finish while printing", str(n))

    mouse = {}
    for line in (out / "mouse.log").read_text(encoding="latin-1").splitlines():
        fields = line.split("\t", 2)
        if len(fields) == 3:
            mouse[fields[0]] = fields[1:]
    for step, want in MOUSE.items():
        got = mouse.get(step, ["missing", ""])
        report(got == ["ok", want], f"mouse {step}", repr(got[1]) if got[0] == "ok" else got[0])
    for step in MOUSE_SURVIVE:
        got = mouse.get(step, ["missing", ""])
        report(got[0] == "ok", f"mouse {step} survives", repr(got[1]))

    got = (out / "clip.txt").read_text().strip()
    report(got.startswith("ok "), "Markdown text from the clipboard opens", got)

    fault = dict(line.split(" ", 1) for line in (out / "faults.txt").read_text().splitlines())
    v = {k: dict(re.findall(r"(\w+)=(\S+)", t)) for k, t in fault.items()}
    f = v.get("open", {})
    report(int(f.get("refused", 0)) > 3 and f.get("opened") == "0" and f.get("last") == "ok" and int(f["lost"]) < 4096,
           "no memory: object refused", fault.get("open", "missing"))
    f = v.get("layout", {})
    report(int(f.get("kept", 0)) > 3 and f.get("changed") == "0" and int(f["lost"]) < 4096,
           "no memory: layout keeps the old lines", fault.get("layout", "missing"))
    report(v.get("resize") == {"settled": "1", "hits": "1", "kept": "1"}, "no memory: resize keeps the old lines", fault.get("resize", "missing"))
    report(v.get("recovery") == {"settled": "1", "changed": "1"}, "next layout recovers", fault.get("recovery", "missing"))

    clips = b"".join(p.read_bytes() for p in (out / "clips").rglob("*") if p.is_file())
    report(b"FTXT" in clips and "Fim do documento \"com aspas\"... EUR".encode("latin-1") in clips, "copy reaches the clipboard", f"{len(clips)} bytes")
    stress = (out / "stress.txt").read_text().splitlines()
    report(len(stress) == 2, "both repeated runs reported")
    for line in stress:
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

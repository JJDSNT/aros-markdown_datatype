#!/usr/bin/env python3
"""Viewing checks for markdown.datatype.
viewing.py make INPUTS                    write the documents
viewing.py check INPUTS OUT TEST_TEXTROWS compare guest results with the host
viewing.py rich INPUTS                    write the documents of rich.sh
viewing.py checkrich RUN HOST_VIEW        compare the view with the host
"""
import os, pathlib, re, struct, subprocess, sys, zlib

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
    (inputs / "short.md").write_bytes("# Topo\n\nfim α漢 aqui\n\n```make\nall:\n\tcc x\n```\n".encode())
    (inputs / "norows.md").write_bytes(b"\n\n")
    (inputs / "world.md").write_bytes(WORLD.encode())
    (inputs / "links.md").write_bytes(LINKS.encode())


# The first link leads to the end, the fourth, out of view, to the second line.
LINKS = ("[ir ao fim](#fim) [nada](#falta) [fora](https://example.org)\n\n# Topo\n\n" +
         "".join(f"Parágrafo {i} com texto que chega para quebrar quando a janela fica estreita de verdade.\n\n" for i in range(30)) +
         "Aqui [meio](#topo) está.\n\n"
         "| Um | Dois |\n|---|---|\n| [" + "alfa " * 12 + "a](#topo) | [" + "beta " * 12 + "b](#fim) |\n\n" +
         "```\n" + "x" * 120 + "\n```\n\n[longe](#topo)\n\n" +
         "".join(f"Linha {i}.\n\n" for i in range(30)) + "## Fim\n\núltima linha\n")


def check_links(report, out):
    """Links when shown as text. A step is: settled, picture, top, left, is `meio` in view."""
    def steps(name):
        path = out / name
        log = path.read_text(encoding="latin-1") if path.exists() else ""
        return "\ncomplete" in log, {f[0]: f[1:] for f in (line.split("\t") for line in log.splitlines()) if len(f) == 6}

    done, s = steps("links.log")
    report(done and all(f[0] == "1" for f in s.values()), "links: every step finished", f"{len(s)} steps")
    if done:
        pic, top, left, seen = ({k: f[i] for k, f in s.items()} for i in (1, 2, 3, 4))
        end = top["click0"]
        report(pic["tab1"] != pic["start"] and top["tab1"] == "0", "links: the first is shown without scrolling")
        report(int(top["tab4"]) > 0 and seen["tab4"] == "1", "links: one out of view is scrolled to", f"top {top['tab4']}")
        report(0 < int(top["open"]) < 5, "links: followed to a heading", f"top {top['open']}")
        report(s["back"] == s["tab4"] == s["next"] and pic["previous"] != pic["back"], "links: back to the exact place, previous and next")
        report(len({pic[k] for k in ("next", "cell1", "cell2", "last", "round")}) == 5, "links: in cells, wrapped, each is shown once")
        report(left["right"] == "20" and left["right-open"] == "0" and int(left["cell1"]) < 5 and s["right-back"] == s["right"],
               "links: scrolled to the right, followed, back and on", f"left {left['right']}, {left['right-open']}, {left['right-back']}, {left['cell1']}")
        report(s["round"][1:] == s["tab1"][1:] == s["from-view"][1:] and s["again"] == s["tab4"], "links: round to the first, and from what is in view")
        report(0 <= int(top["paragraph"]) < 80 and top["narrow-back"] != top["tab4"] and s["wide"][1:3] != s["narrow-back"][1:3],
               "links: back to the same text after a new layout", f"top {top['tab4']} -> {top['narrow-back']}, paragraph at {top['paragraph']} px")
        report(int(end) > int(top["tab4"]) and s["click-back"] == s["start"], "links: a click follows, back returns", f"top {end}")
        report(s["click1"] == s["click2"] == s["start"], "links: a missing heading and an address outside do nothing")
        report(s["drag"] == s["start"], "links: a drag over one is not a click")
        report(top["back16"] == "1" and top["back17"] == "0", "links: 16 places are kept, then a page up", f"tops {top['back16']}, {top['back17']}")
    done, k = steps("linkkeys.log")
    pic = {name[5:]: f[1] for name, f in k.items()}
    report(done and all(f[0] == "ok" for f in k.values()), "MultiView links: every step finished", " ".join(n for n, f in k.items() if f[0] != "ok"))
    if done:
        report(pic["start"] != pic["tab"] != pic["return"] != pic["start"], "MultiView links: Tab shows one, Return follows it")
        report(pic["back"] == pic["tab"] == pic["next"] != pic["previous"], "MultiView links: Backspace, Shift-Tab and Tab")
        report(pic["click"] not in (pic["home"], pic["start"]) and pic["click-back"] == pic["start"], "MultiView links: a click follows, Backspace returns")


# Text on the clipboard after each selection
MOUSE = {
    "drag-runs": "documento nativo",
    "drag-rows": "Markdown no AROS\\n\\nUm documento ",
    "drag-up": "Markdown no AROS\\n\\nUm documento ",
    "double-click": "projeto",
    "after-resize": "Markdown ",
    "unicode": "Topo\\n\\nfim ?? ",
    "makefile": "all:\\n\\t",
}
# The same with a text.datatype that asks for the marked text (50.3), which
# then comes from the document: as Unicode, with its tabs.
MOUSE_UNICODE = {
    "drag-runs": "documento nativo",
    "drag-rows": "Markdown no AROS\\nUm documento ",
    "drag-up": "Markdown no AROS\\nUm documento ",
    "double-click": "projeto",
    "after-resize": "Markdown ",
    "unicode": "Topo\\nfim α漢 ",
    "makefile": "all:\\n\\t",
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


def check_copies(report, tool, out, *copies):
    """The clipboard and the IFF file hold exactly the FTXT the host makes."""
    for source, clips, saved in copies:
        want = subprocess.run([tool, source], check=True, capture_output=True).stdout
        unit = out / clips / "0"
        got = unit.read_bytes() if unit.exists() else b""
        report(got == want, f"{source.name}: whole copy, ISO-8859-1 and UTF-8", f"{len(got)} of {len(want)} bytes")
        if saved:
            got = (out / saved).read_bytes() if (out / saved).exists() else b""
            report(got == want, f"{source.name}: IFF save of the whole document", f"{len(got)} of {len(want)} bytes")


def check(inputs, out, tool, ftxt):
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
    asks = (inputs / "Classes" / "DataTypes" / "text.datatype").exists()
    for step, want in (MOUSE_UNICODE if asks else MOUSE).items():
        if asks:
            want = "".join(c if ord(c) < 256 else "?" for c in want) + "\tUTF8:" + want.encode().decode("latin-1")
        got = mouse.get(step, ["missing", ""])
        report(got == ["ok", want], f"mouse {step}", repr(got[1]) if got[0] == "ok" else got[0])
    for step in MOUSE_SURVIVE:
        got = mouse.get(step, ["missing", ""])
        report(got[0] == "ok", f"mouse {step} survives", repr(got[1]))

    check_links(report, out)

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

    check_copies(report, ftxt, out, (inputs / "view.md", "clips", None), (inputs / "world.md", "clips-world", "world.iff"))
    none = out / "clips-none" / "0"
    report(none.exists() and none.read_bytes() == (out / "clips-world" / "0").read_bytes(), "a document without text leaves the clipboard alone")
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


WORLD = """# Ελληνικά, Русский

Grego e cirílico: Ελληνικά, Русский. שלום עולם, مرحبا and 漢字 have no glyphs here.

- א ב ג
- 1 2 3

| α | 漢 |
|---|---|
| é 🎉 | é |

```make
тест:
	cc  -o x
```
"""


def make_rich(inputs):
    text = (FIXTURES / "render.md").read_bytes()
    (inputs / "rich.md").write_bytes(text)
    (inputs / "rich.mdfault").write_bytes(text)
    # the same, with only what Vera has: it needs no substitute
    (inputs / "latin.mdfault").write_text("".join(c for c in text.decode() if ord(c) < 0x180), encoding="utf-8")
    (inputs / "big.md").write_bytes(text * 60)
    (inputs / "plain.txt").write_text("Plain text\n" * 20)
    (inputs / "deep.md").write_text("> " * 118 + "as deep as the parser goes\n")
    (inputs / "world.md").write_bytes(WORLD.encode())


def pixels(path, *operations):
    return subprocess.run(["convert", path, *operations, "-depth", "8", "rgb:-"], check=True, capture_output=True).stdout


def check_keys(report, log, out, source, ftxt):
    k = {f[0][5:]: f[1:] for f in (line.split("\t") for line in log.splitlines()) if len(f) == 6}
    see = {name: f[1] for name, f in k.items()}
    report("\ncomplete" in log and all(f[0] == "ok" for f in k.values()), "MultiView: every key step finished",
           " ".join(n for n, f in k.items() if f[0] != "ok"))
    if "\ncomplete" in log:
        report(see["tab"] != see["start"] != see["return"], "MultiView: Tab shows a link, Return follows it")
        report(see["return"] != see["tab"] == see["back"], "MultiView: Backspace returns to the exact place")
        report(see["previous"] != see["back"] == see["next"], "MultiView: Shift-Tab and Tab go back and forth")
        report(see["extend"] != see["click"], "MultiView: Shift and a cursor key select", k["extend-copy"][4])
        text = (out / "clips-keys" / "0").exists() and k["extend-copy"][4].encode("latin-1").decode("utf-8", "replace").replace("\\n", "\n")
        report(text and len(text) == 5 and text in "".join(source.read_text(encoding="utf-8").split("**")), "MultiView: five steps copy five characters", repr(text))
        report(see["plain-down"] != see["home"] == see["plain-home"], "MultiView: the window scrolls the view by key")
        report(see["active-down"] != see["extend"] == see["active-home"], "MultiView: and while the object is active")
        report(see["scroll"] != see["extend-copy"] == see["home2"], "MultiView: and after a copy")
        report(see["down"] != see["click2"] and see["all"] != see["down"], "MultiView: Shift-Down and Select All are seen")
        want = subprocess.run([ftxt, source], check=True, capture_output=True).stdout
        unit = out / "clips-keys" / "0"
        report(unit.exists() and unit.read_bytes() == want, "MultiView: Select All and Copy give the whole document", f"{len(want)} bytes")
        report(len({see["all-copy"], see["more0"], see["more1"], see["more2"]}) == 4, "MultiView: Tab goes on after a selection")


def check_web(run, profiles):
    """Links to the web and to mail: what openurl.library handed on, and what the user is told without it."""
    results = []
    first = "https://example.org/a?b=1&c=2#d"
    want = [first, "https://example.org/%C3%A9", "http://example.org/%2A%24x%7Cy", "mail a@example.org, x y", first]
    for p in profiles:
        out = run / p / "upper" / "out"
        lines = (out / "links.txt").read_text().splitlines() if (out / "links.txt").exists() else []
        got = (out / "addresses.txt").read_text().splitlines() if (out / "addresses.txt").exists() else []
        for ok, what, detail in (
            ([l for l in lines if "opened" in l] == [f"{m} rich={int(m == 'view')} opened={n}" for m, n in (("view", 0), ("text", 0), ("view", 0), ("text", 5))],
             "opening a document follows no link", ""),
            *((f"{m} told=1 moved=0 rich={int(m == 'view')}" in lines, f"{m}: without the library the user is told, and nothing else changes", "") for m in ("view", "text")),
            *((f"{m} keys=4 click=1 same=" in "\n".join(lines), f"{m}: every link once by key, the first by a click", "") for m in ("view", "text")),
            (got == want * 2, "the addresses, checked and encoded; mail that breaks out, scripts and files refused", " | ".join(got))):
            results.append(ok)
            print(f"{'PASS' if ok else 'FAIL'} {p}: {what}{': ' + detail if detail else ''}")
        if not all(results):
            print("\n".join(lines))
    print(f"{sum(results)}/{len(results)} link checks passed")
    return not results or not all(results)


def check_answers(run, profiles):
    """What the window title of MultiView says after each step, and whether the picture shows it."""
    results = []
    first, refused = "Link: https://example.org/first", "Not followed, "
    for p in profiles:
        path = run / p / "upper" / "out" / "answers.txt"
        rows = [l.split("\t") for l in path.read_text(encoding="latin-1").splitlines()] if path.exists() else []
        got = {r[0]: r[1:] for r in rows if len(r) == 3}
        for m in ("view", "text"):
            plain = f"{m}.md: 2 characters have no glyph"
            want = {"start": plain, "pressed": first, "dragged": plain, "tab": first,
                    "missing": refused + "no heading has this name: #missing",
                    "script": refused + "this kind of address is not allowed: javascript:alert(1)",
                    "file": refused + "object not found: other.md",
                    "inside": "Link: #part", "back": "Link: #part", "next": first, "all": r"Copied \d+ characters"}
            if m == "view":
                want |= {"active": plain, "over": first, "off": plain, "dragged": r"Copied \d+ characters", "code": "Copy this code", "copied": "Copied 7 characters",
                         "refused": "Not copied, the clipboard did not take it"}
            wrong = {k: got.get(f"{m}-{k}", ["missing"])[0] for k, v in want.items()
                     if not re.fullmatch(v if "\\d" in v else re.escape(v), got.get(f"{m}-{k}", [""])[0])}
            results.append(not wrong)
            print(f"{'PASS' if not wrong else 'FAIL'} {p} {m}: the title tells it at {len(want)} steps{': ' + str(wrong) if wrong else ''}")
            look = {k: got.get(f"{m}-{k}", ["", k])[1] for k in ("active", "over", "off", "pressed", "dragged", "start")}
            good = len({look["start"], look["pressed"]}) == 2 and (m == "text" or (
                look["active"] == look["off"] and len({look["off"], look["over"], look["pressed"]}) == 3))
            results.append(good)
            print(f"{'PASS' if good else 'FAIL'} {p} {m}: a target {'under the pointer and ' if m == 'view' else ''}held down looks different{'' if good else ': ' + str(look)}")
    print(f"{sum(results)}/{len(results)} answer checks passed")
    return not results or not all(results)


def check_search(run, profiles):
    """What the title says after each search in MultiView, and what is copied then: what was found."""
    results = []
    for p in profiles:
        path = run / p / "upper" / "out" / "finds.txt"
        rows = [l.split("\t") for l in path.read_text(encoding="latin-1").splitlines()] if path.exists() else []
        got, looks = {r[0]: r[1] for r in rows if len(r) == 3}, {r[0]: r[2] for r in rows if len(r) == 3}
        for m in ("find-view", "find-text"):
            plain = f"{m}.md"
            want = {"start": plain, "first": plain, "next": plain, "round": "Found, from the start again: needle",
                    "back": "Found, from the end again: needle", "none": "Not found: (nneedle|needlen)",
                    "first-copy": "1 needle", "next-copy": "1 neeDLE", "round-copy": "1 needle",
                    "back-copy": "1 neeDLE", "none-copy": "1 neeDLE", "given-up-copy": "1 neeDLE", "closed": "1"}
            wrong = {k: got.get(f"{m}-{k}", "missing") for k, v in want.items() if not re.fullmatch(v, got.get(f"{m}-{k}", "").removeprefix("SYS:"))}
            results.append(not wrong)
            print(f"{'PASS' if not wrong else 'FAIL'} {p} {m}: found across styles, both ways and round, told and selected{': ' + str(wrong) if wrong else ''}")
            look = [looks.get(f"{m}-{k}", k) for k in ("start", "first", "next", "round", "back")]
            # found again from below, the first place is scrolled to with some lines above it
            good = len(set(look[:3])) == 3 and look[2] == look[4] and look[3] not in (look[0], look[2])
            results.append(good)
            print(f"{'PASS' if good else 'FAIL'} {p} {m}: what is found is drawn as selected, and the same when found again{'' if good else ': ' + str(look)}")
    print(f"{sum(results)}/{len(results)} search checks passed")
    return not results or not all(results)


def check_documents(run, modes, profiles):
    """Titles and looks of MultiView after each link to another document, and back."""
    results = []
    no = "Not followed, "
    index, other = "DOCS:index.md", "DOCS:sub/other.md"
    want = {"start": index, "second": other, "othertab": "Link: ../index.md", "up": index, "top": other, "back": index, "missing": no + "object not found: nowhere.md",
            "notes": no + "it is no Markdown document: notes.txt", "none": "Opened, but no heading there has the name asked for", "again": index,
            "latin": "DOCS:l\xedngua x.md", "home": index, "above": no + "this is no name of a file here: ../../x.md",
            "volume": no + "this kind of address is not allowed: RAM:x.md", "copy": "Index", "closed": "1",
            "cd-start": "other.md", "cd-up": ".*:docs/index.md", "cd-copy": "Index", "cd-closed": "1",
            "link-beside": ".*:docs/beside.md", "link-copy": "Beside the link", "link-closed": "1",
            "note-start": "DOCS:notes.md", "note-mark": "Link: [^a]", "note-note": "Link: [^a]", "note-back": "Link: [^a]", "note-again": "Link: [^a]",
            "note-way": "Link: [^a]", "note-up": "Link: [^a]", "note-copy": "mark[1]", "note-closed": "1"}
    for p in profiles:
        path = run / p / "upper" / "out" / "moves.txt"
        rows = [l.split("\t") for l in path.read_text(encoding="latin-1").splitlines()] if path.exists() else []
        got, looks = {r[0]: r[1] for r in rows if len(r) == 3}, {r[0]: r[2] for r in rows if len(r) == 3}
        for m in modes.split():
            wrong = {k: got.get(f"{m}-{k}", "missing") for k, v in want.items()
                     if not re.fullmatch(v if v.startswith(".*") else re.escape(v), got.get(f"{m}-{k}", ""))}
            results.append(not wrong)
            print(f"{'PASS' if not wrong else 'FAIL'} {p} {m}: opened, told and copied at {len(want)} steps{': ' + str(wrong) if wrong else ''}")
            look = lambda k: looks.get(f"{m}-{k}", k)
            for what, good in (("back is the same picture, of either document", look("tab") == look("back") and look("othertab") == look("top") and
                                (got.get("text-first") == "Link: #part" if m == "text" else look("first") == look("start"))),
                               ("at the heading, and at the start without one", look("second") not in (look("none"), look("start"), look("tab")) and look("up") == look("start")),
                               ("to a footnote, and back both ways", look("note-note") not in (look("note-mark"), look("note-start")) and look("note-back") == look("note-mark") and
                                look("note-again") == look("note-note") and look("note-way") != look("note-note") and look("note-up") not in (look("note-way"), look("note-note"), "note-up")),
                               ("what fails leaves the document", len({look("missing"), look("tab"), look("second")}) == 3 and look("volume") not in (look("second"), look("start")))):
                results.append(good)
                print(f"{'PASS' if good else 'FAIL'} {p} {m}: {what}{'' if good else ': ' + str({k: look(k) for k in ('start', 'tab', 'second', 'othertab', 'up', 'top', 'back', 'missing', 'none', 'volume', 'first', 'note-start', 'note-mark', 'note-note', 'note-back', 'note-again', 'note-way', 'note-up')})}")
    print(f"{sum(results)}/{len(results)} document checks passed")
    return not results or not all(results)


def make_pictures(docs):
    """What tests/fixtures/pictures.md shows, beside its square.png."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    def png(width, height, rows):
        return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))

    clear, magenta = b"\0\0\0\0", b"\xff\0\xff\xff"
    (docs / "glass.png").write_bytes(png(20, 20, b"".join(
        b"\0" + (clear * 5 + magenta * 10 + clear * 5 if 5 <= y < 15 else clear * 20) for y in range(20))))
    (docs / "huge.png").write_bytes(png(30000, 30000, b"\0" * 1000))
    good = png(64, 64, b"".join(b"\0" + bytes((x * y) & 255 for x in range(256)) for y in range(64)))
    (docs / "damaged.png").write_bytes(good[:60] + bytes(b ^ 0x5a for b in good[60:200]))
    subprocess.run(["convert", "-size", "30x30", "xc:#0000ff", str(docs / "img" / "blue one.gif")], check=True)
    subprocess.run(["convert", "-size", "1200x60", "xc:#00ff00", "-type", "TrueColor", "BMP3:" + str(docs / "wide.bmp")], check=True)
    (docs / "sub" / "other.md").write_text("# Other\n\n![up](../square.png)\n")


def check_pictures(run, profiles):
    results = []

    def report(ok, what, detail=""):
        results.append(ok)
        print(f"{'PASS' if ok else 'FAIL'} {what}{'' if ok else ': ' + str(detail)}")

    for p in profiles:
        out = run / p / "upper" / "out"
        path = out / "pictures.txt"
        rows = {}
        for line in path.read_text().splitlines() if path.exists() else []:
            name, quiet, rich, width, top, pixels, *patches = line.split("\t")
            found = [tuple(int(n) for n in re.split("[:x]", patch)) for patch in patches]
            rows[name.split("-", 1)[1]] = dict(quiet=quiet, rich=rich, width=int(width), top=int(top), pixels=pixels,
                                               **dict(zip(("red", "green", "blue", "magenta"), found)))
        if len(rows) != 7 or any(r["quiet"] != "1" or r["rich"] != "1" for r in rows.values()):
            report(False, f"{p}: seven steps in the view", rows)
            continue
        r = rows["open"]
        report(r["red"][0] == 3200 and r["red"][1] < 60, f"{p}: a PNG in its size, in a paragraph and in a cell", r)
        report(r["blue"] == (900, 30, 30), f"{p}: a GIF as a link, its name with a space", r)
        report(r["magenta"] == (100, 10, 10), f"{p}: what is transparent shows the page", r)
        count, wide, high = r["green"]
        report(r["width"] - 60 <= wide <= r["width"] and abs(high - wide / 20) <= 1 and count == wide * high,
               f"{p}: a BMP wider than the window is made smaller", r)
        n = rows["narrow"]
        count, thin, high = n["green"]
        report(thin == wide - 200 and abs(high - thin / 20) <= 1 and count == thin * high and n["red"][0] == 3200,
               f"{p}: smaller still in a narrow window", n)
        report(rows["again"]["pixels"] == r["pixels"], f"{p}: the same after a new layout", rows)
        report(rows["link"]["top"] > 0 and rows["back"]["top"] == 0, f"{p}: a click on the picture follows its link", rows)
        report(rows["other"]["red"] == (1600, 40, 40) and not rows["other"]["green"][0], f"{p}: the picture of another document", rows["other"])
        report(all(rows["home"][k] == r[k] for k in ("red", "green", "blue", "magenta")), f"{p}: and those of this one again, on the way back", rows["home"])
        text = (out / "stress.txt").read_text() if (out / "stress.txt").exists() else "missing"
        lost = re.search(r"lost=(-?\d+)", text)
        report(bool(lost) and int(lost[1]) < 20000, f"{p}: opened and closed 22 times, also while they load", text)
        print("    " + text.strip())
    print(f"{sum(results)}/{len(results)} picture checks passed")
    return not results or not all(results)


def check_drawn(run, ftxt):
    """The view of the native profile: the guest compares its own pictures."""
    out, results = run / "upper" / "out", []

    def report(ok, what, detail=""):
        results.append(bool(ok))
        print(f"{'PASS' if ok else 'FAIL'} {what}{': ' + detail if detail else ''}")

    def read(name):
        path = out / name
        return path.read_text(encoding="latin-1") if path.exists() else ""

    for name in ("default", "arial"):
        log = read(f"look-{name}.txt")
        v = {k: int(n) for k, n in re.findall(r"(\w+)=(-?\d+)", log.splitlines()[0])} if log else {}
        report(v.get("rich") == 1 and v["total"] > v["visible"], f"{name} font: drawn by the class", log.splitlines()[0] if log else "missing")
        m = re.search(r"scrolled=(\d+) same=(\d+)", log)
        report(m and m[1] == m[2] == "34", f"{name} font: scrolling gives what a new drawing gives", m[0] if m else "missing")
        m = re.search(r"dragged=(\d+) same=(\d+) seen=(\d+)", log)
        report(m and m[1] == m[2] == "6" and int(m[3]) >= 5, f"{name} font: and so does selecting", m[0] if m else "missing")
    m = re.search(r"pictures=(\d+) equal=(\d+)", read("several.log"))
    report(m and m[1] == m[2] and int(m[1]) == 40, "four objects at once: pictures equal those made alone", m[0] if m else "missing")
    line = read("richfaults.log").strip()
    v = {k: int(n) for k, n in re.findall(r"(\w+)=(-?\d+)", line)}
    report(v and v["hits"] > 20 and v["wrong"] == v["stuck"] == 0 and v["text"] and v["recovered"], "refused memory never shows a wrong picture", line or "missing")
    report(0 < v.get("stack", 0) < 32 * 1024, "stack used by the view", f"{v.get('stack', 0)} of 49152 bytes")
    flushes = re.findall(r"flush (\S+) rounds=(\d+) used=(\d+) gone=(\d+) lost=(-?\d+) blocks=(-?\d+) bytes=(-?\d+)", read("flush.txt"))
    report(len(flushes) == 2, "classes unloaded")
    for name, rounds, used, gone, lost, blocks, count in flushes:
        report(rounds == used == gone and int(lost) < 65536 and blocks == "0", f"unused {name} leaves with its memory",
               f"lost {lost}, not freed {blocks} blocks, {count} bytes")
    stress = read("stress.txt").splitlines()
    report(len(stress) == 3, "all repeated runs reported")
    for line in stress:
        m = re.match(r"(\S+) rounds=(\d+) lost=(-?\d+)", line)
        report(m and int(m[3]) < 65536, "repeated open and dispose", line)
    costs = read("cost.txt").splitlines()
    report(len(costs) == 2 and all("rich=1" in line for line in costs), "costs measured", "; ".join(costs))
    check_keys(report, read("keys.log"), out, run / "inputs" / "rich.md", ftxt)
    print(f"{sum(results)}/{len(results)} view checks passed")
    return 0 if all(results) else 1


def check_rich(run, tool, ftxt):
    out, source, results = run / "upper" / "out", run / "inputs" / "rich.md", []

    def report(ok, what, detail=""):
        results.append(bool(ok))
        print(f"{'PASS' if ok else 'FAIL'} {what}{': ' + detail if detail else ''}")

    def read(name):
        path = out / name
        return path.read_text(encoding="latin-1") if path.exists() else ""

    plan = {}
    for line in (run / "plan").read_bytes().decode("latin-1").splitlines():
        step, top, text = line.split("\t", 2)
        plan[step.split()[0]] = (step.split()[1:6], top, text)

    log = read("rich.log")
    states = {}
    for m in re.finditer(r"^(\w+) (rich=.*)$", log, re.M):
        states[m[1]] = {k: int(n) for k, n in re.findall(r"(\w+)=(-?\d+)", m[2])}
    for part in ("open", "scrolled", "drag", "narrow", "end", "again"):
        v = states.get(part)
        shot = run / f"rich-{part}.png"
        if not v or not v["rich"] or not shot.exists():
            report(False, f"view {part}", str(v))
            continue
        want = run / f"host-{part}.png"
        args = [tool, "png", run / "fonts", source, str(v["width"]), str(v["height"]), str(v["top"]), want]
        subprocess.run(args + (plan["drag"][0][1:5] if part == "drag" else []), check=True)
        size = f"{v['width']}x{v['height']}"
        a = pixels(shot, "-crop", f"{size}+{v['x']}+{v['y']}", "+repage")
        b = pixels(want)
        wrong = sum(a[i:i + 3] != b[i:i + 3] for i in range(0, len(b), 3)) if len(a) == len(b) else -1
        report(not wrong, f"view {part}: picture equals the host's",
               f"{v['width']}x{v['height']} at {v['top']} of {v['total']}, {wrong} pixels differ")
    v = states.get("open", {})
    report((v.get("width"), v.get("height")) == (560, 380), "view has the size of the plan")
    report(states.get("scrolled", {}).get("top") == 7, "view scrolls")
    report("damage repaired=1" in log, "damage is drawn again")

    mouse = {}
    for line in read("rich-mouse.log").splitlines():
        fields = line.split("\t", 2)
        mouse[fields[0]] = fields[1:]
    for step, (_, top, text) in plan.items():
        got, where = mouse.get(step, ["missing", ""]), mouse.get(step + "-top", ["-1"])[0]
        if top == "+":
            report(got[0] == "ok" and int(where) > 0 and len(got[1]) > 100, f"mouse {step}: scrolls and selects", f"top {where}, {len(got[1])} characters")
        else:
            # both chunks; the log is read as ISO-8859-1. Nothing copied: the clip that was put there
            want = text if text == "none" else text + "\tUTF8:" + text.encode().decode("latin-1")
            good = got == ["ok", want] and where == top
            report(good, f"mouse {step}", f"{got}, top {where}" + ("" if good else f"; want {want!r}, top {top}"))

    selection = out / "rich.sel"
    want = plan["drag"][2].replace("\\n", "\n").encode()
    report(selection.exists() and selection.read_bytes() == want, "raw save of a selection is its UTF-8 text")
    raw = out / "rich.raw"
    report(raw.exists() and raw.read_bytes() == source.read_bytes(), "raw save equals the source")
    m = re.search(r"document copied=(\d+) rich=1", log)
    report(m and int(m[1]) > 1000, "whole document copied as text", m[0] if m else "missing")
    check_copies(report, ftxt, out, (source, "clips", None), (run / "inputs" / "world.md", "clips-world", "world.iff"))
    report("\ncomplete" in log, "every step finished")

    m = re.search(r"pictures=(\d+) equal=(\d+)", read("several.log"))
    report(m and m[1] == m[2] and int(m[1]) == 40, "four objects at once: pictures equal those made alone", m[0] if m else "missing")

    line = read("richfaults.log").strip()
    v = {k: int(n) for k, n in re.findall(r"(\w+)=(-?\d+)", line)}
    report(v and v["hits"] > 20 and v["wrong"] == v["stuck"] == 0 and v["text"] and v["recovered"], "refused memory never shows a wrong picture", line or "missing")
    report(0 < v.get("stack", 0) < 64 * 1024, "stack used by the view", f"{v.get('stack', 0)} of 131072 bytes")

    flushes = re.findall(r"flush (\S+) rounds=(\d+) used=(\d+) gone=(\d+) lost=(-?\d+) blocks=(-?\d+) bytes=(-?\d+)", read("flush.txt"))
    report(len(flushes) == 4, "classes unloaded")
    for name, rounds, used, gone, lost, blocks, count in flushes:
        if name != "text.datatype":
            report(rounds == used == gone and int(lost) < 65536 and blocks == "0", f"unused {name} leaves with its memory",
                   f"lost {lost}, not freed {blocks} blocks, {count} bytes")
        else:
            print(f"INFO unused {name}: gone {gone} of {rounds}, lost {lost}")
    costs = read("cost.txt").splitlines()
    report(len(costs) == 2 and all("rich=1" in line and "drawn=100" in line for line in costs), "costs measured, each scroll step drawn at once", "; ".join(costs))

    found = {m[0]: (float(m[1]), int(m[2]))
             for m in re.findall(r"fonts (\w+) rich=1 first_ms=([\d.]+) memory=(\d+)", read("fonts.txt"))}
    report("image" in found and "vera" in found, "fonts of the image and of Vera alone, both loaded")
    if "image" in found and "vera" in found:
        (ti, mi), (tv, mv) = found["image"], found["vera"]
        print(f"INFO substitutes: first object {ti:.0f} ms and {mi} bytes with the image's fonts, "
              f"{tv:.0f} ms and {mv} bytes with Vera alone")

    line = read("catfaults.log").strip().splitlines()[-1:] or [""]
    c = {k: int(x) for k, x in re.findall(r"(\w+)=(-?\d+)", line[0])}
    report(c and c["hits"] > 20 and c["recovered"] == c["hits"] and not c["wrong"],
           "a catalogue that failed for want of memory is read again: the next object has every font", line[0] or "missing")
    report(c and not c["repeated"] and c["retried"] <= c["hits"],
           "at most one try at the catalogue for one object, one more after a failure", f"{c.get('repeated')} objects with more, {c.get('retried')} later tries for {c.get('hits')} faults")
    report(c and c["gone"] == 1 and not c["blocks"] and not c["bytes"], "failed tries leave no memory behind",
           f"after the module is flushed: {c.get('blocks')} blocks, {c.get('bytes')} bytes")

    stress = read("stress.txt").splitlines()
    report(len(stress) == 5, "all repeated runs reported")
    for line in stress:
        m = re.match(r"(\S+) rounds=(\d+) lost=(-?\d+)", line)
        report(m and int(m[3]) < 65536, "repeated open and dispose", line)
    left = read("expunge.txt").splitlines()
    report(left == ["expunge markdown.datatype before=1 after=0 good=100"] * 3,
           "loaded by one program, expunged by another", "; ".join(left) or "missing")
    report((run / "multiview.png").exists(), "MultiView shows the document")

    # Substitutes from the fonts of the image: each script alone, with and without them.
    # cairo marks right-to-left text by design, so Hebrew is drawn in bidi only.
    for script, text, drawn in (("Greek", "Ελληνικά κείμενα", True), ("Cyrillic", "Русский текст", True),
                                ("Hebrew", "שלום עולם", run.name.endswith("bidi")), ("Arabic", "مرحبا بالعالم", False), ("Han", "漢字文本", False)):
        sample = run / f"script-{script}.md"
        sample.write_text(text + "\n", encoding="utf-8")
        def marks(catalog):
            env = dict(os.environ)
            if not catalog: env.pop("AMDT_FONT_CATALOG", None)
            return int(subprocess.run([tool, "missing", run / "fonts", sample, "560", "380"], check=True,
                                      capture_output=True, text=True, env=env).stdout)
        alone, with_them = marks(False), marks(True)
        if drawn:
            report(alone > 0 and with_them == 0, f"{script}: drawn with an installed font", f"marks {alone} -> {with_them}")
        else:
            print(f"INFO {script}: no installed font has it, marks {alone} -> {with_them}")

    check_keys(report, read("keys.log"), out, source, ftxt)
    print(f"{sum(results)}/{len(results)} view checks passed")
    return 0 if all(results) else 1


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "rich":
        sys.exit(make_rich(pathlib.Path(sys.argv[2])))
    if len(sys.argv) == 5 and sys.argv[1] == "checkrich":
        sys.exit(check_rich(pathlib.Path(sys.argv[2]), *sys.argv[3:]))
    if len(sys.argv) >= 4 and sys.argv[1] == "checkanswers":
        sys.exit(check_answers(pathlib.Path(sys.argv[2]), sys.argv[3:]))
    if len(sys.argv) >= 5 and sys.argv[1] == "checkdocuments":
        sys.exit(check_documents(pathlib.Path(sys.argv[2]), sys.argv[3], sys.argv[4:]))
    if len(sys.argv) == 3 and sys.argv[1] == "pictures":
        sys.exit(make_pictures(pathlib.Path(sys.argv[2])))
    if len(sys.argv) >= 4 and sys.argv[1] == "checkpictures":
        sys.exit(check_pictures(pathlib.Path(sys.argv[2]), sys.argv[3:]))
    if len(sys.argv) >= 4 and sys.argv[1] == "checksearch":
        sys.exit(check_search(pathlib.Path(sys.argv[2]), sys.argv[3:]))
    if len(sys.argv) >= 4 and sys.argv[1] == "checklinks":
        sys.exit(check_web(pathlib.Path(sys.argv[2]), sys.argv[3:]))
    if len(sys.argv) == 4 and sys.argv[1] == "checkdrawn":
        sys.exit(check_drawn(pathlib.Path(sys.argv[2]), sys.argv[3]))
    if len(sys.argv) == 3 and sys.argv[1] == "make":
        make(pathlib.Path(sys.argv[2]))
    elif len(sys.argv) == 6 and sys.argv[1] == "check":
        sys.exit(check(pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3]), *sys.argv[4:]))
    else:
        sys.exit(__doc__)

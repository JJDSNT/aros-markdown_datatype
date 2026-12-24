#!/usr/bin/env python3
"""X1 (docs/upstream-contributions.md): the Autodoc of TDTM_GETMARKED.

AROS's own gendoc.py makes the guide from the sources with the patches of
upstream/text-marked-text, and each section is compared with the comment.

usage: research/marked-text/autodoc.py
"""
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "upstream"))
import series  # noqa: E402

NAME = "text-marked-text"
TEXT = "workbench/classes/datatypes/text"
GENDOC = "workbench/locale/help/gendoc.py"
SECTIONS = ["NAME", "FUNCTION", "INPUTS", "RESULT", "NOTES", "SEE ALSO"]


def main():
    work = ROOT / "build/x1-autodoc"
    shutil.rmtree(work, ignore_errors=True)
    last = len(series.patches(NAME))

    def guide(count):
        """The guide after the first patches, as {section: text}, and the source."""
        files = work / str(count)
        files.mkdir(parents=True)
        archive = subprocess.run(["git", "-C", series.AROS, "archive", series.tree(NAME, count), TEXT, GENDOC],
                                 check=True, capture_output=True).stdout
        subprocess.run(["tar", "-x", "-C", files], input=archive, check=True)
        out = files / "guides"
        subprocess.run([sys.executable, files / GENDOC, files / TEXT, out], check=True)
        text = (out / "TDTM_GETMARKED.guide").read_text("ISO-8859-15")
        parts = re.split(r"^@\{B\}(.+)@\{UB\}\n", text.split("@TOC")[0], flags=re.M)
        return dict(zip((part.upper() for part in parts[1::2]), parts[2::2])), files

    failures = 0

    def check(what, good):
        nonlocal failures
        failures += not good
        print("ok  " if good else "FAIL", what)

    before, _ = guide(last - 1)
    check("without the correction gendoc.py misses INPUTS and RESULT", not {"INPUTS", "RESULT"} & before.keys())
    check("and takes what follows the comment into SEE ALSO", "into the open CHRS chunk" in before["SEE ALSO"])
    now, files = guide(last)
    source = (files / TEXT / "textclass.c").read_text("ISO-8859-15")
    comment = re.search(r"^/\*{6} text\.datatype/TDTM_GETMARKED \*+\n(.*?)^\*+/", source, re.M | re.S)[1]
    parts = re.split(r"^    ([A-Z][A-Z ]+)\n", comment, flags=re.M)
    check(f"the comment has the sections {', '.join(sorted(SECTIONS))}", sorted(parts[1::2]) == sorted(SECTIONS))
    check("the guide has the same", sorted(now) == sorted(SECTIONS))
    for name, text in zip(parts[1::2], parts[2::2]):
        same = [line.strip() for line in text.strip().splitlines()] == [line.strip() for line in now.get(name, "").strip().splitlines()]
        check(f"{name}: the guide has all of its text and nothing else", same)
    print("FAIL" if failures else "PASS")
    return failures != 0


if __name__ == "__main__":
    sys.exit(main())

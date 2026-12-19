#!/usr/bin/env python3
"""Compare host and AROS results of native/ports/run.sh."""
import pathlib
import re
import subprocess
import sys

work = pathlib.Path(sys.argv[1])
failed = 0


def text(path):
    return path.read_text(errors="replace").strip() if path.is_file() else None


def pixels(path):
    """Size and hash of the decoded pixels: PNG compression may differ."""
    r = subprocess.run(["identify", "-format", "%wx%h %#", str(path)], capture_output=True, text=True)
    return r.stdout if r.returncode == 0 and r.stdout else None


def free(path):
    """Free memory in the Total line of Avail."""
    m = re.search(r"^total\s+(.*)$", text(path) or "", re.I | re.M)
    n = [int(x.replace(",", "")) for x in re.findall(r"[\d,]+", m.group(1))] if m else []
    return n[0] if n else None


def clean(t):
    """Without what rightly differs: paths, times and memory figures."""
    t = re.sub(r"\S*[/:]([\w.-]+\.(?:png|txt|md))", r"\1", t or "")
    t = re.sub(r"\b\d+\.\d+s\b", "TIME", t)
    return re.sub(r"^memory: .*$", "memory", t, flags=re.M)


for group in sys.argv[2:]:
    host, aros = work / f"host-{group}", work / f"aros-{group}" / "upper" / "out"
    names = [l.split()[1] for l in (work / "list").read_text().splitlines() if l.split()[0] == group]
    if not names:
        print(f"FAIL {group}: no tests"); failed += 1
    if text(aros / "done.log") != "done":
        print(f"FAIL {group}: guest did not finish; see {work}/aros-{group}/serial.log"); failed += 1
    for name in names:
        a, h = text(aros / f"{name}.rc"), text(host / f"{name}.rc")
        same = all(clean(text(aros / f"{name}.{e}")) == clean(text(host / f"{name}.{e}")) for e in ("txt", "err"))
        if group in ("native", "unlocked"):
            h, same = "0", (text(aros / f"{name}.txt") or "").endswith("rendering passed")
        if group == "latency":
            h, same = "0", (text(aros / f"{name}.txt") or "").endswith("latency passed")
        lost = None
        before, after = free(aros / f"{name}.before"), free(aros / f"{name}.after")
        if before is not None and after is not None:
            lost = before - after
        note = f"memory change {lost}" if lost is not None else "memory change unknown"
        for line in re.findall(r"^(?:memory|tasks|alpha|rastport): .*$", text(aros / f"{name}.txt") or "", re.M):
            print("  aros", line)
        for line in re.findall(r"^memory: .*$", text(host / f"{name}.txt") or "", re.M):
            print("  host", line)
        if a == h == "0" and same:
            print(f"PASS {name} ({note}): {(text(aros / f'{name}.txt') or '').splitlines()[-1:]}")
        elif a == h == "77":
            print(f"SKIP {name}: skipped by the test itself on both")
        else:
            failed += 1
            print(f"FAIL {name}: rc host {h} aros {a}, same output {same} ({note}) "
                  f"{(text(aros / f'{name}.err') or '')[:300]}")
    for png in sorted(host.glob("*.png")):
        h, a = pixels(png), pixels(aros / png.name)
        ok = h is not None and h == a
        failed += not ok
        print(f"{'PASS' if ok else 'FAIL'} pixels {png.name}: {h if ok else (h, a)}")
print("all equal" if not failed else f"{failed} failed")
sys.exit(bool(failed))

"""Sum up the lines of trace.py: steps.py SERIAL.LOG KHZ FILE..."""
import re, statistics, sys

log, khz, files = open(sys.argv[1], errors="replace").read(), float(sys.argv[2]), sys.argv[3:]
# trace.py marks every new object; dtview cost makes two for each document
runs = re.split(r"TT new \d+ \d+", log)[1:]
for i in range(1, len(runs), 2):
    n = i // 2
    if n >= 2 * len(files):
        break
    steps = {}
    for name, took in re.findall(r"TT (\w+) \d{6,} (\d+)", runs[i]):
        steps.setdefault(name, []).append(int(took) * 1000 / khz)
    print("steps", "text" if n < len(files) else "rich", files[n % len(files)].split("/")[-1],
          " ".join("%s=%.2f(%d)" % (k, statistics.median(v), len(v)) for k, v in steps.items()
                   if k in ("layout", "rows", "viewlayout", "render", "draw")))

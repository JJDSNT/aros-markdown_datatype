#!/usr/bin/env python3
"""Which libraries a module can open, directly or through others.

usage: module_libraries.py MODULE IMAGE

A class is loaded by one process and expunged by another, so it must not open
a library with one base for each task: see native/libc.c. This follows the
library names found in the files, from the module on, through the system image.
It stops at the libraries that are open before any class is loaded: what those
open, and when, does not depend on this module.
A name is taken for an open, so this can report too much but not too little,
except for what is not in a file: libraries in the kernel (listed), and names
put together while running.
"""
import pathlib
import re
import sys

# "options pertaskbase" in the AROS sources (git grep in *.conf).
PER_TASK = {"posixc.library", "bz2.library", "jfif.library", "lzma.library", "png.library",
            "tiff.library", "usergroup.library", "z1.library", "zstd.library"}
SYSTEM = {"dos.library", "exec.library", "intuition.library", "graphics.library", "utility.library",
          "cybergraphics.library", "oop.library", "datatypes.library"}
# Not opened with the class: native/link.c opens, uses and closes it in one
# process, after a click. What it holds open is its own matter in every program.
IN_ONE_PROCESS = {"openurl.library"}
NAME = re.compile(rb"(?<![\w.])([a-z][\w-]*(?:\.[\w-]+)*\.(?:library|datatype))\0")

module, image = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
files = {p.name.lower(): p for d in ("Libs", "Classes/DataTypes") for p in (image / d).iterdir() if p.is_file()}
files[module.name.lower()] = module

came_from, todo, unseen = {module.name.lower(): None}, [module.name.lower()], set()
for name in todo:
    if name in SYSTEM or name in IN_ONE_PROCESS:
        continue
    if name not in files:
        unseen.add(name)
        continue
    for found in sorted({m.decode().lower() for m in NAME.findall(files[name].read_bytes())}):
        if found not in came_from:
            came_from[found] = name
            todo.append(found)


def path(name):
    return (path(came_from[name]) + " > " if came_from[name] else "") + name


direct = sorted(n for n, parent in came_from.items() if parent == module.name.lower())
print(f"{module.name} opens: {', '.join(direct)}")
print(f"through them: {', '.join(sorted(set(came_from) - set(direct) - {module.name.lower()})) or 'none'}")
print(f"part of the running system, not followed: {', '.join(sorted(SYSTEM & set(came_from)))}")
print(f"opened and closed by one process, not followed: {', '.join(sorted(IN_ONE_PROCESS & set(came_from))) or 'none'}")
print(f"in the kernel, not followed: {', '.join(sorted(unseen)) or 'none'}")
wrong = sorted(PER_TASK & set(came_from))
for name in wrong:
    print(f"PER TASK: {path(name)}")
sys.exit(1 if wrong else 0)

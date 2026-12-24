#!/usr/bin/env python3
"""The changes this project offers to AROS and contrib. The patches here are their
source; a branch in a fork is only a copy of them, and may be thrown away.

usage: upstream/series.py check [NAME]     apply each to its base; compare with a branch
                                           of the same name, if the clone has one
       upstream/series.py tree NAME [N]    the tree after the first N patches, for
                                           git archive, without touching any branch
The clones are ~/AROS and ~/aros-contrib-claude, or $AROS_REPO and $CONTRIB_REPO.
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
AROS = Path(os.environ.get("AROS_REPO", Path.home() / "AROS"))
CONTRIB = Path(os.environ.get("CONTRIB_REPO", Path.home() / "aros-contrib-claude"))
# name: clone, the commit of the official repository that the patches are for
SERIES = {
    "text-marked-text": (AROS, "8ccf1f68268d68287c432f438a67c98fde200d74"),
    "m68k-libgcc-atomics": (AROS, "8ccf1f68268d68287c432f438a67c98fde200d74"),
    "freetype2-alloc-failure": (AROS, "ac8f8469ba0c2a46f152dbffe4469bc22430d8a3"),
    "datatypes-errors": (AROS, "ac8f8469ba0c2a46f152dbffe4469bc22430d8a3"),
    "md4c": (CONTRIB, "b4fdff53058e5fd7c02c0b286bf881b3302c13fc"),
}


def patches(name):
    return sorted((HERE / name).glob("*.patch"))


def tree(name, count=None):
    """Made in an index of its own: neither the clone's files nor its branches change."""
    clone, base = SERIES[name]
    with tempfile.TemporaryDirectory() as directory:
        def git(*command):
            return subprocess.run(["git", "-C", clone, *command], check=True, capture_output=True, text=True,
                                  env={**os.environ, "GIT_INDEX_FILE": directory + "/index"}).stdout.strip()
        git("read-tree", base)
        for patch in patches(name)[:count]:
            git("apply", "--cached", "--whitespace=nowarn", patch)
        return git("write-tree")


def check(names):
    failures = 0
    for name in names:
        clone, _ = SERIES[name]
        try:
            made = tree(name)
        except subprocess.CalledProcessError as error:
            print(f"FAIL {name}: {error.stderr.strip()}")
            failures += 1
            continue
        branch = subprocess.run(["git", "-C", clone, "rev-parse", "-q", "--verify", name + "^{tree}"],
                                capture_output=True, text=True).stdout.strip()
        state = "no local branch" if not branch else "the local branch is the same" if branch == made else "THE LOCAL BRANCH DIFFERS"
        failures += bool(branch) and branch != made
        print(f"{'ok  ' if not branch or branch == made else 'FAIL'} {name}: {len(patches(name))} patches apply, {state}")
    return failures != 0


if __name__ == "__main__":
    if len(sys.argv) > 2 and sys.argv[1] == "tree":
        print(tree(sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else None))
    elif len(sys.argv) > 1 and sys.argv[1] == "check":
        sys.exit(check(sys.argv[2:] or SERIES))
    else:
        sys.exit(__doc__)

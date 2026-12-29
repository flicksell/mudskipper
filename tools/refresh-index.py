#!/usr/bin/env python3
"""Keeps index/, the copy of the library index in this repository, equal to a commit of the index.

  python3 tools/refresh-index.py [<commit>]   takes the copy from that commit (the newest by
                                              default) and writes the commit into INDEX_REF
  python3 tools/refresh-index.py --check      exits 1 unless the committed index/ is, byte for
                                              byte, that of the commit in INDEX_REF

The index is https://github.com/flicksell/mudskipper-index, where libraries are changed; only a
commit of its `main` counts, or, for a change of the two that goes together, of any branch with
--any-branch. The copy holds the libraries, what the index's builds measured, and the scripts that
read and build them.
"""

import argparse
import io
import shutil
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
INDEX = "https://github.com/flicksell/mudskipper-index"
REF = ROOT / "INDEX_REF"
COPY = "index"
PARTS = ("FORMAT", "libraries", "measured", "tools/library.py", "tools/corpus.py")


def git(folder, *args, check=True):
    done = subprocess.run(["git", "-C", str(folder), *args], stdout=subprocess.PIPE)
    if check and done.returncode:
        sys.exit(f"error: git {' '.join(args)} failed")
    return done


def text(folder, *args):
    return git(folder, *args).stdout.decode().strip()


def files(folder, tree, *parts):
    """Each file of a tree, by its path there, with its mode and hash."""
    lines = text(folder, "ls-tree", "-r", tree, "--", *parts).splitlines()
    return {path: about for about, path in (line.split("\t", 1) for line in lines)}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("commit", nargs="?", default="main")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--any-branch", action="store_true", help="take a commit of another branch of the index too")
    parser.add_argument("--from", dest="index", default=INDEX, metavar="<repository>")
    given = parser.parse_args()

    with tempfile.TemporaryDirectory() as folder:
        index = Path(folder) / "index.git"
        git(folder, "clone", "--quiet", "--bare", *([] if given.any_branch else ["--single-branch", "--branch", "main"]),
            given.index, str(index))
        wanted = REF.read_text(encoding="utf-8").strip() if given.check else given.commit
        commit = text(index, "rev-parse", "--verify", "--end-of-options", f"{wanted}^{{commit}}")
        if not given.any_branch and git(index, "merge-base", "--is-ancestor", commit, "main", check=False).returncode:
            sys.exit(f"error: {commit} is not a commit of the index's main")
        if given.check:
            theirs, ours = files(index, commit, *PARTS), files(ROOT, f"HEAD:{COPY}")
            different = sorted(p for p in theirs.keys() | ours.keys() if theirs.get(p) != ours.get(p))
            if different:
                print("\n".join(different))
                sys.exit(f"error: {len(different)} files of {COPY}/ differ from the index at {commit[:8]}. Libraries "
                         f"are changed in {INDEX}; then run python3 tools/refresh-index.py here")
            print(f"{COPY}/ is the index at {commit}")
            return
        # An index may have no FORMAT, which stands for 1.
        parts = [part for part in PARTS if text(index, "ls-tree", commit, "--", part)]
        archive = git(index, "archive", commit, *parts).stdout
        shutil.rmtree(ROOT / COPY, ignore_errors=True)
        with tarfile.open(fileobj=io.BytesIO(archive)) as packed:
            packed.extractall(ROOT / COPY, filter="data")
        REF.write_text(commit + "\n", encoding="utf-8", newline="\n")
        print(f"{COPY}/ is now the index at {commit}")


if __name__ == "__main__":
    main()

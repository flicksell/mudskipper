#!/usr/bin/env python3
"""Writes the tag of the newest published release into newest.txt on main, where the install scripts,
the Homebrew tap, the Scoop bucket and the index read it. GitHub's own "latest release" leaves
pre-releases out; this does not. Run by .github/workflows/newest.yml when a release is published or
taken back, and once a day. Needs gh, with a token that may write to the repository."""

import base64
import json
import re
import subprocess
import sys

REPOSITORY = "repos/flicksell/mudskipper"
FILE = f"{REPOSITORY}/contents/.github/release/newest.txt"


def newest(releases):
    """The highest version of the published ones, pre-releases among them; None without any. A draft
    is not published: nobody else can download from it."""
    versions = [found for release in releases if not release["draft"]
                for found in [re.fullmatch(r"v(\d+)\.(\d+)\.(\d+)", release["tag_name"])] if found]
    return max(versions, key=lambda found: [int(part) for part in found.groups()])[0] if versions else None


def api(*args):
    return json.loads(subprocess.run(["gh", "api", *args], check=True, stdout=subprocess.PIPE).stdout)


def main():
    tag = newest(api(f"{REPOSITORY}/releases?per_page=100"))
    if not tag:
        sys.exit("error: no release is published")
    there = api(f"{FILE}?ref=main")
    named = base64.b64decode(there["content"]).decode().strip()
    print(f"newest.txt names {named}, the newest published release is {tag}")
    if named != tag:
        content = base64.b64encode(f"{tag}\n".encode()).decode()
        api("--method", "PUT", FILE, "-f", "branch=main", "-f", f"sha={there['sha']}", "-f", f"content={content}",
            "-f", f"message=Name {tag[1:]} as the newest release")
        print("written")


if __name__ == "__main__":
    main()

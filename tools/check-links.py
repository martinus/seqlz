#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""check-links.py: every relative link and #anchor in the repository's Markdown files must resolve.

The docs link into each other by heading anchors, and renaming a heading breaks them without anything
else failing. Anchors are made as GitHub makes them: the heading lowercased, everything but letters,
digits, `_`, `-` and spaces dropped, spaces turned into `-`, and `-1`, `-2`, ... for repeated headings.
Links to a file of this repository on GitHub's main are checked against the file here. Links inside
code blocks and other http(s) links are not checked. A Markdown file above 500 KB fails too: GitHub shows
it as plain text, so no link to its headings works. Prints each problem, exits 1 if there is one. For
CI; needs git."""

import re
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
FENCE = re.compile(r"^```.*?^```", re.MULTILINE | re.DOTALL)
GITHUB = "https://github.com/martinus/seqlz/blob/main/"
MAX_BYTES = 500_000
LINK = re.compile(r"\]\(([^)\s]+)\)|<img src=\"([^\"]+)\"")


def anchors(path, cache={}):
    """the anchors of the headings of a Markdown file"""
    if path not in cache:
        found, seen = set(), {}
        for line in FENCE.sub("", path.read_text()).splitlines():
            m = re.match(r"#{1,6}\s+(.*)", line)
            if m:
                slug = re.sub(r"[^\w\- ]", "", m.group(1).strip().lower()).replace(" ", "-")
                n = seen.get(slug, 0)
                seen[slug] = n + 1
                found.add(slug if n == 0 else f"{slug}-{n}")
        cache[path] = found
    return cache[path]


def main():
    files = subprocess.run(["git", "ls-files", "*.md"], cwd=REPO, check=True, capture_output=True, text=True)
    broken = links = 0
    for name in files.stdout.split():
        # the book's Markdown links to the ids of the page docs/book/build.py makes of it, and build.py
        # checks those links against that page; its README is ordinary Markdown
        book = name.startswith("docs/book/") and name != "docs/book/README.md"
        md = REPO / name
        if md.stat().st_size > MAX_BYTES:
            print(f"{name}: {md.stat().st_size} bytes, GitHub does not render it")
            broken += 1
        for m in LINK.finditer(FENCE.sub("", md.read_text())):
            link = m.group(1) or m.group(2)
            base = md.parent
            if link.startswith(GITHUB):
                base, link = REPO, link.removeprefix(GITHUB)
            elif book or re.match(r"[a-z]+:", link):
                continue
            links += 1
            path, _, anchor = link.partition("#")
            target = (base / path).resolve() if path else md
            if not target.exists():
                print(f"{name}: {link}: no such file")
                broken += 1
            elif anchor and target.suffix == ".md" and anchor not in anchors(target):
                print(f"{name}: {link}: no such heading")
                broken += 1
    print(f"{links} links, {broken} problems")
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main())

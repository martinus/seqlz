#!/usr/bin/env python3
"""remap.py [<commit>] [--write]: the notes of the code brought up to the code of <commit>, HEAD if not given.

The book shows the code of one commit, "src" in book.json. This moves the blocks of code/*.md, and the
links to them, from that commit's lines to <commit>'s. The old and the new file are matched line by line
(difflib): a block starts where its first line went, or the nearest line that kept its text, and ends
before the next one, so the blocks still cover the file. --write changes the files and "src", without it
the changes are only printed.

A block whose lines changed is marked CHANGED: its note needs a look. What the topics say about the
code needs one too, and grep finds the names that are gone. Then build.py and lint.py.
"""
import difflib
import json
import pathlib
import re
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
args = [a for a in sys.argv[1:] if a != "--write"]
if len(args) > 1 or args and args[0].startswith("-"):
    sys.exit(__doc__)
write = "--write" in sys.argv


def git(*a):
    r = subprocess.run(["git", "-C", str(HERE), *a], capture_output=True, text=True)
    return r.stdout if r.returncode == 0 else None


old_rev = json.loads((HERE / "book.json").read_text())["src"]
new_rev = (git("rev-parse", "--verify", f"{args[0] if args else 'HEAD'}^{{commit}}") or "").strip()
if not new_rev:
    sys.exit(f"remap.py: no commit {args[0]}")

BLOCK = re.compile(r"^@@ (\d+)-(\d+)$")
moved = {}  # page of the code -> {first line of a block: its new one}
texts = {}  # file -> its new text

for notes in sorted(HERE.glob("code/*.md")):
    lines = notes.read_text().split("\n")
    path = lines[0].removeprefix("# ")
    old, new = git("show", f"{old_rev}:{path}"), git("show", f"{new_rev}:{path}")
    if new is None:
        print(f"{notes.name}: {path} is not in {new_rev[:7]}, move or remove the notes by hand")
        continue
    old, new = old.splitlines(), new.splitlines()
    to = {}  # old line -> new line, for the lines that kept their text
    for a, b, n in difflib.SequenceMatcher(None, old, new, autojunk=False).get_matching_blocks():
        to.update((a + k + 1, b + k + 1) for k in range(n))
    blocks = [(i, int(m[1]), int(m[2])) for i, line in enumerate(lines) if (m := BLOCK.match(line))]
    starts = [1]
    for _, a, _ in blocks[1:]:
        near = min(to, key=lambda c: (abs(c - a), c < a), default=a)
        starts.append(to.get(near, a) + a - near)
    for (i, a, b), na, nb in zip(blocks, starts, [s - 1 for s in starts[1:]] + [len(new)]):
        same = nb - na == b - a and all(to.get(k) == k - a + na for k in range(a, b + 1))
        if (na, nb) != (a, b) or not same:
            print(f"{notes.name}:{i + 1}: @@ {a}-{b} -> {na}-{nb}" +
                  ("" if same else "  CHANGED" if nb >= na else "  EMPTY, remove it"))
        lines[i] = f"@@ {na}-{nb}"
    moved[re.sub(r"\.[ch]\.md$", ".html", notes.name)] = dict(zip([a for _, a, _ in blocks], starts))
    texts[notes] = "\n".join(lines)

for f in [*HERE.glob("topics/*.md"), *HERE.glob("code/*.md")]:
    own = re.sub(r"\.[ch]\.md$", ".html", f.name)

    def link(m):
        return f"{m[1] or ''}#b{moved.get(m[1] or own, {}).get(int(m[2]), m[2])}"

    texts[f] = re.sub(r"([\w.-]+\.html)?#b(\d+)\b", link, texts.get(f) or f.read_text())

if write:
    for f, text in texts.items():
        f.write_text(text)
    book = HERE / "book.json"
    book.write_text(book.read_text().replace(old_rev, new_rev, 1))
    print(f"book.json: src {old_rev[:7]} -> {new_rev[:7]}")

---
paths:
  - "src/**"
  - "docs/book/**"
---

# The book ("How seqlz works", https://martin.ankerl.com/seqlz/)

- Before changing or simplifying `src/` code: grep `docs/book/code` and `docs/book/topics` for the
  function. They say why code is as it is; tell review subagents the same.
- The book describes the code of one commit, `"src"` in `docs/book/book.json`, and builds from it, not
  from the checkout. A `src/` change does not touch the book: no remap, no prose, CI `book` stays
  green. Update the book only when Martin asks for it, in a PR of its own (one pass for many changes
  is cheaper than one per change).
- Book update: on a branch whose code is committed, `docs/book/remap.py [<commit>]` (default `HEAD`)
  shows how the blocks of the notes move; `--write` moves them and `"src"`. Then reread the note of each
  block marked CHANGED, grep topics and notes for every name the changes removed or renamed, run
  `docs/book/build.py` and `lint.py`. `"src"` has to be a commit of `main`.
- Writing: `docs/book/STYLE.md` (Martin, 2 Jan 2027: the old book was too much text, nobody reads it).
  At most 800 words a topic, 60 a note, no fold-outs: to add something, take something out. Give
  subagents that file.
- Computed values are `{{key}}` from `docs/book/facts.c`.
- New or changed page, figure or animation: look at it with `docs/book/look.mjs <site> <out> [--step <n>]
  [--dark] [<page>...]`, the wide and the phone picture.

# How seqlz works

The sources of <https://martin.ankerl.com/seqlz/>: a start page, "seqlz in 10 minutes", 7 topics that
answer one question each, and the code of the kernel with a short note next to each block. CI builds it on
every pull request (job `book`) and publishes it from `main` (job `pages`).

```sh
pip install markdown pygments
docs/book/build.py                                   # writes docs/book/_site, open its index.html
docs/book/lint.py                                    # length, dashes, banned words, undated measurements
docs/book/look.mjs docs/book/_site <dir> [--dark]    # a picture of each page, wide and on a phone
```

The build takes a few seconds and needs a C compiler. It fails on a link that goes nowhere, on a `{{key}}` that
nothing computes, and on a line of code in no block. `look.mjs` needs Chrome and Node 22, and fails on an
error of a script and on a page that scrolls sideways.

| | |
| --- | --- |
| `book.json` | the topics and files in their order, the commit the book shows, and where the addresses of the old book lead |
| `topics/*.md` | the start page and the topics. The head of `build.py` lists what they can use besides Markdown |
| `code/*.md` | the notes of each file of `src/`, by lines |
| `figures/*.html` | pictures, plain HTML with the colours of `web/book.css` |
| `anim/` | animations: `<name>.js` on the frame `core.js`, and `<name>.c`, which prints their data with the real codec |
| `stepper/` | "Watch it run": `instrument.py` puts a hook in front of each statement of a copy of `decode_block()` or `seqlz_match_block()`, a C program runs it and prints what happened |
| `facts.c`, `pages.h`, `raw.h` | the numbers in the texts, `{{key}}`, computed with the real codec from pages that are made up |
| `web/` | the frame of a page, the style, and the script: search, theme, old addresses |

**The book shows the code of one commit**, `src` in `book.json`, and is built from that commit's tree. So a
change of the code can't break the book, and the book is brought up to date on purpose: `remap.py` prints
how the blocks move to the new code, with `--write` it moves them.

How to write for it: [STYLE.md](STYLE.md).

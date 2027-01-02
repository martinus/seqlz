#!/usr/bin/env python3
"""Builds the book: a start page, the topics and the code, as pages of their own, into a directory.

    docs/book/build.py [<dir>]      <dir> is docs/book/_site if not given

book.json says which topics and files of src/ there are, in which order, and the commit "src" whose
code the book shows. topics/*.md are Markdown with these additions, each on lines of its own:

  :::short, :::code ... :::
      the short answer at the top, and the links into the code at the end
  @figure <name>
      figures/<name>.html
  @anim <name> <caption>
      an animation, anim/<name>.js on anim/core.js. If anim/<name>.c exists, it is built with src/ and
      the JSON it prints is the animation's data
  {{key}}
      a value that facts.c computes, also in a figure and in the notes

code/<name>.md are the notes of a file of src/:

  # src/seqlz_decompress.c
  what the file is, shown above the code
  ## Copies
      a section of the file, in the map at the top
  @@ 7-30
  the note next to lines 7 to 30, or nothing

The blocks have to cover the file, in order, without gaps. The build fails on a link that goes nowhere.
"""
import atexit
import html
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

import markdown
from pygments.lexers import get_lexer_by_name
from pygments.token import Token

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parent.parent  # docs/book in the repository
GITHUB = "https://github.com/martinus/seqlz/blob"
if len(sys.argv) > 2 or sys.argv[1:] and sys.argv[1].startswith("-"):
    sys.exit(__doc__)
OUT = pathlib.Path(sys.argv[1] if sys.argv[1:] else HERE / "_site").resolve()
BOOK = json.loads((HERE / "book.json").read_text())

# The book shows the code of one commit, "src" in book.json, not the checkout's: a change of the code
# needs no change of the book until the book is brought up to date on purpose (remap.py). So the build
# runs again in that commit's tree, extracted to a temporary directory, with this docs/book over its
# own: the listings, the animations and the facts all see that commit's code. PINNED is set in that run.
PINNED = "SEQLZ_BOOK_COMMIT"
if PINNED not in os.environ:
    sha, date = subprocess.run(["git", "-C", str(REPO), "show", "-s", "--format=%H %cs", BOOK["src"]],
                               capture_output=True, text=True, check=True).stdout.split()
    with tempfile.TemporaryDirectory() as root:
        archive = subprocess.Popen(["git", "-C", str(REPO), "archive", sha], stdout=subprocess.PIPE)
        subprocess.run(["tar", "-x", "-C", root], stdin=archive.stdout, check=True)
        if archive.wait():
            sys.exit(f"git archive {sha} failed")
        book = pathlib.Path(root) / "docs" / "book"
        shutil.rmtree(book, ignore_errors=True)
        shutil.copytree(HERE, book, ignore=shutil.ignore_patterns("_site", "__pycache__"))
        r = subprocess.run([sys.executable, str(book / "build.py"), str(OUT)],
                           env={**os.environ, PINNED: sha, "SEQLZ_BOOK_DATE": date})
    sys.exit(r.returncode)
COMMIT, DATE = os.environ[PINNED], os.environ["SEQLZ_BOOK_DATE"]

ERRORS = []


def error(msg):
    ERRORS.append(msg)


# ---- the code, highlighted

# token type -> css class
CLASSES = [
    (Token.Comment.Preproc, "pp"),
    (Token.Comment.PreprocFile, "pp"),
    (Token.Comment, "cm"),
    (Token.Keyword.Type, "ty"),
    (Token.Keyword, "kw"),
    (Token.Name.Function, "fn"),
    (Token.Name.Builtin, "bi"),
    (Token.Literal.String, "st"),
    (Token.Literal.Number, "nu"),
]
TYPES = {"u8", "u16", "u32", "u64", "size_t", "bool", "uint8_t", "uint16_t",
         "uint32_t", "uint64_t"}


def css_class(tok, val):
    if tok in Token.Name and val in TYPES:
        return "ty"
    for t, c in CLASSES:
        if tok in t:
            return c
    return None


def highlight_lines(text):
    """list of html strings, one per line of text"""
    lines = [""]
    for tok, val in get_lexer_by_name("c", stripnl=False, ensurenl=False, tabsize=0).get_tokens(text):
        cls = css_class(tok, val)
        for i, part in enumerate(val.split("\n")):
            if i > 0:
                lines.append("")
            if part:
                esc = html.escape(part)
                lines[-1] += f'<span class="{cls}">{esc}</span>' if cls else esc
    return lines


def code_line(h, n, anchor):
    """line n, highlighted; one with nothing but a comment folds away while the comments are hidden"""
    cls = "line" if re.sub(r'<span class="cm">.*?</span>', "", h).strip() else "line cmline"
    if not anchor:
        return f'<span class="{cls}"><span class="ln" data-n="{n}"></span><span class="lc">{h}</span></span>'
    return (f'<span class="{cls}" id="L{n}"><a class="ln" href="#L{n}" data-n="{n}" aria-label="line {n}"></a>'
            f'<span class="lc">{h}</span></span>')


# ---- what the code computes, built with src/ and run

SRC_C = ("codes", "compress", "compress_literals", "decompress", "decompress_literals", "harness")


def tables_c():
    """seqlz_tables.c, the codec's tables, which tools/gen-tables/gen-tables.sh generates"""
    tmp = tempfile.mkdtemp()
    atexit.register(shutil.rmtree, tmp, True)
    subprocess.run([str(REPO / "tools" / "gen-tables" / "gen-tables.sh"), f"{tmp}/seqlz_tables.c"], check=True)
    return f"{tmp}/seqlz_tables.c"


def run_c(main, include_dirs=(), link=SRC_C):
    """main built with the codec of src/ and its tables, and run, its stdout. A file of src/ that main
    #includes, to reach its static functions, is not linked a second time. Variables start at 0: the
    step-throughs record theirs before the function first sets them."""
    text = main.read_text()
    srcs = [str(REPO / f"src/seqlz_{n}.c") for n in link if f'#include "seqlz_{n}.c"' not in text]
    srcs += [JOBS["tables"].result()] if link else []
    incs = [a for d in [*include_dirs, HERE, REPO / "src"] for a in ("-I", str(d))]
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run(["cc", "-O1", "-ftrivial-auto-var-init=zero", *incs, str(main), *srcs,
                        "-o", f"{tmp}/a"], check=True)
        r = subprocess.run([f"{tmp}/a"], capture_output=True, text=True)
        if r.returncode:
            sys.exit(f"{main.name} exited with {r.returncode}: {r.stderr.strip()}"
                     + "".join(f"\n  {line}" for line in r.stdout.strip().split("\n")[-3:]))
        return r.stdout


def substitute(text, where):
    """{{key}} replaced by the value of facts.c"""
    facts = JOBS["facts"].result()

    def one(m):
        if m.group(1) not in facts:
            sys.exit(f"{where}: unknown fact {m.group(0)}")
        return str(facts[m.group(1)])
    return re.sub(r"\{\{(.*?)\}\}", one, text)


# ---- figures: animations and step-throughs

# icons of the step-through's buttons, 24 x 24, drawn with the text colour
ICONS = {
    "first": '<path d="M6 5v14M18 6l-8 6 8 6z"/>',
    "prevseq": '<path d="M12 6l-7 6 7 6zM20 6l-7 6 7 6z"/>',
    "prev": '<path d="M15 6l-7 6 7 6"/>',
    "play": '<path class="i-play" d="M8 5l11 7-11 7z"/><path class="i-pause" d="M8 5v14M16 5v14"/>',
    "next": '<path d="M9 6l7 6-7 6"/>',
    "nextseq": '<path d="M4 6l7 6-7 6zM12 6l7 6-7 6z"/>',
}
STEP_BUTTONS = [("first", "To the start"), ("prevseq", "Previous sequence (shift + left)"),
                ("prev", "Step back (left)"), ("play", "Play or pause"), ("next", "Step (right)"),
                ("nextseq", "Next sequence (shift + right)")]


# what the figures of the page that is being written need there once: styles at the top, scripts at the end
CSS, JS = {}, {}
NOSCRIPT = "<noscript><p>Here is an animation, and it needs JavaScript.</p></noscript>"


def run_trace(kind):
    """the trace of the real function on the step-through's pages, and its first and last line"""
    k = STEPPERS[kind]
    with tempfile.TemporaryDirectory() as tmp:
        lines = subprocess.run([sys.executable, str(HERE / "stepper" / "instrument.py"), kind, str(REPO / k["src"]),
                                f"{tmp}/{k['copy']}"], capture_output=True, text=True, check=True).stdout.split()
        # the instrumented copy comes first on the include path; src/ files that would include it
        # instead of the original are not linked
        out = run_c(HERE / "stepper" / k["trace"], [tmp], k["link"])
    return out, int(lines[0]), int(lines[1])


STEPPERS = {
    "decode": {
        "src": "src/seqlz_decompress.c", "copy": "dec_inst.c", "trace": "trace.c",
        "link": ("codes", "compress", "compress_literals", "decompress_literals"),
        "pages": [("ab", "ab \u00d7 2048, {{ab.len}} bytes"), ("slab", "the start page\u2019s page, {{page.len}} bytes")],
        "label": "decode_block() step by step", "fn": "decode_block()", "js": "stepper.js",
        "seq": "a sequence",
    },
    "match": {
        "src": "src/seqlz_match.h", "copy": "seqlz_match.h", "trace": "trace_match.c", "link": (),
        "pages": [("pointers", "512 pointers"), ("slab", "the start page\u2019s page")],
        "label": "seqlz_match_block() step by step", "fn": "seqlz_match_block()", "js": "match.js",
        "seq": "a sequence",
    },
}


def decode_panes():
    return (f'<section><h4>The bit reader&rsquo;s 64 bits</h4><div class="st-bits"></div><div class="st-regline"></div></section>'
            f'<section><h4>The variables</h4><div class="st-vars"></div>'
            f'<div class="st-legend">nl, len and off are set further down in each sequence; before that the copy shows 0, '
            f'the real function has whatever was on the stack</div></section>'
            f'<section><h4>The compressed page</h4><div class="st-bytes"></div>'
            f'<div class="st-legend">header, <span class="b-lit">literals</span>, <span class="b-bits">the sequences&rsquo; bitstream</span>; '
            f'the outlined byte is the next one the bit reader loads</div></section>'
            f'<section><h4 class="st-lithead"></h4><div class="st-litbytes"></div></section>'
            f'<section><h4>What this sequence costs</h4><div class="st-cost"></div></section>'
            f'<section><h4>The page, 4096 bytes</h4><div class="st-page"><canvas width="384" height="384" aria-hidden="true"></canvas></div>'
            f'<div class="st-window"></div>'
            f'<div class="st-legend">written by a <span class="k-lit">literal</span> or a <span class="k-match">match</span>; '
            f'outlined: what this step writes, and in the colour of a match where it copies from</div></section>')


def render_stepper(kind):
    k = STEPPERS[kind]
    trace, a, b = JOBS[f"stepper {kind}"].result()
    rows = "".join(code_line(h, a + i, False) for i, h in
                   enumerate(highlight_lines("\n".join((REPO / k["src"]).read_text().split("\n")[a - 1:b]))))
    pages = "".join(f'<button type="button" data-page="{pid}" aria-pressed="false">{html.escape(substitute(t, k["js"]))}</button>'
                    for pid, t in k["pages"])
    buttons = "".join(f'<button type="button" class="icon" data-do="{b_}" title="{t}" aria-label="{t}">'
                      f'<svg viewBox="0 0 24 24" aria-hidden="true">{ICONS[b_]}</svg></button>' for b_, t in STEP_BUTTONS)
    CSS["stepper"] = (HERE / "stepper" / "stepper.css").read_text()
    JS["stepper"] = (HERE / "stepper" / "frame.js").read_text()
    JS[k["js"]] = (HERE / "stepper" / k["js"]).read_text()
    return (f'<figure class="stepper nocomments" id="stepper-{kind}" data-kind="{kind}" tabindex="-1" aria-label="{k["label"]}">'
            f'<div class="st-bar"><div class="st-pages" role="group" aria-label="Page">{pages}</div>'
            f'<button type="button" class="st-cm" aria-pressed="false" title="Show the comment lines of the code">comments</button>'
            f'<input type="range" class="st-scrub" min="0" value="0" aria-label="Step">'
            f'<span class="st-pos"></span>'
            f'<div class="st-ctl">{buttons}</div></div>'
            f'<p class="st-say" aria-live="polite"></p>'
            f'<div class="st-grid"><div class="st-code"><pre class="code"><code>{rows}</code></pre></div>'
            f'<div class="st-state">{decode_panes() if kind == "decode" else ""}</div></div>'
            f'<figcaption>A hook in front of each statement of the real function recorded this while the book was built. '
            f'The highlighted line is the one about to run. Left and right step, with shift a sequence.</figcaption>'
            f'</figure>{NOSCRIPT}<script type="application/json" id="stepper-{kind}-data">{trace}</script>')


def anim_data(name):
    """the JSON that anim/<name>.c prints, or None"""
    c = HERE / "anim" / f"{name}.c"
    return json.dumps(json.loads(run_c(c)), separators=(",", ":")) if c.exists() else None


def render_anim(name, caption):
    d = HERE / "anim"
    for part in ("core", name):
        CSS[f"anim-{part}"] = (d / f"{part}.css").read_text()
        JS[f"anim-{part}"] = (d / f"{part}.js").read_text()
    data = JOBS[f"anim {name}"].result()
    return (f'<figure class="anim" id="anim-{name}" data-anim="{name}" tabindex="-1">'
            f'<div class="an-bar"></div><p class="an-say" aria-live="polite"></p><div class="an-stage"></div>'
            f'<figcaption>{md(caption)[3:-4]}</figcaption></figure>{NOSCRIPT}'
            + (f'<script type="application/json" id="anim-{name}-data">{data}</script>' if data else ""))


# ---- text

def md(text):
    return markdown.markdown(text, extensions=["tables", "attr_list", "sane_lists"], output_format="html5")


ANIM = re.compile(r"^@anim (\w+) (.+)$", re.M)


def prose(text, where):
    """a topic's Markdown as HTML"""
    stash = []

    def keep(h):
        stash.append(h)
        return f"\n\nXSTASHX{len(stash) - 1}X\n\n"

    def box(m):
        head = {"short": "The short answer", "code": "In the code"}[m.group(1)]
        return keep(f'<aside class="{'links' if m.group(1) == 'code' else 'short'}"><p class="lead">{head}</p>{md(m.group(2))}</aside>')

    def figure(m):
        return keep(substitute((HERE / "figures" / f"{m.group(1)}.html").read_text(), f"figures/{m.group(1)}.html"))
    text = substitute(text, where)
    text = re.sub(r"^:::(short|code)\n([\s\S]*?)\n:::$", box, text, flags=re.M)
    text = re.sub(r"^@figure (\w+)$", figure, text, flags=re.M)
    text = ANIM.sub(lambda m: keep(render_anim(*m.groups())), text)
    if m := re.search(r"^(@|:::).*$", text, re.M):
        sys.exit(f"{where}: {m.group(0)}")
    return re.sub(r"<p>XSTASHX(\d+)X</p>", lambda m: stash[int(m.group(1))], md(text))


def plain(h):
    """the words of some HTML, for the search"""
    h = re.sub(r"<(script|style|svg|figure)\b[\s\S]*?</\1>", " ", h)
    return html.unescape(re.sub(r"\s+", " ", re.sub(r"<[^>]+>", "", h))).strip()


# ---- the code pages

def page_of(src):
    """the address of a file of src/: code/seqlz_match.html, code/linux-seqlz.html"""
    return "code/" + src.removeprefix("src/").replace("/", "-").rsplit(".", 1)[0] + ".html"


def parse_notes(text, where):
    """the file of src/, the text above the code, and the sections: (title, [(first, last, note)])"""
    head, *rest = re.split(r"^## (.+)\n", text, flags=re.M)
    src, _, intro = head.partition("\n")
    sections = []
    for title, body in zip(rest[::2], rest[1::2]):
        before, *blocks = re.split(r"^@@ (\d+)-(\d+)\n", body if body.endswith("\n") else body + "\n", flags=re.M)
        if before.strip() or not blocks:
            sys.exit(f"{where}: {title}: text before the first @@, or no @@")
        sections.append((title.strip(), [(int(a), int(b), t.strip()) for a, b, t in zip(blocks[::3], blocks[1::3], blocks[2::3])]))
    return src.removeprefix("# ").strip(), intro.strip(), sections


def code_page(src, notes, where, group):
    """the page of src with its notes, and what the search finds in it"""
    _, intro, sections = notes
    text = (REPO / src).read_text()
    lines, path, found = highlight_lines(text.rstrip("\n")), page_of(src), []
    nxt, cells, body = 1, [], []
    for title, blocks in sections:
        sid, arts = "s-" + re.sub(r"[^\w]+", "-", title.lower()).strip("-"), []
        for a, b, note in blocks:
            if a != nxt or not a <= b <= len(lines):
                sys.exit(f"{where}: @@ {a}-{b}: expected a block from line {nxt}, the file has {len(lines)}")
            nxt = b + 1
            h = md(note)
            if h:
                found.append([title, f"{path}#b{a}", src.removeprefix("src/"), plain(h)])
            code = "".join(code_line(lines[n - 1], n, True) for n in range(a, b + 1))
            arts.append(f'<article class="blk" id="b{a}"><pre class="code"><code>{code}</code></pre>'
                        f'<aside class="bnote">{f"<div>{h}</div>" if h else ""}</aside></article>')
        a, b = blocks[0][0], blocks[-1][1]
        cells.append(f'<a class="cell" href="#{sid}" style="flex-grow:{b - a + 1}"><b>{html.escape(title)}</b> <span>{a}&ndash;{b}</span></a>')
        body.append(f'<section><h2 id="{sid}">{html.escape(title)}</h2>{"".join(arts)}</section>')
    if nxt != len(lines) + 1:
        sys.exit(f"{where}: the blocks end at line {nxt - 1}, {src} has {len(lines)}")
    # a search for a function goes to the line that defines it
    for n, line in enumerate(text.split("\n"), 1):
        if m := re.match(r"#define (\w+)", line):
            found.append([m.group(1), f"{path}#L{n}", src.removeprefix("src/"), ""])
        elif (m := re.match(r"(?:[a-z]\w* \**)+\**([a-z]\w+)\(", line)) and not line.startswith("static_assert"):
            found.append([m.group(1) + "()", f"{path}#L{n}", src.removeprefix("src/"), ""])
    kind = next((k for k, v in STEPPERS.items() if v["src"] == src), None)
    run = (f'<section id="run" class="run"><h2>Watch it run</h2><p>The real <code>{STEPPERS[kind]["fn"]}</code>, one statement '
           f'at a time.</p>{render_stepper(kind)}</section>' if kind else "")
    return (f'<article class="codefile"><header class="codehead"><p class="kicker"><a href="../index.html#code">Code</a> / {group}</p>'
            f'<h1><code>{src.removeprefix("src/")}</code></h1><div class="codeintro">{md(intro)}</div>'
            f'<div class="codetools">' + ('<a class="btn" href="#run">Watch it run</a>' if kind else "")
            + f'<button type="button" class="btn cmbtn" aria-pressed="false">Hide the comments</button>'
            f'<a class="btn" href="{GITHUB}/{COMMIT}/{src}">GitHub</a></div></header>'
            f'<nav class="fmap" aria-label="Sections">{"".join(cells)}</nav>{"".join(body)}{run}</article>'), found


# ---- the pages

PAGES = {}  # address -> what was written there

def write_page(path, title, kind, body):
    frame = (HERE / "web" / "page.html").read_text()
    for k, v in {"TITLE": html.escape(title), "UP": "../" * path.count("/"), "KIND": kind, "COMMIT": f"{COMMIT[:7]}, {DATE}",
                 "CSS": "".join(f"<style>{c}</style>" for c in CSS.values()),
                 "JS": "".join(f"<script>{j}</script>" for j in JS.values()), "BODY": body}.items():
        frame = frame.replace("{{" + k + "}}", v)
    CSS.clear()
    JS.clear()
    (OUT / path).write_text(frame)
    PAGES[path] = frame


def sections_of(path, title, body):
    """what the search finds in a topic: its title and its sections, each with its text"""
    found = []
    for part in re.split(r"(?=<h2\b)", body):
        m = re.match(r'<h2 id="([^"]+)">(.*?)</h2>', part, re.S)
        if part.startswith("<h2") and not m:
            sys.exit(f"{path}: a section without an id: {part[:60]}")
        found.append([plain(m.group(2)), f"{path}#{m.group(1)}", title, plain(part[m.end():])[:1500]] if m else [title, path, "", plain(part)[:1500]])
    return found


def check_links():
    texts = {p: re.sub(r"<script[\s\S]*?</script>", "", t) for p, t in PAGES.items()}
    ids = {p: re.findall(r' id="([^"]+)"', t) for p, t in texts.items()}
    for p, text in texts.items():
        for twice in {i for i in ids[p] if ids[p].count(i) > 1}:
            error(f"{p}: id {twice} twice")
        for href in re.findall(r'href="([^"]+)"', text):
            if re.match(r"https?:|data:", href):
                continue
            file, _, frag = href.partition("#")
            to = os.path.normpath(os.path.join(os.path.dirname(p), file)) if file else p
            if (to not in ids and to != "book.css") or frag and frag not in ids.get(to, []):
                error(f"{p}: link to {href}, which is not there")
    # where the old addresses go, see book.js
    for old, to in BOOK["moved"].items():
        file, _, frag = to.partition("#")
        if file not in ids or frag and frag not in ids[file]:
            error(f"book.json: moved {old}: no {to}")


def build():
    # all C programs at once: each compiles src/ again. The others wait for the tables, so these come first
    pool = ThreadPoolExecutor()
    JOBS["tables"] = pool.submit(tables_c)
    JOBS["facts"] = pool.submit(lambda: json.loads(run_c(HERE / "facts.c")))

    notes = {f: parse_notes(substitute(f.read_text(), f"code/{f.name}"), f"code/{f.name}") for f in sorted((HERE / "code").glob("*.md"))}
    by_src = {n[0]: f for f, n in notes.items()}
    listed = [f"src/{f}" for g in BOOK["code"] for f, _ in g["files"]]
    if sorted(listed) != sorted(by_src):
        sys.exit(f"book.json's code and code/*.md differ: {sorted(set(listed) ^ set(by_src))}")
    topics = [{"file": "index.md", "title": "seqlz in 10 minutes"}, *BOOK["topics"]]
    texts = {t["file"]: (HERE / "topics" / t["file"]).read_text() for t in topics}
    if extra := {f.name for f in (HERE / "topics").glob("*.md")} - set(texts):
        sys.exit(f"topics/ has files that book.json does not: {sorted(extra)}")

    for name in {m.group(1) for t in texts.values() for m in ANIM.finditer(t)}:
        JOBS[f"anim {name}"] = pool.submit(anim_data, name)
    for kind in STEPPERS:
        JOBS[f"stepper {kind}"] = pool.submit(run_trace, kind)

    (OUT / "code").mkdir(parents=True, exist_ok=True)
    index = []
    for k, t in enumerate(topics):
        path = t["file"].removesuffix(".md") + ".html"
        body = prose(texts[t["file"]], f"topics/{t['file']}")
        index += sections_of(path, t["title"], body)
        if k == 0:
            kicker = t["title"]
            body += ('<h2 id="topics">Go deeper</h2><p>Each of these answers one question, in about 5 minutes. They need no order.</p><ul class="topics">'
                     + "".join(f'<li><a href="{x["file"].removesuffix(".md")}.html"><strong>{html.escape(x["title"])}</strong>'
                               f'<small>{html.escape(x["about"])}</small></a></li>' for x in topics[1:])
                     + '</ul><h2 id="code">The code</h2><p>All of the code that goes into the kernel, with a short note next to each block. To look '
                     'things up.</p><div class="files">'
                     + "".join(f'<div><h3>{html.escape(g["group"])}</h3><ul>'
                               + "".join(f'<li><a href="{page_of(f"src/{f}")}"><code>{f}</code></a><small>{html.escape(what)}</small></li>'
                                         for f, what in g["files"]) + "</ul></div>" for g in BOOK["code"])
                     + f'</div><script>window.BOOK_MOVED = {json.dumps(BOOK["moved"])};</script>')
        else:
            kicker = '<a href="index.html#topics">Topics</a>'
            to, title = (topics[k + 1]["file"].removesuffix(".md") + ".html", topics[k + 1]["title"]) if k + 1 < len(topics) \
                else ("index.html#code", "The code")
            body += f'<nav class="next"><a href="{to}"><small>Next</small><strong>{html.escape(title)}</strong></a></nav>'
        write_page(path, t["title"], "topic" if k else "start",
                   f'<article class="text"><p class="kicker">{kicker}</p>{body}</article>')
    for g in BOOK["code"]:
        for f, _ in g["files"]:
            src = f"src/{f}"
            body, found = code_page(src, notes[by_src[src]], f"code/{by_src[src].name}", g["group"])
            index += found
            write_page(page_of(src), f, "code", body)
    (OUT / "search.js").write_text("window.BOOK_INDEX=" + json.dumps(index, ensure_ascii=False) + ";")
    for f in ("book.css", "book.js"):
        shutil.copy(HERE / "web" / f, OUT / f)
    # until October 2026 each file had a page annotated/<file>.html: the start page knows where it is now
    (OUT / "annotated").mkdir(exist_ok=True)
    for name in BOOK["annotated"]:
        fid = "f-" + name.replace(".", "-")
        (OUT / "annotated" / f"{name}.html").write_text(
            '<!doctype html>\n<meta charset="utf-8">\n<title>seqlz</title>\n'
            f'<script>location.replace("../index.html#{fid}-" + location.hash.slice(1));</script>\n'
            f'<p>This page is <a href="../index.html#{fid}">here</a> now.</p>\n')
    check_links()


JOBS = {}
build()
for e in ERRORS:
    print(f"error: {e}")
print(f"wrote {len(PAGES)} pages to {OUT}")
sys.exit(1 if ERRORS else 0)

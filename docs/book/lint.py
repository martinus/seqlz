#!/usr/bin/env python3
"""lint.py: what STYLE.md says about the texts, as far as a program can see it: their length, dashes and
banned words, and measurements without a date or a link. Exits 1 on a hit."""
import pathlib
import re
import sys

HERE = pathlib.Path(__file__).resolve().parent
TOPIC_WORDS = 800
NOTE_WORDS = 60
BANNED = (r"\b(delve|leverage|meticulous(ly)?|seamless(ly)?|nuanced|myriad|testament|load-bearing|utili[sz]e|facilitate"
          r"|for example|for instance|let's|let us|dive|journey|under the hood|magic|blazing|elegant(ly)?|clever(ly)?"
          r"|worth noting)\b|[—–]")
# a measured number goes stale when the code changes, so its paragraph says when or where it was measured
UNITS = r"\d[\d.,]*\s?(µs|bytes per page|% (smaller|larger|faster|slower|less|more|longer))"
DATED = (r"\]\(|\b\d{1,2}(st|nd|rd|th) (January|February|March|April|May|June|July|August|September|October|November"
         r"|December)\b")
found = 0


def hit(path, text, what):
    global found
    found += 1
    print(f"{path.relative_to(HERE)}: {what}: {' '.join(text.split())[:100]}")


def words(text):
    """the words a reader sees: no directives, no link targets, no HTML"""
    text = re.sub(r"^(@|:::).*$|\]\([^)]*\)|<[^>]*>|\{#[\w-]+\}", " ", text, flags=re.M)
    return len(re.findall(r"[\w{]\S*", text))


for path in sorted(HERE.glob("topics/*.md")) + sorted(HERE.glob("code/*.md")):
    text = path.read_text()
    if path.parent.name == "topics" and words(text) > TOPIC_WORDS:
        hit(path, text, f"{words(text)} words, more than {TOPIC_WORDS}")
    for note in re.split(r"^(?:@@|##) .*$", text, flags=re.M)[1:] if path.parent.name == "code" else []:
        if words(note) > NOTE_WORDS:
            hit(path, note, f"a note of {words(note)} words, more than {NOTE_WORDS}")
    for para in re.split(r"\n\s*\n", text):
        prose = " ".join(re.sub(r"`[^`]*`", "", para).split())
        for m in re.finditer(BANNED, prose, re.I):
            hit(path, prose[max(0, m.start() - 40):], repr(m.group(0)))
        if re.search(UNITS, prose) and not re.search(DATED, prose):
            hit(path, para, "a measurement without a date or a link")
for path in [*sorted(HERE.glob("figures/*.html")), HERE / "book.json"]:
    for m in re.finditer(BANNED, text := re.sub(r"<[^>]*>", " ", path.read_text()), re.I):
        hit(path, text[max(0, m.start() - 40):], repr(m.group(0)))
sys.exit(1 if found else 0)

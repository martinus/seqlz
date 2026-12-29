#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""search.py <source tree> <processes> <MB per process> <queries per process>: a small search server. Each process
has a full text index of its own part of the source, with the text, in its memory, and answers queries of two words.
A word is taken from a random line of the text, so frequent words are asked for more often, and the queries go all
over the index. The seeds are fixed. Started by init.sh: writes /tmp/ready once all have their index, and starts the
queries once /tmp/go is there. Prints the times per query as a LATENCY line."""
import multiprocessing as mp
import os
import random
import re
import sqlite3
import sys
import time

tree, procs, mb, queries = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
WORD = re.compile(r"[a-z_]{4,}")


def files():
    for d, dirs, names in os.walk(tree):
        dirs.sort()
        for n in sorted(names):
            if n.endswith((".c", ".rst", ".S")):
                yield os.path.join(d, n)


def serve(k, paths, ready, start, out):
    db = sqlite3.connect(":memory:")
    db.execute("CREATE VIRTUAL TABLE t USING fts5(path, body)")
    size = rows = 0
    for p in paths:
        with open(p, errors="replace") as f:
            lines = f.read().split("\n")
        # 40 lines a document, what a hit would show
        for i in range(0, len(lines), 40):
            body = "\n".join(lines[i:i + 40])
            db.execute("INSERT INTO t VALUES (?, ?)", (p, body))
            size += len(body)
            rows += 1
        if size > mb * 1000000:
            break
    db.commit()
    rnd = random.Random(k)
    ready.wait()
    start.wait()
    times = []
    found = 0
    while len(times) < queries:
        t = time.perf_counter()
        words = WORD.findall(db.execute("SELECT body FROM t WHERE rowid = ?", (rnd.randint(1, rows),)).fetchone()[0].lower())
        if len(words) < 2:
            continue
        a, b = rnd.sample(words, 2)
        found += len(db.execute("SELECT path, snippet(t, 1, '', '', '', 8) FROM t WHERE t MATCH ? LIMIT 20", (f'"{a}" "{b}"',)).fetchall())
        times.append(time.perf_counter() - t)
    out.put((times, found, size))


if __name__ == "__main__":
    mp.set_start_method("fork")
    all_files = list(files())
    random.Random(1).shuffle(all_files)
    ready, start, out = mp.Barrier(procs + 1), mp.Event(), mp.Queue()
    ps = [mp.Process(target=serve, args=(k, all_files[k::procs], ready, start, out)) for k in range(procs)]
    for p in ps:
        p.start()
    ready.wait()
    open("/tmp/ready", "w").close()
    while not os.path.exists("/tmp/go"):
        time.sleep(0.01)
    start.set()
    res = [out.get() for _ in ps]
    for p in ps:
        p.join()
    t = sorted(x for r in res for x in r[0])
    q = lambda f: int(t[int(f * (len(t) - 1))] * 1e6)
    print("LATENCY", "p50_us", q(0.5), "p95_us", q(0.95), "max_us", q(1), "found", sum(r[1] for r in res), "bytes", sum(r[2] for r in res))
    sys.exit(any(p.exitcode for p in ps))

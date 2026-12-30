#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""corpus.py <base>...: <base>.tsv for the harness from <base>.pages and <base>.info, which run.sh of
../../phone-apps/ writes with an algorithm cap-<codec>. The pages are put in the order in which the codec got
them. comm is the thread that asked for the page, pid the number of the call, address the size the codec on the
phone gave it, mapping k for kswapd, f for the app in front and the system, b for the rest."""
import sys
from pathlib import Path

import numpy as np

for base in sys.argv[1:]:
    pages = np.fromfile(base + ".pages", dtype=np.uint8).reshape(-1, 4096)
    info = [line.split("\t", 3) for line in Path(base + ".info").read_text(errors="replace").splitlines()]
    assert len(info) == len(pages), f"{base}: {len(pages)} pages, {len(info)} lines"
    order = sorted(range(len(info)), key=lambda i: int(info[i][0]))
    pages[order].tofile(base + ".pages")
    Path(base + ".info").write_text("".join("\t".join(info[i]) + "\n" for i in order))
    with open(base + ".tsv", "w") as out:
        print("# page_size=4096", file=out)
        print("page\tpid\tcomm\taddress\tzero_bytes\tsame_filled\tfill_value\tentropy\tmapping", file=out)
        for n, i in enumerate(order):
            call, size, who, name = info[i]
            hist = np.bincount(pages[i], minlength=256)
            p = hist[hist > 0] / 4096
            words = pages[i].view("<u8")
            same = int((words == words[0]).all())
            name = "".join(c if c.isalnum() or c in "-_.:" else "_" for c in name)
            print(n, call, name, size, hist[0], same, f"{int(words[0]) if same else 0:016x}", f"{abs(float(-(p * np.log2(p)).sum())):.4f}", who, sep="\t", file=out)
    calls = max(int(x[0]) for x in info)
    print(f"{base}: {len(info)} pages of {calls} calls, {np.mean([int(x[1]) for x in info]):.1f} bytes on average on the phone")

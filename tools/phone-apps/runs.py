"""Which runs of run.sh count, for analyze.py, perlaunch.py and nbr.py."""
from pathlib import Path


def counted(run):
    """Not where Android's limit on cached processes was set back to 32 after round 1, which kills by
    count, or where a launch hung: both gave cold launches that had nothing to do with the codec.
    swapbench.sh writes both to limit.txt. run.sh repeats such a run once and keeps the first try as
    *-spoiled."""
    limit = Path(run) / "limit.txt"
    events = [x.split() for x in limit.read_text().splitlines()] if limit.exists() else []
    return not Path(run).name.endswith("-spoiled") and not any(
        e[-1] == "hung" or (e[-1] == "reset" and int(e[0]) > 1) for e in events
    )

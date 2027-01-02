# The pull request loop

If the harness has its own pull request tools (create, watch, merge, CI logs), use them instead of the
`gh` commands here; the checks stay the same.

1. State: `gh pr view <n> --json state` before every push to a PR's branch. If it is merged, take a
   new branch from `origin/main`.
2. Commit and push: `git add` by file name, never `-A`; `git show --stat HEAD` must show every file you
   meant and nothing else. Use a branch name no PR had before, else `gh pr view <branch>` shows the old
   one.
3. Create: title `<area>: <what>`, body from a file in Martin's voice: what, why, numbers with hardware
   and compiler (copied from the log, not from memory), the tests and the mutation that proved them,
   what was not run and why.
4. Watch without a polling loop: the harness's watch, or `gh pr checks <n> --watch --interval 30` in the
   background. `ci-ok` is required. ClusterFuzzLite's `fuzz (address)` is not part of it: read it too
   when the codec changed.
5. Red: `gh run view <run id> --log-failed`. Re-run a job only if it died before its own steps ran, and
   only once.
6. Merge, with Martin's word and every check of the head passed:
   `gh pr merge <n> --merge --match-head-commit $(git rev-parse HEAD)`. Refused means the head is not
   the one CI checked: read its checks, never force.
7. Issues: `Closes #N` only for one the PR finishes. GitHub finds the keyword before a number anywhere,
   quotes included. For a part, write "Does item 2 of #N" and rewrite the issue's body to what is left.
8. Afterwards: `git switch main`, `git fetch -q origin main`, `git merge --ff-only origin/main`, remove
   the branch and its worktree (`gra -y done <name>`). If a removal is refused, do not retry: name what
   is left in the report.

# Reflect, and land what is clear

Answer from what happened in this session, not from opinion. List what cost time or went wrong:

- a command that was refused or retried, a red CI run, a measurement that had to run again
- a question Martin answered twice, or a correction by Martin
- a fact that was in none of the instruction files, so a whole file was read for it
- a rule that was not read when it was needed, was wrong or stale, or cost reading and saved nothing
- a script written from nothing that `tools/` could hold

For each, the change that stops it: a bullet in CLAUDE.md, a `.claude/rules/` file or
`docs/measuring.md`, a step in a skill, or a script in `tools/`. Removing counts as much as adding.
Put it into the repository, because memory stays on one machine.

Land the clear ones in one PR, merged when green. Clear means: one reading, evidence from this
session, and it touches only the files named above. Ask about the rest (two or three options, one
recommended), always for anything that bends the goal. A bug found in the codec is an issue.

If nothing went wrong, say so in one line and open no PR.

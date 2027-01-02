# How to write for the book

Until January 2027 the book explained every line of `src/`, and that was too much to read. So:

- **The reader has 5 minutes and one question.** They know C, but no compressor and no kernel. A topic
  answers the question of its title, and the short answer is at its top.
- **Few words.** A topic has at most 800 words, a note at most 60, mostly 1 to 3 sentences. `lint.py`
  checks this. Something new goes in by taking something else out.
- **The reason, not the code.** What the code says, or its comment, is not said again. Worth saying: what
  would go wrong without it, and why the obvious way is not used. A block that needs no note has none.
- **A picture where it is shorter than the text.** One per topic is enough, and an animation only for
  something that moves.
- **No details "for completeness".** Every measurement is in
  [explored-designs.md](../explored-designs.md), every rule of the format in [format.md](../format.md).
  Link there. No history.
- **No fold-outs, no introductions, no summaries at the end.** What is not worth showing goes away.

## Words

- In the topics: new byte, copy, distance. The start page says once that the code calls them literal, match and
  offset, and only the notes of the code use those words.
- In pictures, new bytes are ochre (`--mark`) and copies teal (`--accent`), and nothing else has these colours
  next to them.
- Short sentences, plain words. "you" for the reader, "I" for what Martin did or measured.
- No dashes, no "for example" (`e.g.`), no hype, no claim without what it was measured on. The limitation
  comes last. `lint.py` has the list of banned words.

## Numbers

- A value that the code computes is never typed: `{{key}}` from `facts.c`.
- A measured number has a link to its measurement, and is there only if its size is the point.
- Only pages that are made up. A page of a real machine has keys and passwords in it.

# src/seqlz_decompress_literals.c

Reads the new bytes of a page from [8 streams](../new-bytes.html#streams) into a buffer, before the first copy. The main part is [the loop over full
rounds](#b180).

## One stream

@@ 1-28
After 8 bytes are loaded, there are enough bits for 5 codes, whatever they are.
@@ 29-51
Near the end of the page a load of 8 bytes would go too far. Here it goes byte by byte, and behind the end it reads zeros. `__cold` keeps it out of
the way of the fast code.
@@ 52-74
Each stream needs a position and a count of the used bits. With 8 streams these are more than the registers x86-64 has. So the count is hidden in the bits: a 1
at the bottom moves up with them, and its position is the count. `zstd` does this too.
@@ 75-86
@@ 87-102
One lookup gives the byte and the length of its code.
@@ 103-116
Writes the length to memory as well, one place too early, where the next byte overwrites it. This saves a shift for each byte.
@@ 117-132
Each stream has to [end exactly](../safe.html#end) where the next one starts.

## All 8

@@ 133-156
@@ 157-179
Here everything comes from the page, and might be wrong. So each size is checked before it is used.
@@ 180-203
It calculates before how many rounds are safe, and then none of them has to ask.
@@ 204-231
On the way it also [asks for the tables](../fast-reads.html#memory) that are needed for the copies later. A few at a time, because a small core can only wait for a few things at
once.
@@ 232-250
@@ 251-273
The last few. All streams make the same steps, also if there is nothing left for some of them. What these write is garbage, and lands behind the end.
@@ 274-290
What is behind the end is cleared. Otherwise a program could see bytes of an earlier page there, e.g. in
a damaged one.

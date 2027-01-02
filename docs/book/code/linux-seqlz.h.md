# src/linux/seqlz.h

All that the rest of the kernel sees of seqlz: two functions and the memory they need.

## The interface

@@ 1-27
Made for [zram's rules](../zram.html#cpu): one page at a time, and 8 KiB of memory per CPU at most for each of the two.
@@ 28-43
It never fails. For zram a failure would be a write error.
@@ 44-70
[Safe for any input](../safe.html). The page may even be changed by somebody else while it is read.

/* The rules of format.md transcribed one by one, bit by bit and slow, sharing nothing with
 * src/cr_decode.c: codes are built here from the lengths. ref_init() first. Returns 0 or -1. */
#include <stddef.h>
void ref_init(void);
int ref_decode(const unsigned char *src, size_t len, unsigned char *out, unsigned P);

/* code of a symbol, for the test's writer; table 0 to 7 literals, 8 TOK, 9 VAL; 0 bits: no code */
unsigned ref_code(int table, unsigned symbol, unsigned *bits);

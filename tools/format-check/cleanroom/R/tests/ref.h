#ifndef REF_H
#define REF_H

#include <stddef.h>

/* The code of one symbol: its lowest len bits, the highest of them first. */
struct code {
    unsigned bits, len;
};

extern struct code tok_code[3073];
extern struct code val_code[26];
extern struct code lit_code[8][256];

/* Reads tables/ (relative to the current directory) and builds the codes. */
void ref_init(void);

/* The slow decoder, same contract as cr_decode(). */
int ref_decode(const unsigned char *src, size_t len, unsigned char *out, unsigned int p);

#endif

CFLAGS = -std=c11 -O2 -Wall -Wextra -pedantic

all: cr-gen cr-test

cr-gen: cr-gen.c cr_write.c cr_check.c cr_write.h cr_check.h cr_tables.h
	$(CC) $(CFLAGS) -o $@ cr-gen.c cr_write.c cr_check.c

cr-test: cr-test.c cr_write.c cr_check.c cr_write.h cr_check.h cr_tables.h
	$(CC) $(CFLAGS) -o $@ cr-test.c cr_write.c cr_check.c

test: cr-test
	./cr-test

clean:
	rm -f cr-gen cr-test

.PHONY: all test clean

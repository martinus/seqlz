CC = gcc
CLANG = clang
WARN = -std=c11 -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion -Werror
SAN = -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all
SRC = cr_decode.c tests/ref.c
DEPS = $(SRC) cr_decode.h seqlz_tables.h tests/ref.h

all: build/cr_decode.o

seqlz_tables.h: gen_tables.py seqlz.rst tables/TOK.bin tables/VAL.bin tables/LIT.bin
	python3 -I gen_tables.py

build:
	mkdir -p build

build/cr_decode.o: cr_decode.c cr_decode.h seqlz_tables.h | build
	$(CC) $(WARN) -O2 -c -o $@ cr_decode.c

build/test: tests/test.c $(DEPS) | build
	$(CC) $(WARN) $(SAN) -o $@ tests/test.c $(SRC)

build/test-msan: tests/test.c $(DEPS) | build
	$(CLANG) $(WARN) -g -O1 -fsanitize=memory -fno-sanitize-recover=all -o $@ tests/test.c $(SRC)

build/fuzz: tests/fuzz.c $(DEPS) | build
	$(CLANG) $(WARN) $(SAN) -fsanitize=fuzzer -o $@ tests/fuzz.c $(SRC)

# The tests, with AddressSanitizer and UndefinedBehaviorSanitizer.
test: build/test build/cr_decode.o
	./build/test

# The same tests with MemorySanitizer (needs clang).
msan: build/test-msan
	./build/test-msan

# Fuzzing against the reference decoder (needs clang).
FUZZ_TIME = 60
fuzz: build/fuzz build/test
	mkdir -p build/corpus
	./build/test --seeds build/corpus
	./build/fuzz -max_len=40000 -max_total_time=$(FUZZ_TIME) build/corpus

clean:
	rm -rf build

.PHONY: all test msan fuzz clean

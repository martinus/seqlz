# make test: builds and runs all tests, without and with the sanitizers (clang). make fuzz: libFuzzer.
CLANG = clang
CFLAGS = -std=c11 -pedantic -Wall -Wextra -Werror -O2 -g
SRC = src/cr_decode.c tests/ref.c
GEN = src/decode_tables.h tests/lengths.h
DEP = $(GEN) src/cr_decode.h tests/ref.h Makefile
ASAN = -fsanitize=address,undefined -fno-sanitize-recover=all
MSAN = -fsanitize=memory -fno-sanitize-recover=all
SECONDS = 50
JOBS = 14
BIN = build/test build/test-asan build/test-msan
GROUPS = examples header streams offsets limits endings deltas
SHARDS = 0 1 2 3
ARGS = $(foreach g,lengths tokens,$(foreach p,14 12,$(foreach s,$(SHARDS),$(g),$(p),$(s),4))) \
       $(GROUPS:=,12) $(GROUPS:=,14) random,3000,1 random,3000,2 random,3000,3 random,3000,4 \
       random,3000,5 random,3000,6
PARTS = $(addprefix run-test-msan/,$(ARGS)) $(addprefix run-test-asan/,$(ARGS)) $(addprefix run-test/,$(ARGS))
comma = ,

# The parts that do not depend on each other run side by side, the speed alone after them.
# MemorySanitizer makes each memory access a lot slower: there only the mixed blocks have to be fast.
test:
	@$(MAKE) --no-print-directory -j$(JOBS) parts
	@build/test speed
	@build/test-asan speed
	@build/test-msan speed slow_ok
	@echo all tests passed
parts: $(PARTS)
$(PARTS): $(BIN)
	@build/$(subst /, ,$(subst $(comma), ,$(@:run-%=%)))

$(GEN) &: tools/gen_tables.py format.md $(wildcard tables/*.bin)
	python3 tools/gen_tables.py format.md tables src/decode_tables.h tests/lengths.h

build/test: $(SRC) tests/test.c $(DEP)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SRC) tests/test.c -o $@
build/test-asan: $(SRC) tests/test.c $(DEP)
	@mkdir -p build
	$(CLANG) $(CFLAGS) $(ASAN) $(SRC) tests/test.c -o $@
build/test-msan: $(SRC) tests/test.c $(DEP)
	@mkdir -p build
	$(CLANG) $(CFLAGS) $(MSAN) $(SRC) tests/test.c -o $@

build/fuzz: $(SRC) tests/fuzz.c $(DEP)
	@mkdir -p build/corpus
	$(CLANG) $(CFLAGS) -fsanitize=fuzzer $(ASAN) $(SRC) tests/fuzz.c -o $@
fuzz: build/fuzz build/test
	build/test seeds build/corpus
	cd build && ./fuzz -max_total_time=$(SECONDS) -max_len=4000 -jobs=$(JOBS) -workers=$(JOBS) corpus
clean:
	rm -rf build $(GEN)
.PHONY: test parts fuzz clean $(PARTS)

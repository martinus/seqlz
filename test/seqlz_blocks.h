// SPDX-License-Identifier: MIT OR GPL-2.0-only
// Blocks made by hand, as docs/format.md writes them, for test/seqlz_ref_test.cpp and
// test/seqlz_rules_test.cpp: a writer of the bits, coded literals. inline,
// so that each test file takes what it needs.
#ifndef SEQLZ_TEST_SEQLZ_BLOCKS_H
#define SEQLZ_TEST_SEQLZ_BLOCKS_H

// seqlz.h is C, written for the kernel
extern "C" {
#include "seqlz.h"
}
#include "seqlz_ref.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <bit>
#include <memory>
#include <vector>

inline seqlz_ref_tables format_tables() {
    return {seqlz_default_lengths.token, seqlz_default_lengths.value, seqlz_default_lengths.lit};
}

// The bits of each stream's size in a page with n coded literals, as docs/format.md has them.
inline unsigned int size_width(unsigned int n) {
    return static_cast<unsigned int>(std::bit_width(((n + 7) / 8 * 10 + 7) / 8));
}

inline std::unique_ptr<seqlz_ref> make_ref() {
    auto r = std::make_unique<seqlz_ref>();
    auto const t = format_tables();
    REQUIRE(seqlz_ref_init(r.get(), &t) == 0);
    return r;
}

// Bits most significant first, as docs/format.md writes the bitstream, for pages made by hand.
struct bit_writer {
    std::vector<unsigned char> bytes;
    unsigned int n = 0;

    void put(unsigned int v, unsigned int bits) {
        for (unsigned int k = bits; k-- > 0;) {
            if (n % 8 == 0) {
                bytes.push_back(0);
            }
            bytes.back() = static_cast<unsigned char>(bytes.back() | ((v >> k) & 1U) << (7 - n % 8));
            ++n;
        }
    }

    // a symbol's canonical code, from the codes the reference decoder built
    void symbol(seqlz_ref_code const& c, unsigned int sym) {
        for (unsigned int l = 1; l < 16; ++l) {
            for (unsigned int i = 0; i < c.count[l]; ++i) {
                if (c.sym[c.start[l] + i] == sym) {
                    put(c.first[l] + i, l);
                    return;
                }
            }
        }
        FAIL("no code for symbol ", sym);
    }

    // a length value: below 16 its own symbol, else the position of its top bit and the bits below
    void value(seqlz_ref_code const& c, unsigned int v) {
        if (v < 16) {
            symbol(c, v);
            return;
        }
        auto const b = static_cast<unsigned int>(std::bit_width(v)) - 1U;
        symbol(c, 12 + b);
        put(v - (1U << b), b);
    }

    // a token, escaped when it has no code
    void token(seqlz_ref_code const& c, unsigned int tok) {
        if (seqlz_default_lengths.token[tok] != 0) {
            symbol(c, tok);
        } else {
            symbol(c, SEQLZ_ESCAPE);
            put(tok, 12);
        }
    }
};

// literals raw literals, k * 7 for literal k, and no bits: valid only with PAGE of them.
inline std::vector<unsigned char> literals_only(unsigned int literals) {
    auto c_page = std::vector<unsigned char>{static_cast<unsigned char>(literals), static_cast<unsigned char>(literals >> 8)};
    for (unsigned int k = 0; k < literals; ++k) {
        c_page.push_back(static_cast<unsigned char>(k * 7));
    }
    return c_page;
}

// A page of n literals literal_of(k), coded with literal table 0, then a match from 1 back to the end of the page; valid if
// the last literal repeats as the match needs, as for literals all the same.
template <typename F>
std::vector<unsigned char> coded_literals(seqlz_ref const& r, unsigned int n, F literal_of) {
    auto streams = std::vector<bit_writer>(8);
    for (unsigned int k = 0; k < n; ++k) {
        streams[k % 8].symbol(r.lit[0], literal_of(k));
    }
    auto const w = size_width(n);
    auto c = std::vector<unsigned char>{static_cast<unsigned char>(n), static_cast<unsigned char>(0x80 | n >> 8), 0};
    auto sizes = bit_writer{};
    for (int j = 7; j >= 0; --j) {
        sizes.put(static_cast<unsigned int>(streams[static_cast<std::size_t>(j)].bytes.size()), w);
    }
    // the sizes are one little endian number, s[0] in the lowest bits: the bytes of the big endian
    // writer the other way round
    c.insert(c.end(), sizes.bytes.rbegin(), sizes.bytes.rend());
    for (auto const& s : streams) {
        c.insert(c.end(), s.bytes.begin(), s.bytes.end());
    }
    auto seq = bit_writer{};
    // ll and ml - 4 at their caps, class 0 with the offset 1 a page starts with
    seq.token(r.tok, 15 + 16 * 31);
    seq.value(r.val, n - 15);
    seq.value(r.val, SEQLZ_BLOCK_SIZE - n - 35);
    c.insert(c.end(), seq.bytes.begin(), seq.bytes.end());
    return c;
}

// n literals b: stream j has the codes of the literals j, j + 8, ..., all of the same length, so as n
// grows each stream's bits end at every place of a byte.
inline std::vector<unsigned char> coded_run(seqlz_ref const& r, unsigned int n, unsigned int b) {
    return coded_literals(r, n, [b](unsigned int) {
        return b;
    });
}

#endif

// SPDX-License-Identifier: MIT OR GPL-2.0-only
// Step 6 of docs/format-check.md: for each rule of the clean-room agent I's list,
// tools/format-check/cleanroom/I/RULES.md, a block that is valid and as close to the rule as it gets, and
// the same block broken by that rule, for blocks of 4 and of 16 KiB. The verdict each must get is the list's,
// not a decoder's, and every decoder must give it: seqlz_decompress(), which does 4 KiB only, seqlz_ref.c, and
// the clean-room D and R, whose cr_decode() CMake renames. The IDs are the list's.
#include "seqlz_blocks.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <type_traits>
#include <vector>

namespace {

// the block sizes of the format, as log2, for TEST_CASE_TEMPLATE
using kib_4 = std::integral_constant<unsigned int, SEQLZ_BLOCK_BITS>;
using kib_16 = std::integral_constant<unsigned int, SEQLZ_MAX_BLOCK_BITS>;

// The page of rest_of_block(): the literals, then the last one again
octets repeat_last(octets const& literals, unsigned int block) {
    auto page = literals;
    page.resize(block, literals.back());
    return page;
}

octets with(octets c, std::size_t at, unsigned int v) {
    c[at] = static_cast<unsigned char>(v);
    return c;
}

// The sequence of docs/format.md's examples, 2 literals and a match at offset 2, with any match length of 35 or more
octets example_sequence(seqlz_ref const& r, unsigned int ml) {
    auto w = bit_writer{};
    w.symbol(r.tok, SEQLZ_ESCAPE);
    w.put(1010, 12); // ll = 2, mlf = 31, class 1
    w.put(1, 1);     // offset 2
    w.value(r.val, ml - 35U);
    return w.bytes;
}

} // namespace

TEST_CASE_TEMPLATE("format rules: the raw example of docs/format.md, and each rule that one byte of it breaks",
                   bits,
                   kib_4,
                   kib_16) {
    auto const r = make_ref(bits::value);
    auto const block = 1U << r->block_bits;
    auto const ex = block == SEQLZ_BLOCK_SIZE ? example : example_16k;
    auto const page = example_page(block);
    REQUIRE(valid(*r, ex, &page));
    REQUIRE(ex == raw_block({'a', 'b'}, example_sequence(*r, block - 2U)));
    SUBCASE("R1 len < 2") {
        CHECK_FALSE(valid(*r, cut(ex, 1)));
        CHECK_FALSE(valid(*r, {}));
    }
    SUBCASE("R2 n > BLOCK, with R3") {
        CHECK_FALSE(valid(*r, with(ex, 1, block >> 8)));
    }
    SUBCASE("R2 n > BLOCK, with all the literals") {
        CHECK_FALSE(valid(*r, literals_only(block + 1U)));
    }
    SUBCASE("R3 raw literals past len") {
        CHECK_FALSE(valid(*r, cut(ex, 3)));
        auto const all = literals_only(block);
        CHECK(valid(*r, all));
        CHECK_FALSE(valid(*r, cut(all, all.size() - 1)));
    }
    SUBCASE("R13 a bit past the end of B") {
        CHECK_FALSE(valid(*r, cut(ex, ex.size() - 1)));
    }
    SUBCASE("R14 a whole byte after the last bit") {
        auto c = ex;
        c.push_back(0);
        CHECK_FALSE(valid(*r, c));
    }
    SUBCASE("R15 a padding bit that is not 0") {
        CHECK_FALSE(valid(*r, with(ex, 8, ex[8] | 1U)));
    }
    SUBCASE("R7 an escaped token of 3072 or more") {
        // 0011 and then 3072 in 12 bits, the edge, and 4082
        CHECK_FALSE(valid(*r, with(with(ex, 4, 0x3c), 5, 0x00)));
        CHECK_FALSE(valid(*r, with(ex, 4, 0x3f)));
        // Between two sequences, as a token of its own. A decoder that takes 3072 can read a token without
        // bits from it, with ml = 4 as token 0, or ml = 0, so the last match ends the block with one or the other.
        auto const between = [&](unsigned int tok, unsigned int ml) {
            auto w = bit_writer{};
            w.token(r->tok, 2U | 1U << 9U); // ll = 2, ml = 4, class 1
            w.put(1, 1);
            w.symbol(r->tok, SEQLZ_ESCAPE);
            w.put(tok, 12);
            w.token(r->tok, 31U << 4U); // ll = 0, mlf = 31, class 0
            w.value(r->val, ml - 35U);
            return raw_block({'a', 'b'}, w.bytes);
        };
        CHECK(valid(*r, between(0, block - 10U), &page));
        CHECK_FALSE(valid(*r, between(3072, block - 10U)));
        CHECK_FALSE(valid(*r, between(3072, block - 6U)));
    }
    SUBCASE("R10 offset 0, the bit of class 1 is 0") {
        CHECK_FALSE(valid(*r, with(ex, 6, ex[6] & 0x7fU)));
    }
    SUBCASE("R11 an offset past |out|: ll = 1, offset 2") {
        CHECK_FALSE(valid(*r, with(ex, 5, 0xf1)));
    }
    SUBCASE("R12 a match one byte past the end of the block") {
        CHECK_FALSE(valid(*r, raw_block({'a', 'b'}, example_sequence(*r, block - 1U))));
    }
    SUBCASE("R8 more literals than are left: ll = 3") {
        CHECK_FALSE(valid(*r, with(ex, 5, 0xf3)));
    }
    SUBCASE("I4 a literal left over at the end of the block") {
        CHECK_FALSE(valid(*r, raw_block({'a', 'b', 'c'}, example_sequence(*r, block - 2U))));
    }
    SUBCASE("I6 no bits where a sequence is needed") {
        CHECK_FALSE(valid(*r, cut(ex, 4)));
    }
    SUBCASE("I11 the block of one size is not valid for the other") {
        CHECK_FALSE(valid(*make_ref(SEQLZ_BLOCK_BITS + SEQLZ_MAX_BLOCK_BITS - r->block_bits), ex));
    }
}

TEST_CASE("format rules: R13, bits past the end of B that are all 0") {
    // ab five times over 5 literals, its last byte has 3 bits of the match length, all 0, so a decoder that reads
    // zeros past the end and does not check accepts the block without it
    auto const r = make_ref();
    auto const good = octets{0x05, 0x00, 0x61, 0x62, 0x61, 0x62, 0x61, 0x33, 0xf5, 0xfe, 0xfb, 0x00};
    auto const page = example_page();
    CHECK(valid(*r, good, &page));
    CHECK_FALSE(valid(*r, cut(good, good.size() - 1)));
}

TEST_CASE_TEMPLATE("format rules: R10 in each class, offset bits of 0", bits, kib_4, kib_16) {
    auto const r = make_ref(bits::value);
    auto const block = 1U << r->block_bits;
    auto const literals = octets(16, 'x');
    auto const page = repeat_last(literals, block);
    auto const width = std::array<unsigned int, 6>{0, 1, 8, r->block_bits, 5, 8};
    for (unsigned int c = 1; c < width.size(); ++c) {
        CAPTURE(c);
        for (unsigned int x : {0U, 1U}) {
            auto w = bit_writer{};
            w.token(r->tok, 15U + 16U * 31U + 512U * c);
            w.put(x, width[c]);
            w.value(r->val, 1);
            w.value(r->val, block - 16U - 35U);
            CHECK(valid(*r, raw_block(literals, w.bytes), &page) == (x == 1));
        }
    }
}

TEST_CASE("format rules: I5, the lengths that only a block of 16 KiB can have, in one of 4 KiB") {
    // the last two symbols of the length values, their smallest and their largest value
    auto const r = make_ref();
    auto const literals = octets(100, 'a');
    auto const page = repeat_last(literals, SEQLZ_BLOCK_SIZE);
    REQUIRE(valid(*r, raw_block(literals, rest_of_block(*r, 100)), &page));
    for (auto v = SEQLZ_BLOCK_SIZE; v < 1U << SEQLZ_MAX_BLOCK_BITS; v = std::has_single_bit(v) ? 2 * v - 1 : v + 1) {
        CAPTURE(v);
        auto match = bit_writer{};
        match.token(r->tok, 14 + 16 * 31);
        match.value(r->val, v);
        CHECK_FALSE(valid(*r, raw_block(literals, match.bytes)));
        CHECK_FALSE(valid(*r, coded_block(*r, literals, false, {}, &match.bytes)));
        auto lits = bit_writer{};
        lits.token(r->tok, 15);
        lits.value(r->val, v);
        CHECK_FALSE(valid(*r, raw_block(literals, lits.bytes)));
        CHECK_FALSE(valid(*r, coded_block(*r, literals, false, {}, &lits.bytes)));
        // and with enough bits after it for the decoder's fast path
        lits.bytes.resize(lits.bytes.size() + 40);
        CHECK_FALSE(valid(*r, raw_block(literals, lits.bytes)));
    }
}

TEST_CASE_TEMPLATE("format rules: R9, a sequence with more literals than the block has bytes left", bits, kib_4, kib_16) {
    auto const r = make_ref(bits::value);
    auto const block = 1U << r->block_bits;
    // the example's sequence, ab to the end of the block, with a third literal that is left over: a
    // token with ll = 1 for it, class 2 and offset 1, where the block has no byte left
    auto w = bit_writer{};
    w.symbol(r->tok, SEQLZ_ESCAPE);
    w.put(1010, 12); // ll = 2, mlf = 31, class 1
    w.put(1, 1);     // offset 2
    w.value(r->val, block - 2U - 35U);
    auto const page = example_page(block);
    CHECK(valid(*r, raw_block({'a', 'b'}, w.bytes), &page));
    w.token(r->tok, 1 + 512 * 2);
    w.put(1, 8);
    CHECK_FALSE(valid(*r, raw_block({'a', 'b', 'c'}, w.bytes)));
}

TEST_CASE_TEMPLATE("format rules: I1 and I3, n from 1 to BLOCK - 4, or BLOCK", bits, kib_4, kib_16) {
    auto const r = make_ref(bits::value);
    auto const block = 1U << r->block_bits;
    for (unsigned int n : {1U, 2U, block - 5U, block - 4U}) {
        CAPTURE(n);
        auto const literals = octets(n, 'x');
        auto const page = repeat_last(literals, block);
        CHECK(valid(*r, raw_block(literals, rest_of_block(*r, n)), &page));
    }
    auto const all = octets(block, 'x');
    CHECK(valid(*r, raw_block(all, {}), &all));
    // n = 0: the first match has no byte to copy; n = BLOCK - 3 to BLOCK - 1: no match fits, as it is at least 4
    CHECK_FALSE(valid(*r, raw_block({}, {})));
    CHECK_FALSE(valid(*r, raw_block({}, rest_of_block(*r, 0))));
    for (unsigned int n : {block - 3U, block - 2U, block - 1U}) {
        CAPTURE(n);
        auto w = bit_writer{};
        w.token(r->tok, 15 + 16 * 0);
        w.value(r->val, n - 15U);
        CHECK_FALSE(valid(*r, raw_block(octets(n, 'x'), w.bytes)));
    }
}

TEST_CASE_TEMPLATE("format rules: V9 and R11, an offset of |out| and one more", bits, kib_4, kib_16) {
    auto const r = make_ref(bits::value);
    auto const block = 1U << r->block_bits;
    // 4 literals, then a match of the rest from 4 back, class 2; from 5 back is past the block's start
    for (unsigned int off : {4U, 5U}) {
        auto w = bit_writer{};
        w.token(r->tok, 4 + 16 * 31 + 512 * 2);
        w.put(off, 8);
        w.value(r->val, block - 4U - 35U);
        auto const c = raw_block({1, 2, 3, 4}, w.bytes);
        if (off == 4) {
            auto page = octets(block);
            for (unsigned int k = 0; k < block; ++k) {
                page[k] = static_cast<unsigned char>(1 + k % 4);
            }
            CHECK(valid(*r, c, &page));
        } else {
            CHECK_FALSE(valid(*r, c));
        }
    }
    // the largest offset a block has: BLOCK - 4 literals, then a match of 4 from as far back, class 3, which
    // random blocks of the clean-room writer W hardly ever reach; from one more back is past the start
    auto literals = octets(block - 4U);
    for (unsigned int k = 0; k < literals.size(); ++k) {
        literals[k] = static_cast<unsigned char>(k * 7);
    }
    for (unsigned int off : {block - 4U, block - 3U}) {
        CAPTURE(off);
        auto w = bit_writer{};
        w.token(r->tok, 15 + 16 * 0 + 512 * 3);
        w.put(off, r->block_bits);
        w.value(r->val, block - 4U - 15U);
        auto const c = raw_block(literals, w.bytes);
        if (off == block - 4U) {
            auto page = literals;
            page.insert(page.end(), literals.begin(), literals.begin() + 4);
            CHECK(valid(*r, c, &page));
        } else {
            CHECK_FALSE(valid(*r, c));
        }
    }
}

TEST_CASE_TEMPLATE("format rules: V1, a token escaped although it has a code", bits, kib_4, kib_16) {
    auto const r = make_ref(bits::value);
    auto const block = 1U << r->block_bits;
    auto const tok = 1U + 16U * 31U;
    REQUIRE(seqlz_default_lengths.token[tok] != 0);
    auto w = bit_writer{};
    w.symbol(r->tok, SEQLZ_ESCAPE);
    w.put(tok, 12);
    w.value(r->val, block - 1U - 35U);
    auto const page = repeat_last({7}, block);
    CHECK(valid(*r, raw_block({7}, w.bytes), &page));
}

TEST_CASE_TEMPLATE("format rules: coded literals, R4 to R6, R16 to R19, and V5, V10", bits, kib_4, kib_16) {
    auto const r = make_ref(bits::value);
    auto const block = 1U << r->block_bits;
    auto const literals = octets(100, 'a');
    auto const page = repeat_last(literals, block);
    auto const good = coded_block(*r, literals);
    REQUIRE(valid(*r, good, &page));
    SUBCASE("R4 fewer than 17 bytes") {
        for (std::size_t len = 2; len < 17; ++len) {
            CAPTURE(len);
            CHECK_FALSE(valid(*r, cut(good, len)));
        }
        // blocks that are right but for their length
        for (unsigned int n = 1; n < 17; ++n) {
            CAPTURE(n);
            auto const lits = octets(n, 'a');
            auto const p = repeat_last(lits, block);
            auto const c = coded_block(*r, lits);
            CHECK(valid(*r, c, &p) == (c.size() >= 17));
        }
    }
    SUBCASE("deltas: the block's first 16 literals as they are") {
        // stored as deltas to the byte 8 back, as last is 1 before the first match: 0 after the first 16
        auto stored = literals;
        std::fill(stored.begin() + 16, stored.end(), 0);
        CHECK(valid(*r, coded_block(*r, stored, true), &page));
    }
    SUBCASE("R5 byte 2 above 15") {
        for (unsigned int t : {16U, 128U, 240U}) {
            CAPTURE(t);
            CHECK_FALSE(valid(*r, with(good, 2, static_cast<unsigned char>(good[2] | t))));
        }
    }
    SUBCASE("w, where it gets larger") {
        // m = ((n + 7) div 8 * 10 + 7) div 8 is 15 and 17, 30 and 32, 510 and 512 bytes
        for (unsigned int n : {96U, 97U, 192U, 200U, 201U, 3264U, 3265U, 3272U, 3273U}) {
            CAPTURE(n);
            auto const lits = octets(n, 'a');
            auto const p = repeat_last(lits, block);
            CHECK(valid(*r, coded_block(*r, lits), &p));
        }
    }
    SUBCASE("R6 the streams past len, and V5 a block of coded literals only") {
        auto const all = octets(block, 'a');
        auto const only = coded_block(*r, all);
        CHECK(valid(*r, only, &all));
        CHECK_FALSE(valid(*r, cut(only, only.size() - 1)));
    }
    SUBCASE("R17 a stream one byte longer than its codes") {
        CHECK_FALSE(valid(*r, coded_block(*r, literals, false, [](std::array<octets, 8>& s) {
            s[0].push_back(0);
        })));
    }
    SUBCASE("R18 a bit after a stream's last code that is not 0") {
        // stream 0 holds (n + 7) / 8 codes of 'a': where their bits are no multiple of 8, the lowest
        // bit of its last byte is a padding bit
        auto const l = seqlz_default_lengths.lit[0]['a'];
        auto tried = 0;
        for (unsigned int n = 16; n < 200 && tried < 3; ++n) {
            if ((n + 7) / 8 * l % 8 == 0) {
                continue;
            }
            ++tried;
            CAPTURE(n);
            auto const lits = octets(n, 'a');
            auto const p = repeat_last(lits, block);
            CHECK(valid(*r, coded_block(*r, lits), &p));
            CHECK_FALSE(valid(*r, coded_block(*r, lits, false, [](std::array<octets, 8>& s) {
                s[0].back() = static_cast<unsigned char>(s[0].back() | 1U);
            })));
        }
        CHECK(tried == 3);
    }
    SUBCASE("R19 a stream without literals with a size, and V10 coded literals with n < 8") {
        for (unsigned int n : {1U, 7U}) {
            CAPTURE(n);
            auto const lits = octets(n, 'a');
            auto const p = repeat_last(lits, block);
            // enough matches that the block has 17 bytes
            auto const b = rest_of_block(*r, n, 20);
            CHECK(valid(*r, coded_block(*r, lits, false, {}, &b), &p));
            CHECK_FALSE(valid(*r,
                              coded_block(
                                  *r,
                                  lits,
                                  false,
                                  [](std::array<octets, 8>& s) {
                                      s[7].push_back(0);
                                  },
                                  &b)));
        }
    }
}

TEST_CASE("seqlz: a block that takes more literals than it has gets none of an earlier block") {
    // The decoder keeps the literals in its work memory, where those of the block before still are behind
    // them. zram can decode into a page that its owner reads also after an error, so nothing of the work
    // memory's old bytes may get into it.
    auto const r = make_ref();
    auto const literals = octets(100, 'e');
    for (bool deltas : {false, true}) {
        CAPTURE(deltas);
        auto const good = coded_block(*r, literals, deltas);
        auto c = cut(good, good.size() - rest_of_block(*r, 100).size());
        auto seq = bit_writer{};
        // 14 literals and a match of 4 at the last offset, all on the fast path, which does not count
        // the literals
        for (int k = 0; k < 200; ++k) {
            seq.token(r->tok, 14);
        }
        c.insert(c.end(), seq.bytes.begin(), seq.bytes.end());
        auto decode = [&](unsigned char before) {
            auto out = octets(SEQLZ_BLOCK_SIZE, 0xa5);
            auto scratch = octets(SEQLZ_MEM_DECOMPRESS, before);
            CHECK(seqlz_decompress(c.data(), static_cast<unsigned int>(c.size()), out.data(), scratch.data()) == -EINVAL);
            return out;
        };
        CHECK(decode(0x11) == decode(0xee));
    }
}

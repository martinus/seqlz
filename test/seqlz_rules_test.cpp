// SPDX-License-Identifier: MIT OR GPL-2.0-only
// Step 6 of docs/format-check.md: for each rule of the clean-room agent I's list,
// tools/format-check/cleanroom/I/RULES.md, a block that is valid and as close to the rule as it gets, and
// the same block broken by that rule. The verdict each must get is the list's, not a decoder's, and every
// decoder must give it: seqlz_decompress(), seqlz_ref.c, and the clean-room D and R, whose cr_decode()
// CMake renames. The IDs are the list's, of the format of its day; the rules that changed since say so.
#include "seqlz_blocks.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <vector>

namespace {

// The page of rest_of_block(): the literals, then the last one again
octets repeat_last(octets const& literals) {
    auto page = literals;
    page.resize(SEQLZ_BLOCK_SIZE, literals.back());
    return page;
}

octets with(octets c, std::size_t at, unsigned char v) {
    c[at] = v;
    return c;
}

} // namespace

TEST_CASE("format rules: the raw example of docs/format.md, and each rule that one byte of it breaks") {
    auto const r = make_ref();
    auto const page = example_page();
    REQUIRE(valid(*r, example, &page));
    SUBCASE("R1 len < 2") {
        CHECK_FALSE(valid(*r, cut(example, 1)));
        CHECK_FALSE(valid(*r, {}));
    }
    SUBCASE("R2 n > BLOCK, with R3") {
        CHECK_FALSE(valid(*r, with(example, 1, 0x10)));
    }
    SUBCASE("R3 raw literals past len") {
        CHECK_FALSE(valid(*r, cut(example, 3)));
    }
    SUBCASE("R11 a bit past the end of B") {
        CHECK_FALSE(valid(*r, cut(example, example.size() - 1)));
    }
    SUBCASE("R12 a whole byte after the last bit") {
        auto c = example;
        c.push_back(0);
        CHECK_FALSE(valid(*r, c));
    }
    SUBCASE("R12b a padding bit that is not 0") {
        CHECK_FALSE(valid(*r, with(example, 8, 0x61)));
    }
    SUBCASE("R13 an escaped token of 3072 or more") {
        // 0011 and then 3072 in 12 bits, the edge, and 4082
        CHECK_FALSE(valid(*r, with(with(example, 4, 0x3c), 5, 0x00)));
        CHECK_FALSE(valid(*r, with(example, 4, 0x3f)));
    }
    SUBCASE("R14 offset 0, the bit of class 1 is 0") {
        CHECK_FALSE(valid(*r, with(example, 6, 0x7f)));
    }
    SUBCASE("R15 an offset past |out|: ll = 1, offset 2") {
        CHECK_FALSE(valid(*r, with(example, 5, 0xf1)));
    }
    SUBCASE("R16 a match past the end of the block: ml = 4095") {
        CHECK_FALSE(valid(*r, with(example, 8, 0x80)));
    }
    SUBCASE("R17 more literals than are left: ll = 3") {
        CHECK_FALSE(valid(*r, with(example, 5, 0xf3)));
    }
}

TEST_CASE("format rules: R16 to R18 with the lengths that only a block of 16 KiB can have") {
    // the last two symbols of the length values, their smallest and their largest value, since 2nd January 2027
    auto const r = make_ref();
    auto const literals = octets(100, 'a');
    auto const page = repeat_last(literals);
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

TEST_CASE("format rules: R18, a sequence with more literals than the block has bytes left") {
    auto const r = make_ref();
    // the example's sequence, ab to the end of the block, with a third literal that is left over: a
    // token with ll = 1 for it, class 2 and offset 1, where the block has no byte left
    auto w = bit_writer{};
    w.symbol(r->tok, SEQLZ_ESCAPE);
    w.put(1010, 12); // ll = 2, mlf = 31, class 1
    w.put(1, 1);     // offset 2
    w.value(r->val, SEQLZ_BLOCK_SIZE - 2U - 35U);
    auto const page = example_page();
    CHECK(valid(*r, raw_block({'a', 'b'}, w.bytes), &page));
    w.token(r->tok, 1 + 512 * 2);
    w.put(1, 8);
    CHECK_FALSE(valid(*r, raw_block({'a', 'b', 'c'}, w.bytes)));
}

TEST_CASE("format rules: I1, n from 1 to BLOCK - 4, or BLOCK") {
    auto const r = make_ref();
    for (unsigned int n : {1U, 2U, 4091U, 4092U}) {
        CAPTURE(n);
        auto const literals = octets(n, 'x');
        auto const page = repeat_last(literals);
        CHECK(valid(*r, raw_block(literals, rest_of_block(*r, n)), &page));
    }
    auto const all = octets(SEQLZ_BLOCK_SIZE, 'x');
    CHECK(valid(*r, raw_block(all, {}), &all));
    // n = 0: the first match has no byte to copy; n = 4093 to 4095: no match fits, as it is at least 4
    CHECK_FALSE(valid(*r, raw_block({}, {})));
    CHECK_FALSE(valid(*r, raw_block({}, rest_of_block(*r, 0))));
    for (unsigned int n : {4093U, 4094U, 4095U}) {
        CAPTURE(n);
        auto w = bit_writer{};
        w.token(r->tok, 15 + 16 * 0);
        w.value(r->val, n - 15U);
        CHECK_FALSE(valid(*r, raw_block(octets(n, 'x'), w.bytes)));
    }
}

TEST_CASE("format rules: V15 and R15, an offset of |out| and one more") {
    auto const r = make_ref();
    // 4 literals, then a match of the rest from 4 back, class 2; from 5 back is past the block's start
    for (unsigned int off : {4U, 5U}) {
        auto w = bit_writer{};
        w.token(r->tok, 4 + 16 * 31 + 512 * 2);
        w.put(off, 8);
        w.value(r->val, SEQLZ_BLOCK_SIZE - 4U - 35U);
        auto const c = raw_block({1, 2, 3, 4}, w.bytes);
        if (off == 4) {
            auto page = octets(SEQLZ_BLOCK_SIZE);
            for (unsigned int k = 0; k < SEQLZ_BLOCK_SIZE; ++k) {
                page[k] = static_cast<unsigned char>(1 + k % 4);
            }
            CHECK(valid(*r, c, &page));
        } else {
            CHECK_FALSE(valid(*r, c));
        }
    }
    // the largest offset a block has: 4092 literals, then a match of 4 from 4092 back, class 3, which
    // random blocks of the clean-room writer W hardly ever reach; from 4093 back is past the start
    auto literals = octets(SEQLZ_BLOCK_SIZE - 4U);
    for (unsigned int k = 0; k < literals.size(); ++k) {
        literals[k] = static_cast<unsigned char>(k * 7);
    }
    for (unsigned int off : {SEQLZ_BLOCK_SIZE - 4U, SEQLZ_BLOCK_SIZE - 3U}) {
        CAPTURE(off);
        auto w = bit_writer{};
        w.token(r->tok, 15 + 16 * 0 + 512 * 3);
        w.put(off, 12);
        w.value(r->val, SEQLZ_BLOCK_SIZE - 4U - 15U);
        auto const c = raw_block(literals, w.bytes);
        if (off == SEQLZ_BLOCK_SIZE - 4U) {
            auto page = literals;
            page.insert(page.end(), literals.begin(), literals.begin() + 4);
            CHECK(valid(*r, c, &page));
        } else {
            CHECK_FALSE(valid(*r, c));
        }
    }
}

TEST_CASE("format rules: V1, a token escaped although it has a code") {
    auto const r = make_ref();
    auto const tok = 1U + 16U * 31U;
    REQUIRE(seqlz_default_lengths.token[tok] != 0);
    auto w = bit_writer{};
    w.symbol(r->tok, SEQLZ_ESCAPE);
    w.put(tok, 12);
    w.value(r->val, SEQLZ_BLOCK_SIZE - 1U - 35U);
    auto const page = repeat_last({7});
    CHECK(valid(*r, raw_block({7}, w.bytes), &page));
}

TEST_CASE("format rules: coded literals, R4, R5, R7, R9, R19 to R21, and V13, V14") {
    auto const r = make_ref();
    auto const literals = octets(100, 'a');
    auto const page = repeat_last(literals);
    auto const good = coded_block(*r, literals);
    REQUIRE(valid(*r, good, &page));
    SUBCASE("R4 and R5, since 2nd January 2027: fewer than 17 bytes") {
        for (std::size_t len = 2; len < 17; ++len) {
            CAPTURE(len);
            CHECK_FALSE(valid(*r, cut(good, len)));
        }
        // blocks that are right but for their length
        for (unsigned int n = 1; n < 17; ++n) {
            CAPTURE(n);
            auto const lits = octets(n, 'a');
            auto const p = repeat_last(lits);
            auto const c = coded_block(*r, lits);
            CHECK(valid(*r, c, &p) == (c.size() >= 17));
        }
    }
    SUBCASE("deltas, a rule of 1st January 2027: the block's first 16 literals as they are") {
        // stored as deltas to the byte 8 back, as last is 1 before the first match: 0 after the first 16
        auto stored = literals;
        std::fill(stored.begin() + 16, stored.end(), 0);
        CHECK(valid(*r, coded_block(*r, stored, true), &page));
    }
    SUBCASE("R7, since 1st January 2027: byte 2 above 15") {
        for (unsigned int t : {16U, 128U, 240U}) {
            CAPTURE(t);
            CHECK_FALSE(valid(*r, with(good, 2, static_cast<unsigned char>(good[2] | t))));
        }
    }
    SUBCASE("w, since 1st January 2027 from n, where it gets larger") {
        // m = ((n + 7) div 8 * 10 + 7) div 8 is 15 and 17, 30 and 32, 510 and 512 bytes
        for (unsigned int n : {96U, 97U, 192U, 200U, 201U, 3264U, 3265U, 3272U, 3273U}) {
            CAPTURE(n);
            auto const lits = octets(n, 'a');
            auto const p = repeat_last(lits);
            CHECK(valid(*r, coded_block(*r, lits), &p));
        }
    }
    SUBCASE("R9 the streams past len, and V13 a block of coded literals only") {
        auto const all = octets(SEQLZ_BLOCK_SIZE, 'a');
        auto const only = coded_block(*r, all);
        CHECK(valid(*r, only, &all));
        CHECK_FALSE(valid(*r, cut(only, only.size() - 1)));
    }
    SUBCASE("R19 a stream one byte longer than its codes") {
        CHECK_FALSE(valid(*r, coded_block(*r, literals, false, [](std::array<octets, 8>& s) {
            s[0].push_back(0);
        })));
    }
    SUBCASE("R20 a bit after a stream's last code that is not 0") {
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
            auto const p = repeat_last(lits);
            CHECK(valid(*r, coded_block(*r, lits), &p));
            CHECK_FALSE(valid(*r, coded_block(*r, lits, false, [](std::array<octets, 8>& s) {
                s[0].back() = static_cast<unsigned char>(s[0].back() | 1U);
            })));
        }
        CHECK(tried == 3);
    }
    SUBCASE("R21 a stream without literals with a size, and V14 coded literals with n < 8") {
        for (unsigned int n : {1U, 7U}) {
            CAPTURE(n);
            auto const lits = octets(n, 'a');
            auto const p = repeat_last(lits);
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

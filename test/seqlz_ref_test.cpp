// SPDX-License-Identifier: MIT OR GPL-2.0-only
#include "seqlz_blocks.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <memory>
#include <random>
#include <vector>

namespace {

// Pages of several kinds, so that every class of offset, long lengths, escapes and coded literals occur.
std::vector<unsigned char> make_page(std::mt19937_64& rng, int kind) {
    static char const* const words[] = {"the ", "page ", "swap ", "memory ", "of ", "zram ", "kernel ", "and "};
    auto p = std::vector<unsigned char>(SEQLZ_BLOCK_SIZE);
    switch (kind % 7) {
    case 0: // random bytes, raw literals and few matches
        for (auto& b : p) {
            b = static_cast<unsigned char>(rng());
        }
        break;
    case 1: // text, literals worth coding
        for (std::size_t k = 0; k < p.size();) {
            for (char const* w = words[rng() % 8]; *w && k < p.size(); ++w) {
                p[k++] = static_cast<unsigned char>(*w);
            }
        }
        break;
    case 2: // pointers: multiples of 8 as offsets
        for (std::size_t k = 0; k + 8 <= p.size(); k += 8) {
            auto const v = 0x7f0000001000ULL + (rng() % 64) * 16;
            std::memcpy(&p[k], &v, 8);
        }
        break;
    case 3: // a short pattern with noise: small offsets and long matches
        for (std::size_t k = 0; k < p.size(); ++k) {
            p[k] = static_cast<unsigned char>(rng() % 50 == 0 ? rng() : k % 4);
        }
        break;
    case 4: // copies of earlier pieces at any distance, long and short
        for (std::size_t k = 0; k < p.size();) {
            if (k > 16 && rng() % 2) {
                auto const off = 1 + rng() % k;
                auto const n = std::min<std::size_t>(p.size() - k, 4 + rng() % (rng() % 4 ? 20 : 600));
                for (std::size_t i = 0; i < n; ++i, ++k) {
                    p[k] = p[k - off];
                }
            } else {
                p[k++] = static_cast<unsigned char>(rng() % 16);
            }
        }
        break;
    case 5: { // letters in their frequencies in English and few repeats: literals that any tables trained
              // on real pages code well, not only the ones of a particular training
        static char const letters[] = "eeeeeeeeeeeettttttttaaaaaaaoooooooiiiiiiinnnnnnnsssssshhhhhhrrrrrrdddd"
                                      "llllcccuuummmwwffggyyppbbvk";
        for (auto& b : p) {
            b = static_cast<unsigned char>(letters[rng() % (sizeof letters - 1)]);
        }
        break;
    }
    default: // mostly zeros, as in many swapped pages
        for (int i = 0; i < 40; ++i) {
            p[rng() % p.size()] = static_cast<unsigned char>(rng());
        }
    }
    return p;
}

std::vector<unsigned char> compress(std::vector<unsigned char> const& page, unsigned level) {
    auto st = std::make_unique<seqlz_state>();
    auto c = std::vector<unsigned char>(2 * SEQLZ_BLOCK_SIZE);
    auto const len = seqlz_compress_block(st.get(), page.data(), c.data(), static_cast<unsigned>(c.size()), level);
    REQUIRE(len > 0);
    c.resize(len);
    return c;
}

// Both decoders on the same input: the same verdict, and for a valid page the same bytes. Returns the
// page, empty for an invalid input.
std::vector<unsigned char> check_same(seqlz_ref const* r, std::vector<unsigned char> const& c) {
    auto fast = std::vector<unsigned char>(SEQLZ_BLOCK_SIZE, 0xa5);
    auto slow = std::vector<unsigned char>(SEQLZ_BLOCK_SIZE, 0x5a);
    auto scratch = std::vector<unsigned char>(SEQLZ_MEM_DECOMPRESS);
    // exactly sized copies, so that ASan sees a read past the end
    auto const in = std::make_unique<unsigned char[]>(c.size() + (c.empty() ? 1 : 0));
    std::copy(c.begin(), c.end(), in.get());
    auto const r_fast = seqlz_decompress(in.get(), static_cast<unsigned>(c.size()), fast.data(), scratch.data());
    auto const r_ref = seqlz_ref_decode(r, in.get(), c.size(), slow.data());
    REQUIRE((r_ref == 0 || r_ref == -1));
    REQUIRE((r_fast == 0) == (r_ref == 0));
    if (r_ref != 0) {
        return {};
    }
    REQUIRE(fast == slow);
    return slow;
}

// A page of PAGE raw literals with a token that takes them all, with class c and the offset bits of
// class 1 if c is 1: the last sequence as it was before it lost its token. Invalid.
std::vector<unsigned char> one_sequence(seqlz_ref const& r, unsigned int c) {
    auto w = bit_writer{};
    w.token(r.tok, 15 + 512 * c);
    if (c == 1) {
        w.put(1, 4);
    }
    w.value(r.ll, SEQLZ_BLOCK_SIZE - 15U); // ll = 15 + value(LL) = PAGE
    auto c_page = literals_only(SEQLZ_BLOCK_SIZE);
    c_page.insert(c_page.end(), w.bytes.begin(), w.bytes.end());
    return c_page;
}

// A page of a few literals, all 7, and a match of the rest of the page from 1 back, the repeat offset a page
// starts with. As many literals as it takes to leave bits in the last byte, which depends on the tables'
// codes. *padding gets the bits left.
std::vector<unsigned char> one_match(seqlz_ref const& r, unsigned int* padding) {
    for (unsigned int ll = 1; ll < 15; ++ll) { // 15 and more need a value of LL
        auto w = bit_writer{};
        w.token(r.tok, ll + 16 * 31);
        w.value(r.ml, SEQLZ_BLOCK_SIZE - ll - 35U); // ml = 35 + value(ML) = PAGE - ll
        *padding = static_cast<unsigned int>(8 * w.bytes.size()) - w.n;
        if (*padding > 0) {
            auto c_page = std::vector<unsigned char>(2 + ll, 7);
            c_page[0] = static_cast<unsigned char>(ll);
            c_page[1] = 0;
            c_page.insert(c_page.end(), w.bytes.begin(), w.bytes.end());
            return c_page;
        }
    }
    FAIL("no number of literals leaves bits in the last byte");
    return {};
}

} // namespace

TEST_CASE("seqlz_ref: the example of docs/format.md is ab 2048 times") {
    auto const r = make_ref();
    auto const c = std::array<unsigned char, 9>{0x02, 0x00, 0x61, 0x62, 0x33, 0xf2, 0xff, 0xfb, 0x60};
    auto out = std::vector<unsigned char>(SEQLZ_BLOCK_SIZE);
    REQUIRE(seqlz_ref_decode(r.get(), c.data(), c.size(), out.data()) == 0);
    for (std::size_t k = 0; k < out.size(); ++k) {
        REQUIRE(out[k] == (k % 2 ? 'b' : 'a'));
    }
    // without the last byte the match is cut, and the last sequence has no token: token 0 after the
    // match, as the page had before, is invalid
    auto const shorter = std::array<unsigned char, 8>{0x02, 0x00, 0x61, 0x62, 0x33, 0xf2, 0xff, 0xfb};
    CHECK(seqlz_ref_decode(r.get(), shorter.data(), shorter.size(), out.data()) == -1);
    // token 0 has no code: the escape and the 12 bits of 0
    auto const with_token = std::array<unsigned char, 11>{0x02, 0x00, 0x61, 0x62, 0x33, 0xf2, 0xff, 0xfb, 0x64, 0x00, 0x00};
    CHECK(seqlz_ref_decode(r.get(), with_token.data(), with_token.size(), out.data()) == -1);
}

TEST_CASE("seqlz_ref: the compressor's pages decode the same with both decoders, raw and coded literals") {
    auto const r = make_ref();
    auto rng = std::mt19937_64(41);
    auto coded = 0;
    for (int round = 0; round < 300; ++round) {
        CAPTURE(round);
        auto const page = make_page(rng, round);
        for (unsigned level = 1; level <= SEQLZ_LEVEL_MAX; ++level) {
            auto const c = compress(page, level);
            coded += (c[1] & 0x80) != 0;
            REQUIRE(check_same(r.get(), c) == page);
        }
    }
    // the pages have to exercise both layouts
    CHECK(coded > 30);
}

// c with bit q of byte i flipped. A copy and a write of a byte the code computes made gcc warn of a write
// past the copy's end, with -O3, on arm64 and x86-64.
std::vector<unsigned char> with_bit_flipped(std::vector<unsigned char> c, std::size_t i, unsigned q) {
    for (auto& b : c) {
        if (static_cast<std::size_t>(&b - c.data()) == i) {
            b = static_cast<unsigned char>(b ^ (1U << q));
        }
    }
    return c;
}

// Pages whose literals are coded as deltas, one kind for each way the distance is found: fields of 8 bytes whose 3
// high bytes repeat, one sequence of literals, the distance 8 of a block's start; records of 16 bytes, each the one
// before with a bit flipped here and there, which leaves literals next to matches 16 bytes back, the distance 16;
// or runs of a 3-byte pattern, matches of offset 3, each followed by 9 bytes that differ from the byte 8 before
// them in one bit, the distance 8 after an offset that is no multiple of 8.
std::vector<unsigned char> delta_page(std::mt19937_64& rng, int kind) {
    auto p = std::vector<unsigned char>(SEQLZ_BLOCK_SIZE);
    for (auto& b : p) {
        b = static_cast<unsigned char>(rng());
    }
    for (std::size_t k = 8; kind % 3 == 0 && k < p.size(); k += 8) {
        std::copy_n(p.begin() + 5, 3, p.begin() + static_cast<std::ptrdiff_t>(k) + 5);
    }
    for (std::size_t k = 16; kind % 3 == 1 && k < p.size(); ++k) {
        p[k] = static_cast<unsigned char>(p[k - 16] ^ (rng() % 12 == 0 ? 1U << rng() % 8 : 0U));
    }
    for (std::size_t k = 8; kind % 3 == 2 && k < p.size(); ++k) {
        auto const at = (k - 8) % 24;
        if (at >= 15) {
            p[k] = static_cast<unsigned char>(p[k - 8] ^ 1U << rng() % 4);
        } else if (at >= 3) {
            p[k] = p[k - 3];
        }
    }
    return p;
}

TEST_CASE("seqlz_ref: literals as deltas decode the same with both decoders, and damaged headers alike") {
    auto const r = make_ref();
    auto rng = std::mt19937_64(53);
    auto deltas = std::array<int, 3>{};
    for (int round = 0; round < 60; ++round) {
        CAPTURE(round);
        auto const page = delta_page(rng, round);
        for (unsigned level = 2; level <= 3; ++level) {
            CAPTURE(level);
            auto const c = compress(page, level);
            REQUIRE(check_same(r.get(), c) == page);
            if ((c[1] & 0x80) == 0 || c[2] >> SEQLZ_LIT_DELTA_AT == 0) {
                continue;
            }
            ++deltas[static_cast<std::size_t>(round % 3)];
            for (auto q = 0U; q < 8U; ++q) {
                check_same(r.get(), with_bit_flipped(c, 2, q));
                check_same(r.get(), with_bit_flipped(c, 3, q));
            }
        }
    }
    CHECK(deltas[0] == 40);
    CHECK(deltas[1] == 40);
    CHECK(deltas[2] > 20);
}

TEST_CASE("seqlz_ref: deltas of literals that start around the block's byte 8") {
    // The first 16 literals of a sequence that starts before byte 8 are no deltas. Here the second sequence starts
    // at byte 5 to 9, with as many literals as the decoder's fast path takes and with more.
    auto const r = make_ref();
    auto rng = std::mt19937_64(5);
    auto st = std::make_unique<seqlz_state>();
    for (unsigned start = 5; start <= 9; ++start) {
        for (unsigned n : {12U, 40U}) {
            CAPTURE(start);
            CAPTURE(n);
            auto page = delta_page(rng, 0);
            auto seq = std::vector<seqlz_sequence>{{1, static_cast<u16>(start - 1), 1}, {static_cast<u16>(n), 8, 8}};
            seq.resize(60, {40, 20, 16});
            auto lits = std::vector<unsigned char>();
            auto at = std::size_t{0};
            for (auto const& s : seq) {
                lits.insert(lits.end(),
                            page.begin() + static_cast<std::ptrdiff_t>(at),
                            page.begin() + static_cast<std::ptrdiff_t>(at + s.literals));
                at += s.literals;
                for (auto const end = at + s.match; at < end; ++at) {
                    page[at] = page[at - s.offset];
                }
            }
            seq.push_back({static_cast<u16>(page.size() - at), 0, 0});
            lits.insert(lits.end(), page.begin() + static_cast<std::ptrdiff_t>(at), page.end());
            auto c = std::vector<unsigned char>(SEQLZ_COMPRESS_BOUND);
            c.resize(seqlz_encode(st.get(),
                                  seq.data(),
                                  static_cast<unsigned>(seq.size()),
                                  lits.data(),
                                  static_cast<unsigned>(lits.size()),
                                  page.data(),
                                  c.data(),
                                  SEQLZ_COMPRESS_BOUND,
                                  2));
            REQUIRE(c.size() > 3);
            REQUIRE((c[1] & 0x80) != 0);
            REQUIRE((c[2] & 0x80) != 0);
            CHECK(check_same(r.get(), c) == page);
        }
    }
}

TEST_CASE("seqlz_ref: pages' own literal tables with one bit flipped are valid or invalid for both decoders alike") {
    // Every bit of the table and the first bytes after it, one at a time: lengths that overfill the code
    // space or leave it short, runs past byte value 255, bits after the table's end, two runs in a row.
    auto const r = make_ref();
    auto rng = std::mt19937_64(47);
    auto pages = 0;
    for (int round = 0; pages < 30 && round < 2000; ++round) {
        auto const c = compress(make_page(rng, round), 3);
        if (!(c[1] & 0x80) || (c[2] & SEQLZ_LIT_CODE_MASK) != SEQLZ_LIT_OWN) {
            continue;
        }
        ++pages;
        auto const at = SEQLZ_LIT_HEADER(size_width(c));
        for (auto q = 8 * at; q < 8 * std::min<std::size_t>(c.size(), at + 160); ++q) {
            auto bad = c;
            bad[q / 8] = static_cast<unsigned char>(bad[q / 8] ^ (0x80U >> (q % 8)));
            check_same(r.get(), bad);
        }
    }
    CHECK(pages == 30);
}

TEST_CASE("seqlz_ref: damaged pages are valid or invalid for both decoders alike") {
    auto const r = make_ref();
    auto rng = std::mt19937_64(43);
    for (int round = 0; round < 1000; ++round) {
        CAPTURE(round);
        auto const page = compress(make_page(rng, round), 1U + static_cast<unsigned>(round) % 3U);
        // each damage on its own copy of the page
        auto c = page;
        for (int f = 0; f < 1 + round % 3; ++f) { // bits flipped
            c[rng() % c.size()] ^= static_cast<unsigned char>(1U << (rng() % 8));
        }
        check_same(r.get(), c);
        c = page; // cut short
        c.resize(rng() % c.size());
        check_same(r.get(), c);
        c = page; // bytes appended, which a valid page ignores
        for (int k = 0; k < 1 + round % 9; ++k) {
            c.push_back(static_cast<unsigned char>(rng()));
        }
        check_same(r.get(), c);
        c = page; // a byte replaced, often in the headers
        c[rng() % std::min<std::size_t>(c.size(), 1U + static_cast<unsigned>(round) % 24U)] =
            static_cast<unsigned char>(rng());
        check_same(r.get(), c);
    }
}

TEST_CASE("seqlz_ref: tables that are no complete prefix code are refused") {
    auto r = std::make_unique<seqlz_ref>();
    auto t = format_tables();
    CHECK(seqlz_ref_init(r.get(), &t) == 0);
    // one code a bit longer leaves a gap
    auto tok = std::vector<unsigned char>(seqlz_default_lengths.token, seqlz_default_lengths.token + SEQLZ_TOKEN_SYMBOLS + 1);
    for (auto& l : tok) {
        if (l != 0) {
            ++l;
            break;
        }
    }
    t.tok = tok.data();
    CHECK(seqlz_ref_init(r.get(), &t) == -1);
}

TEST_CASE("seqlz_ref: a page of literals only has no bits, and as many literals as the page") {
    auto const r = make_ref();
    auto out = std::vector<unsigned char>(SEQLZ_BLOCK_SIZE);
    auto const good = literals_only(SEQLZ_BLOCK_SIZE);
    REQUIRE(seqlz_ref_decode(r.get(), good.data(), good.size(), out.data()) == 0);
    CHECK(out[7] == 49);
    check_same(r.get(), good);
    for (auto const& bad : {literals_only(SEQLZ_BLOCK_SIZE - 1), one_sequence(*r, 0), one_sequence(*r, 1)}) {
        CHECK(seqlz_ref_decode(r.get(), bad.data(), bad.size(), out.data()) == -1);
        check_same(r.get(), bad);
    }
}

TEST_CASE("seqlz_ref: a page ends where its bits end, the rest of the last byte 0") {
    auto const r = make_ref();
    auto out = std::vector<unsigned char>(SEQLZ_BLOCK_SIZE);
    auto padding = 0U;
    auto const good = one_match(*r, &padding);
    REQUIRE(seqlz_ref_decode(r.get(), good.data(), good.size(), out.data()) == 0);
    CHECK(out.back() == 7);
    auto longer = good;
    longer.push_back(0);
    CHECK(seqlz_ref_decode(r.get(), longer.data(), longer.size(), out.data()) == -1);
    check_same(r.get(), longer);
    // a bit set after the page's bits
    REQUIRE(padding > 0);
    auto set_bit = good;
    set_bit.back() = static_cast<unsigned char>(set_bit.back() | 1U);
    CHECK(seqlz_ref_decode(r.get(), set_bit.data(), set_bit.size(), out.data()) == -1);
    check_same(r.get(), set_bit);

    // the compressor's pages, raw and coded, with one byte more, of either value
    auto rng = std::mt19937_64(126);
    for (int round = 0; round < 20; ++round) {
        auto const c = compress(make_page(rng, round % 6), 1U + static_cast<unsigned>(round) % 3U);
        REQUIRE(!check_same(r.get(), c).empty());
        for (unsigned char const extra : {static_cast<unsigned char>(0x00), static_cast<unsigned char>(0xff)}) {
            auto bad = c;
            bad.push_back(extra);
            CHECK(seqlz_ref_decode(r.get(), bad.data(), bad.size(), out.data()) == -1);
            check_same(r.get(), bad);
        }
        // the lowest bit of the last byte set: where that is a bit after the last code, the page is
        // invalid, and both decoders must say the same
        auto flipped = c;
        flipped.back() = static_cast<unsigned char>(flipped.back() ^ 1U);
        check_same(r.get(), flipped);
    }

    // a literal stream one byte longer than its codes: stream 0's size one more, a 0 byte after it
    auto tried = 0;
    for (int round = 0; tried < 10; ++round) {
        CAPTURE(round);
        auto const c = compress(make_page(rng, 5), 2);
        auto const w = size_width(c);
        auto S = std::vector<unsigned int>(8);
        for (unsigned int j = 0; j < 8; ++j) {
            for (unsigned int i = 0; i < w; ++i) {
                auto const q = j * w + i;
                S[j] |= ((c[3 + q / 8] >> (q % 8)) & 1U) << i;
            }
        }
        if (S[0] + 1 >= 1U << w) {
            continue;
        }
        ++tried;
        ++S[0];
        auto bad = c;
        for (unsigned int q = 0; q < 8 * w; ++q) {
            auto const bitv = (S[q / w] >> (q % w)) & 1U;
            bad[3 + q / 8] = static_cast<unsigned char>((bad[3 + q / 8] & ~(1U << (q % 8))) | bitv << (q % 8));
        }
        bad.insert(bad.begin() + 3 + w + S[0] - 1, 0);
        CHECK(seqlz_ref_decode(r.get(), bad.data(), bad.size(), out.data()) == -1);
        check_same(r.get(), bad);
        // the lowest bit of stream 0's last byte set: where that is a bit after its last code, the
        // page is invalid, and both decoders must say the same
        auto flipped = c;
        flipped[3 + w + S[0] - 2] = static_cast<unsigned char>(flipped[3 + w + S[0] - 2] ^ 1U);
        check_same(r.get(), flipped);
    }
}

TEST_CASE("seqlz_ref: pages with a literal table of their own, and tables invalid by one rule") {
    // Runs before the bytes that the fast decoder takes two at a time with the lengths, 3 and 1, or on
    // their own, 97 and 254; each damage makes the page invalid, for both decoders.
    auto const r = make_ref();
    auto out = std::vector<unsigned char>(SEQLZ_BLOCK_SIZE);
    for (auto const& [x, y] : {std::pair{3U, 5U}, std::pair{97U, 98U}, std::pair{0U, 255U}}) {
        CAPTURE(x);
        // x gets code 0, y code 1
        auto code = seqlz_ref_code{};
        code.count[1] = 2;
        code.sym[0] = static_cast<unsigned short>(x);
        code.sym[1] = static_cast<unsigned short>(y);
        for (unsigned int n = 16; n < 120; ++n) {
            CAPTURE(n);
            auto const literal = [&](unsigned int k) {
                return (k + 1) * 2654435761U >> 31 ? y : x;
            };
            auto padding = 0U;
            auto const good = coded_literals(*r, n, literal, code, make_own_table(*r, x, y, own_damage::none, &padding));
            auto const page = check_same(r.get(), good);
            REQUIRE(page.size() == SEQLZ_BLOCK_SIZE);
            for (unsigned int k = 0; k < SEQLZ_BLOCK_SIZE; ++k) {
                REQUIRE(page[k] == literal(std::min(k, n - 1)));
            }
            for (auto const d : {own_damage::overfull, own_damage::above_255, own_damage::padding_bit}) {
                if (d == own_damage::padding_bit && padding == 0) {
                    continue;
                }
                auto unused = 0U;
                auto const bad = coded_literals(*r, n, literal, code, make_own_table(*r, x, y, d, &unused));
                CHECK(seqlz_ref_decode(r.get(), bad.data(), bad.size(), out.data()) == -1);
                check_same(r.get(), bad);
            }
            // the page ends in the table
            auto const at = SEQLZ_LIT_HEADER(5U + ((good[2] >> 4) & 7U));
            auto const cut = std::vector<unsigned char>(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(at) + 1);
            CHECK(seqlz_ref_decode(r.get(), cut.data(), cut.size(), out.data()) == -1);
            check_same(r.get(), cut);
        }
    }
}

TEST_CASE("seqlz_ref: literal streams that end at every place of a byte, their padding read from the page") {
    // The decoder once read a stream's last padding bit from its 64 bits, where the stream's last bit is
    // the 1 that marks how far it read when its last 8 bytes are in them; real pages hit that 3 times in
    // 60 000. It takes codes of 9 and of 10 bits: 57 bits after the last refill are 5 codes of 10 bits
    // and 7 bits used of the first byte, which codes of one even length never give.
    auto const r = make_ref();
    for (unsigned int seed = 0; seed < 4; ++seed) {
        CAPTURE(seed);
        for (unsigned int n = 300; n < 600; ++n) {
            CAPTURE(n);
            check_same(r.get(), coded_literals(*r, n, [seed](unsigned int k) {
                           return ((k + 1) * 2654435761U + seed * 40503U) >> 31 ? 0xffU : 0x71U;
                       }));
        }
    }
    for (unsigned int b : {0x65U, 0x71U, 0x00U, 0xffU}) {
        CAPTURE(b);
        for (unsigned int n = 16; n + 40 <= SEQLZ_BLOCK_SIZE && n < 1200; ++n) {
            CAPTURE(n);
            auto const page = check_same(r.get(), coded_run(*r, n, b));
            REQUIRE(page.size() == SEQLZ_BLOCK_SIZE);
            CHECK(std::all_of(page.begin(), page.end(), [&](unsigned char x) {
                return x == b;
            }));
        }
    }
}

TEST_CASE("seqlz_ref: coded literals need a code up to 8 and every code inside its stream") {
    auto const r = make_ref();
    auto rng = std::mt19937_64(47);
    auto out = std::vector<unsigned char>(SEQLZ_BLOCK_SIZE);
    auto tried = 0;
    for (int round = 0; tried < 20; ++round) {
        CAPTURE(round);
        auto const c = compress(make_page(rng, 5), 2);
        REQUIRE((c[1] & 0x80) != 0);
        // a code of the literals above the page's own table, 9 to 15
        for (unsigned int b2 : {(c[2] & ~15U) | 9U, (c[2] & ~15U) | 15U}) {
            auto bad = c;
            bad[2] = static_cast<unsigned char>(b2);
            CHECK(seqlz_ref_decode(r.get(), bad.data(), bad.size(), out.data()) == -1);
            check_same(r.get(), bad);
        }
        // one byte of stream 0 given to stream 1: the same bytes, but stream 0's last code is outside
        auto const w = size_width(c);
        auto S = std::vector<unsigned int>(8);
        for (unsigned int j = 0; j < 8; ++j) {
            for (unsigned int i = 0; i < w; ++i) {
                auto const q = j * w + i;
                S[j] |= ((c[3 + q / 8] >> (q % 8)) & 1U) << i;
            }
        }
        if (S[0] == 0 || S[1] + 1 >= 1U << w) {
            continue;
        }
        ++tried;
        --S[0];
        ++S[1];
        auto bad = c;
        for (unsigned int q = 0; q < 8 * w; ++q) {
            auto const bitv = (S[q / w] >> (q % w)) & 1U;
            bad[3 + q / 8] = static_cast<unsigned char>((bad[3 + q / 8] & ~(1U << (q % 8))) | bitv << (q % 8));
        }
        CHECK(seqlz_ref_decode(r.get(), bad.data(), bad.size(), out.data()) == -1);
        check_same(r.get(), bad);
    }
}

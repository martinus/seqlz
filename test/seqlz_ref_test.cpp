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

std::vector<unsigned char> compress(std::vector<unsigned char> const& page) {
    auto st = std::make_unique<seqlz_state>();
    auto c = std::vector<unsigned char>(SEQLZ_COMPRESS_BOUND);
    c.resize(seqlz_compress(page.data(), c.data(), st.get()));
    return c;
}

// A page of PAGE raw literals with a token that takes them all, with class c and the offset bits of
// class 1 if c is 1: the last sequence as it was before it lost its token. Invalid.
std::vector<unsigned char> one_sequence(seqlz_ref const& r, unsigned int c) {
    auto w = bit_writer{};
    w.token(r.tok, 15 + 512 * c);
    if (c == 1) {
        w.put(1, 4);
    }
    w.value(r.val, SEQLZ_BLOCK_SIZE - 15U); // ll = 15 + value() = PAGE
    auto c_page = literals_only(SEQLZ_BLOCK_SIZE);
    c_page.insert(c_page.end(), w.bytes.begin(), w.bytes.end());
    return c_page;
}

// A page of a few literals, all 7, and a match of the rest of the page from 1 back, the repeat offset a page
// starts with. As many literals as it takes to leave bits in the last byte, which depends on the tables'
// codes. *padding gets the bits left.
std::vector<unsigned char> one_match(seqlz_ref const& r, unsigned int* padding) {
    for (unsigned int ll = 1; ll < 15; ++ll) { // 15 and more need a length value
        auto w = bit_writer{};
        w.token(r.tok, ll + 16 * 31);
        w.value(r.val, SEQLZ_BLOCK_SIZE - ll - 35U); // ml = 35 + value() = PAGE - ll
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
    auto out = std::vector<unsigned char>(SEQLZ_BLOCK_SIZE);
    REQUIRE(seqlz_ref_decode(r.get(), example.data(), example.size(), out.data()) == 0);
    for (std::size_t k = 0; k < out.size(); ++k) {
        REQUIRE(out[k] == (k % 2 ? 'b' : 'a'));
    }
    // without the last byte the match is cut, and the last sequence has no token: token 0 after the
    // match, as the page had before, is invalid
    auto const shorter = cut(example, 8);
    CHECK(seqlz_ref_decode(r.get(), shorter.data(), shorter.size(), out.data()) == -1);
    // token 0 has no code: the escape and the 12 bits of 0
    auto with_token = shorter;
    with_token.insert(with_token.end(), {0x64, 0x00, 0x00});
    CHECK(seqlz_ref_decode(r.get(), with_token.data(), with_token.size(), out.data()) == -1);
}

TEST_CASE("seqlz_ref: blocks of 16 KiB, which only the reference decoders read") {
    auto const size = 1U << SEQLZ_MAX_BLOCK_BITS;
    auto r = std::make_unique<seqlz_ref>();
    auto const t = format_tables();
    REQUIRE(seqlz_ref_init(r.get(), &t, SEQLZ_MAX_BLOCK_BITS) == 0);
    CHECK(seqlz_ref_init(std::make_unique<seqlz_ref>().get(), &t, 13) == -1);
    auto const decodes_to = [&](octets const& c, octets const& want) {
        auto out = octets(size);
        return seqlz_ref_decode(r.get(), c.data(), c.size(), out.data()) == 0 && out == want;
    };
    // the second example of docs/format.md, ab 8192 times
    auto ab = octets(size);
    for (std::size_t k = 0; k < ab.size(); ++k) {
        ab[k] = k % 2 ? 'b' : 'a';
    }
    CHECK(decodes_to(example_16k, ab));
    CHECK_FALSE(decodes_to(cut(example_16k, example_16k.size() - 1), ab));
    // a block of one size is none of the other
    CHECK_FALSE(valid(*make_ref(), example_16k));
    CHECK_FALSE(decodes_to(example, ab));

    // an offset of 14 bits: 10 000 literals, then the rest of the block from 9999 back; and from 10 001 back, a
    // byte before the block
    auto rng = std::mt19937_64(16);
    auto literals = octets(10000);
    std::generate(literals.begin(), literals.end(), [&] {
        return static_cast<unsigned char>(rng());
    });
    auto const far = [&](unsigned int off) {
        auto w = bit_writer{};
        w.token(r->tok, 15 + 16 * 31 + 512 * 3);
        w.put(off, SEQLZ_MAX_BLOCK_BITS);
        w.value(r->val, 10000 - 15);
        w.value(r->val, size - 10000 - 35);
        return raw_block(literals, w.bytes);
    };
    auto page = literals;
    while (page.size() < size) {
        page.push_back(page[page.size() - 9999]);
    }
    CHECK(decodes_to(far(9999), page));
    CHECK_FALSE(decodes_to(far(10001), page));

    // coded literals only, whose stream sizes have 12 bits, as they are and as deltas
    auto const none = octets{};
    for (auto const deltas : {false, true}) {
        CAPTURE(deltas);
        auto stored = octets(size);
        std::generate(stored.begin(), stored.end(), [&] {
            return static_cast<unsigned char>(rng() % 20);
        });
        auto want = stored;
        for (std::size_t k = 16; deltas && k < want.size(); ++k) {
            want[k] = static_cast<unsigned char>(want[k] ^ want[k - 8]);
        }
        auto const c = coded_block(*r, stored, deltas, {}, &none);
        CHECK(size_width(header_count(c)) == 12);
        CHECK(decodes_to(c, want));
        CHECK_FALSE(decodes_to(cut(c, c.size() - 1), want));
    }
}

TEST_CASE("seqlz_ref: the compressor's pages decode the same with both decoders, raw and coded literals") {
    auto const r = make_ref();
    auto rng = std::mt19937_64(41);
    auto coded = 0;
    for (int round = 0; round < 300; ++round) {
        CAPTURE(round);
        auto const page = make_page(rng, round);
        auto const c = compress(page);
        coded += (c[1] & 0x80) != 0;
        REQUIRE(decode_all(*r, c) == page);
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
        auto const c = compress(page);
        REQUIRE(decode_all(*r, c) == page);
        if ((c[1] & 0x80) == 0 || (c[2] & SEQLZ_LIT_DELTA) == 0) {
            continue;
        }
        ++deltas[static_cast<std::size_t>(round % 3)];
        for (auto q = 0U; q < 8U; ++q) {
            decode_all(*r, with_bit_flipped(c, 2, q));
            decode_all(*r, with_bit_flipped(c, 3, q));
        }
    }
    CHECK(deltas[0] == 20);
    CHECK(deltas[1] == 20);
    CHECK(deltas[2] > 10);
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
            auto at = std::size_t{0};
            for (auto const& s : seq) {
                at += s.literals;
                for (auto const end = at + s.match; at < end; ++at) {
                    page[at] = page[at - s.offset];
                }
            }
            seq.push_back({static_cast<u16>(page.size() - at), 0, 0});
            auto c = std::vector<unsigned char>(SEQLZ_COMPRESS_BOUND);
            c.resize(seqlz_encode(st.get(), seq.data(), static_cast<unsigned>(seq.size()), page.data(), c.data()));
            REQUIRE(c.size() > 3);
            REQUIRE((c[1] & 0x80) != 0);
            REQUIRE((c[2] & SEQLZ_LIT_DELTA) != 0);
            CHECK(decode_all(*r, c) == page);
        }
    }
}

TEST_CASE("seqlz_ref: damaged pages are valid or invalid for both decoders alike") {
    auto const r = make_ref();
    auto rng = std::mt19937_64(43);
    for (int round = 0; round < 1000; ++round) {
        CAPTURE(round);
        auto const page = compress(make_page(rng, round));
        // each damage on its own copy of the page
        auto c = page;
        for (int f = 0; f < 1 + round % 3; ++f) { // bits flipped
            c[rng() % c.size()] ^= static_cast<unsigned char>(1U << (rng() % 8));
        }
        decode_all(*r, c);
        c = page; // cut short
        c.resize(rng() % c.size());
        decode_all(*r, c);
        c = page; // bytes appended, which a valid page ignores
        for (int k = 0; k < 1 + round % 9; ++k) {
            c.push_back(static_cast<unsigned char>(rng()));
        }
        decode_all(*r, c);
        c = page; // a byte replaced, often in the headers
        c[rng() % std::min<std::size_t>(c.size(), 1U + static_cast<unsigned>(round) % 24U)] =
            static_cast<unsigned char>(rng());
        decode_all(*r, c);
    }
}

TEST_CASE("seqlz_ref: tables that are no complete prefix code are refused") {
    auto r = std::make_unique<seqlz_ref>();
    auto t = format_tables();
    CHECK(seqlz_ref_init(r.get(), &t, SEQLZ_BLOCK_BITS) == 0);
    // one code a bit longer leaves a gap
    auto tok = std::vector<unsigned char>(seqlz_default_lengths.token, seqlz_default_lengths.token + SEQLZ_TOKEN_SYMBOLS + 1);
    for (auto& l : tok) {
        if (l != 0) {
            ++l;
            break;
        }
    }
    t.tok = tok.data();
    CHECK(seqlz_ref_init(r.get(), &t, SEQLZ_BLOCK_BITS) == -1);
}

TEST_CASE("seqlz_ref: a page of literals only has no bits, and as many literals as the page") {
    auto const r = make_ref();
    auto out = std::vector<unsigned char>(SEQLZ_BLOCK_SIZE);
    auto const good = literals_only(SEQLZ_BLOCK_SIZE);
    REQUIRE(seqlz_ref_decode(r.get(), good.data(), good.size(), out.data()) == 0);
    CHECK(out[7] == 49);
    decode_all(*r, good);
    for (auto const& bad : {literals_only(SEQLZ_BLOCK_SIZE - 1), one_sequence(*r, 0), one_sequence(*r, 1)}) {
        CHECK(seqlz_ref_decode(r.get(), bad.data(), bad.size(), out.data()) == -1);
        decode_all(*r, bad);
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
    decode_all(*r, longer);
    // a bit set after the page's bits
    REQUIRE(padding > 0);
    auto set_bit = good;
    set_bit.back() = static_cast<unsigned char>(set_bit.back() | 1U);
    CHECK(seqlz_ref_decode(r.get(), set_bit.data(), set_bit.size(), out.data()) == -1);
    decode_all(*r, set_bit);

    // the compressor's pages, raw and coded, with one byte more, of either value
    auto rng = std::mt19937_64(126);
    for (int round = 0; round < 20; ++round) {
        auto const c = compress(make_page(rng, round % 6));
        REQUIRE(!decode_all(*r, c).empty());
        for (unsigned char const extra : {static_cast<unsigned char>(0x00), static_cast<unsigned char>(0xff)}) {
            auto bad = c;
            bad.push_back(extra);
            CHECK(seqlz_ref_decode(r.get(), bad.data(), bad.size(), out.data()) == -1);
            decode_all(*r, bad);
        }
        // the lowest bit of the last byte set: where that is a bit after the last code, the page is
        // invalid, and both decoders must say the same
        auto flipped = c;
        flipped.back() = static_cast<unsigned char>(flipped.back() ^ 1U);
        decode_all(*r, flipped);
    }

    // a literal stream one byte longer than its codes: stream 0's size one more, a 0 byte after it
    auto tried = 0;
    for (int round = 0; tried < 10; ++round) {
        CAPTURE(round);
        auto const c = compress(make_page(rng, 5));
        auto const w = size_width(header_count(c));
        auto const size = stream_size(c, 0);
        if (size + 1 >= 1U << w) {
            continue;
        }
        ++tried;
        auto bad = c;
        set_stream_size(bad, 0, size + 1);
        bad.insert(bad.begin() + 3 + w + size, 0);
        CHECK(seqlz_ref_decode(r.get(), bad.data(), bad.size(), out.data()) == -1);
        decode_all(*r, bad);
        // the lowest bit of stream 0's last byte set: where that is a bit after its last code, the
        // page is invalid, and both decoders must say the same
        auto flipped = c;
        flipped[3 + w + size - 1] = static_cast<unsigned char>(flipped[3 + w + size - 1] ^ 1U);
        decode_all(*r, flipped);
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
            auto stored = octets(n);
            for (unsigned int k = 0; k < n; ++k) {
                stored[k] = ((k + 1) * 2654435761U + seed * 40503U) >> 31 ? 0xff : 0x71;
            }
            decode_all(*r, coded_block(*r, stored));
        }
    }
    for (unsigned int b : {0x65U, 0x71U, 0x00U, 0xffU}) {
        CAPTURE(b);
        for (unsigned int n = 16; n + 40 <= SEQLZ_BLOCK_SIZE && n < 1200; ++n) {
            CAPTURE(n);
            auto const page = decode_all(*r, coded_block(*r, octets(n, static_cast<unsigned char>(b))));
            REQUIRE(page.size() == SEQLZ_BLOCK_SIZE);
            CHECK(std::all_of(page.begin(), page.end(), [&](unsigned char x) {
                return x == b;
            }));
        }
    }
}

TEST_CASE("seqlz_ref: coded literals need a byte 2 up to 15 and every code inside its stream") {
    auto const r = make_ref();
    auto rng = std::mt19937_64(47);
    auto out = std::vector<unsigned char>(SEQLZ_BLOCK_SIZE);
    auto tried = 0;
    for (int round = 0; tried < 20; ++round) {
        CAPTURE(round);
        auto const c = compress(make_page(rng, 5));
        REQUIRE((c[1] & 0x80) != 0);
        // a bit above the one of the deltas
        for (unsigned int b2 : {c[2] | 0x10U, c[2] | 0x80U}) {
            auto bad = c;
            bad[2] = static_cast<unsigned char>(b2);
            CHECK(seqlz_ref_decode(r.get(), bad.data(), bad.size(), out.data()) == -1);
            decode_all(*r, bad);
        }
        // one byte of stream 0 given to stream 1: the same bytes, but stream 0's last code is outside
        auto const s0 = stream_size(c, 0);
        auto const s1 = stream_size(c, 1);
        if (s0 == 0 || s1 + 1 >= 1U << size_width(header_count(c))) {
            continue;
        }
        ++tried;
        auto bad = c;
        set_stream_size(bad, 0, s0 - 1);
        set_stream_size(bad, 1, s1 + 1);
        CHECK(seqlz_ref_decode(r.get(), bad.data(), bad.size(), out.data()) == -1);
        decode_all(*r, bad);
    }
}

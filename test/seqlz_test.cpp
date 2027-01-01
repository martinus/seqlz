// SPDX-License-Identifier: MIT OR GPL-2.0-only
// seqlz.h is C, written for the kernel
extern "C" {
#include "seqlz.h"
}

#include "seqlz_train.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <random>
#include <set>
#include <string_view>
#include <vector>

#include <sys/mman.h>
#include <unistd.h>

namespace {

constexpr unsigned page_size = SEQLZ_BLOCK_SIZE;
// zram's huge_class_size, from which on a page is stored as it is (docs/plan.md §3.1)
constexpr unsigned zram_huge = 3625U;

// The start of a compressed page (docs/format.md): a u16, SEQLZ_LIT_CODED if its literals are coded, and
// their number. Then, if they are coded, a byte with the literal table and whether they are deltas, and the
// sizes of the 8 streams, size_width() bits each.
bool lits_coded(std::vector<unsigned char> const& c) {
    return (c[1] & SEQLZ_LIT_CODED >> 8) != 0;
}

unsigned lits_count(std::vector<unsigned char> const& c) {
    return (c[0] | static_cast<unsigned>(c[1]) << 8) & ~SEQLZ_LIT_CODED;
}

unsigned lit_set(std::vector<unsigned char> const& c) {
    return c[2] & (SEQLZ_LIT_SETS - 1);
}

bool lit_deltas(std::vector<unsigned char> const& c) {
    return lits_coded(c) && (c[2] & SEQLZ_LIT_DELTA) != 0;
}

unsigned size_width(std::vector<unsigned char> const& c) {
    return static_cast<unsigned>(std::bit_width(((lits_count(c) + 7) / 8 * 10 + 7) / 8));
}

std::size_t lit_header(std::vector<unsigned char> const& c) {
    return 3 + size_width(c);
}

// the size of literal stream st: size_width() bits from bit st * size_width() of the bytes from byte 3 on
unsigned stream_size(std::vector<unsigned char> const& c, unsigned st) {
    auto v = 0U;
    for (unsigned i = 0; i < size_width(c); ++i) {
        auto const bit = st * size_width(c) + i;
        v |= ((c[3 + bit / 8] >> (bit % 8)) & 1U) << i;
    }
    return v;
}

void set_stream_size(std::vector<unsigned char>& c, unsigned st, unsigned size) {
    for (unsigned i = 0; i < size_width(c); ++i) {
        auto const bit = st * size_width(c) + i;
        auto const mask = static_cast<unsigned char>(1U << (bit % 8));
        auto& b = c[3 + bit / 8];
        b = static_cast<unsigned char>((size >> i) & 1U ? b | mask : b & ~mask);
    }
}

// the bytes of a page's literals, and of its sequences behind them
std::size_t literal_bytes(std::vector<unsigned char> const& c) {
    if (!lits_coded(c)) {
        return lits_count(c);
    }
    auto sum = 0U;
    for (unsigned st = 0; st < SEQLZ_LIT_STREAMS; ++st) {
        sum += stream_size(c, st);
    }
    return sum;
}

std::vector<unsigned char> sequence_bytes(std::vector<unsigned char> const& c) {
    auto const at = (lits_coded(c) ? lit_header(c) : 2) + literal_bytes(c);
    return {c.begin() + static_cast<std::ptrdiff_t>(at), c.end()};
}

struct seqlz_page {
    std::vector<unsigned char> bytes;
    std::vector<seqlz_sequence> sequences;
    std::vector<unsigned char> literals;
};

// A page built from random sequences, so the sequences that describe it are known. kind picks what
// dominates: 0 short offsets 1 to 7, 1 repeat offsets, 2 long runs, 3 anything.
seqlz_page random_seqlz_page(std::mt19937_64& rng, int kind) {
    auto p = seqlz_page{};
    auto last = std::array<unsigned, 3>{1, 4, 8};
    while (true) {
        auto const room = page_size - p.bytes.size();
        auto lit = static_cast<unsigned>(rng() % (kind == 2 ? 3 : 20));
        if (rng() % 16 == 0) {
            lit += static_cast<unsigned>(rng() % 300);
        }
        if (p.bytes.empty() && lit == 0) {
            lit = 1;
        }
        if (lit + 4 > room || rng() % 200 == 0) {
            // the last sequence: literals up to the end of the page
            auto s = seqlz_sequence{static_cast<unsigned short>(room), 0, 0};
            for (std::size_t i = 0; i < room; ++i) {
                auto const b = static_cast<unsigned char>(rng());
                p.bytes.push_back(b);
                p.literals.push_back(b);
            }
            p.sequences.push_back(s);
            return p;
        }
        for (unsigned i = 0; i < lit; ++i) {
            auto const b = static_cast<unsigned char>(rng() % 4 == 0 ? 0 : rng());
            p.bytes.push_back(b);
            p.literals.push_back(b);
        }
        auto const have = static_cast<unsigned>(p.bytes.size());
        auto off = 0U;
        switch (kind) {
        case 0:
            off = 1 + static_cast<unsigned>(rng() % 7);
            break;
        case 1:
            off = last[rng() % 3];
            break;
        default:
            off = 1 + static_cast<unsigned>(rng() % have);
            break;
        }
        off = std::min(off, have);
        auto const max_len = static_cast<unsigned>(page_size - p.bytes.size());
        auto len = 4 + static_cast<unsigned>(rng() % (kind == 2 ? 3000 : 40));
        len = std::min(len, max_len);
        if (len < 4) {
            continue;
        }
        for (unsigned i = 0; i < len; ++i) {
            p.bytes.push_back(p.bytes[p.bytes.size() - off]);
        }
        last = {off, last[0], last[1]};
        p.sequences.push_back(seqlz_sequence{
            static_cast<unsigned short>(lit), static_cast<unsigned short>(len), static_cast<unsigned short>(off)});
        if (p.bytes.size() == page_size) {
            // ended with a match: an empty last sequence
            p.sequences.push_back(seqlz_sequence{0, 0, 0});
            return p;
        }
    }
}

// page compressed
std::vector<unsigned char> compress(seqlz_state& st, std::vector<unsigned char> const& page) {
    // exactly as large as it has to be, so that ASan sees any write past it
    auto c = std::vector<unsigned char>(SEQLZ_COMPRESS_BOUND);
    auto const len = seqlz_compress(page.data(), c.data(), &st);
    REQUIRE(len > 0);
    REQUIRE(len <= c.size());
    return {c.begin(), c.begin() + len};
}

// seqlz_encode() of the sequences seq of page, empty if they do not make a page
std::vector<unsigned char>
encode(seqlz_state& st, std::vector<seqlz_sequence> const& seq, std::vector<unsigned char> const& page) {
    auto c = std::vector<unsigned char>(SEQLZ_COMPRESS_BOUND);
    auto const len = seqlz_encode(&st, seq.data(), static_cast<unsigned>(seq.size()), page.data(), c.data());
    REQUIRE(len <= c.size());
    return {c.begin(), c.begin() + len};
}

// the matcher's sequences of page
std::vector<seqlz_sequence> find(seqlz_state& st, std::vector<unsigned char> const& page) {
    auto seq = std::vector<seqlz_sequence>(SEQLZ_MAX_SEQUENCES);
    seq.resize(seqlz_find(&st, page.data(), seq.data()));
    return seq;
}

// seqlz_decompress()'s return value for c, which may be any bytes; out gets the page
int decompress(std::vector<unsigned char> const& c, std::vector<unsigned char>& out) {
    // what an earlier page left there; exactly as large as they have to be, as c is
    auto scratch = std::vector<unsigned char>(SEQLZ_MEM_DECOMPRESS, 0xee);
    out.assign(page_size, 0xa5);
    return seqlz_decompress(c.data(), static_cast<unsigned>(c.size()), out.data(), scratch.data());
}

// c has to decompress to page
void expect_page(std::vector<unsigned char> const& c, std::vector<unsigned char> const& page) {
    auto out = std::vector<unsigned char>();
    REQUIRE(decompress(c, out) == 0);
    CHECK(out == page);
}

// any bytes decompress to a page or to an error
void expect_safe(std::vector<unsigned char> const& c) {
    auto out = std::vector<unsigned char>();
    auto const ret = decompress(c, out);
    CHECK((ret == 0 || ret == -EINVAL));
}

// seqlz_tables_build() into tables of the test's own: the codec's are compiled in
int build(seqlz_lengths const& lengths) {
    auto t = std::make_unique<struct seqlz_tables>();
    return seqlz_tables_build(t.get(), &lengths);
}

} // namespace

TEST_CASE("seqlz: pages from random sequences come back, with every kind of copy") {
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(31);
    for (int round = 0; round < 800; ++round) {
        CAPTURE(round);
        auto const p = random_seqlz_page(rng, round % 4);
        REQUIRE(p.bytes.size() == page_size);
        auto c = encode(*st, p.sequences, p.bytes);
        REQUIRE(!c.empty());
        expect_page(c, p.bytes);
        // and a byte less is not a valid page
        c.pop_back();
        auto out = std::vector<unsigned char>();
        CHECK(decompress(c, out) == -EINVAL);
    }
}

TEST_CASE("seqlz: the largest length value a page needs is the last length symbol") {
    auto extra = 0U;
    // ll - 15 of all literals but a last match of 4 bytes, and ml - 35 of a match of all but the first byte
    CHECK(seqlz_len_symbol(page_size - 4 - SEQLZ_LL_CAP, &extra) == SEQLZ_LEN_SYMBOLS - 1);
    CHECK(extra == SEQLZ_BLOCK_BITS - 1);
    CHECK(seqlz_len_symbol(page_size - 1 - 4 - SEQLZ_ML_CAP, &extra) == SEQLZ_LEN_SYMBOLS - 1);
    // the direct symbols end at 15, the ranges start at 16
    CHECK(seqlz_len_symbol(15, &extra) == 15);
    CHECK(extra == 0);
    CHECK(seqlz_len_symbol(16, &extra) == 16);
    CHECK(extra == 4);
}

TEST_CASE("seqlz: the token holds ll and ml - 4 up to their caps and the offset class") {
    auto constexpr ml_shift = SEQLZ_LL_BITS, cls_shift = SEQLZ_LL_BITS + SEQLZ_ML_BITS;
    CHECK(seqlz_token(0, 4, 0) == 0);
    CHECK(seqlz_token(2, 7, 1) == 2 + (3U << ml_shift) + (1U << cls_shift));
    CHECK(seqlz_token(SEQLZ_LL_CAP - 1, SEQLZ_ML_CAP + 3, 2) ==
          SEQLZ_LL_CAP - 1 + ((SEQLZ_ML_CAP - 1) << ml_shift) + (2U << cls_shift));
    CHECK(seqlz_token(SEQLZ_LL_CAP, SEQLZ_ML_CAP + 4, 0) == SEQLZ_LL_CAP + (SEQLZ_ML_CAP << ml_shift));
    CHECK(seqlz_token(4000, 3000, 2) == SEQLZ_LL_CAP + (SEQLZ_ML_CAP << ml_shift) + (2U << cls_shift));
    CHECK(seqlz_off_class(9, 9) == 0);
    CHECK(SEQLZ_RAW_BITS(0) == 0);
    // offset 2 in 1 raw bit, the offset divided by 2
    CHECK(seqlz_off_class(2, 9) == 1);
    CHECK(SEQLZ_RAW_BITS(1) == 1);
    CHECK(seqlz_off_class(1, 9) == 2);
    CHECK(SEQLZ_RAW_BITS(2) == 8);
    CHECK(seqlz_off_class(3, 9) == 2);
    CHECK(seqlz_off_class(255, 9) == 2);
    CHECK(seqlz_off_class(257, 9) == 3);
    CHECK(SEQLZ_RAW_BITS(3) == SEQLZ_BLOCK_BITS);
    CHECK(seqlz_off_class(4095, 9) == 3);
    // the multiples of 8 below 2048, divided by 8
    CHECK(seqlz_off_class(8, 9) == 4);
    CHECK(SEQLZ_RAW_BITS(4) == 5);
    CHECK(seqlz_off_class(248, 9) == 4);
    CHECK(seqlz_off_class(256, 9) == 5);
    CHECK(SEQLZ_RAW_BITS(5) == 8);
    CHECK(seqlz_off_class(2040, 9) == 5);
    CHECK(seqlz_off_class(2048, 9) == 3);
    CHECK(seqlz_off_class(4088, 9) == 3);
    CHECK(seqlz_off_class(2, 2) == 0);
    CHECK(seqlz_off_class(4088, 4088) == 0);
}

TEST_CASE("seqlz: a sequence with long lengths and a large offset needs more bits than one refill") {
    // 1100 literals (value 1085, 10 extra bits), a match of 2100 (value 2081, 11 extra bits) at offset
    // 1050 (12 or 14 raw bits), then literals to the end of the page: token, two codes and 33 or 35 more
    // bits in one sequence
    auto rng = std::mt19937_64(41);
    auto p = seqlz_page{};
    for (int i = 0; i < 1100; ++i) {
        p.bytes.push_back(static_cast<unsigned char>(rng()));
    }
    p.literals = p.bytes;
    for (int i = 0; i < 2100; ++i) {
        p.bytes.push_back(p.bytes[p.bytes.size() - 1050]);
    }
    for (unsigned i = 0; i < page_size - 3200; ++i) {
        auto const b = static_cast<unsigned char>(rng());
        p.bytes.push_back(b);
        p.literals.push_back(b);
    }
    p.sequences = {{1100, 2100, 1050}, {page_size - 3200, 0, 0}};
    auto st = std::make_unique<seqlz_state>();
    auto const c = encode(*st, p.sequences, p.bytes);
    REQUIRE(!c.empty());
    expect_page(c, p.bytes);
}

TEST_CASE("seqlz: tables that are no prefix code are rejected") {
    auto l = seqlz_default_lengths;
    CHECK(build(l) == 0);
    l.value[0] = SEQLZ_VALUE_BITS + 1;
    CHECK(build(l) == -EINVAL);
    l = seqlz_default_lengths;
    l.value[0] = 1; // together with the others more codes than fit: over-subscribed
    l.value[1] = 1;
    l.value[2] = 1;
    CHECK(build(l) == -EINVAL);
    l = seqlz_default_lengths;
    std::memset(l.value, 0, sizeof(l.value)); // no code at all
    CHECK(build(l) == -EINVAL);
    // A complete code: the tokens with SEQLZ_TOKEN_BITS (n) bits, then the first ones n - 1 bits, then
    // n - 2, until they fill the table of 2^n entries exactly.
    constexpr auto n = static_cast<unsigned char>(SEQLZ_TOKEN_BITS);
    constexpr auto entries = 1U << n;
    l = seqlz_default_lengths;
    auto complete = [&] {
        // the escape with the longest code it may have, SEQLZ_MAX_ESCAPE_LEN bits, which takes
        // escape_units entries, tokens 3 and on with n bits until 3 entries are left, the others without a
        // code: they take the escape
        constexpr auto e = static_cast<unsigned char>(SEQLZ_MAX_ESCAPE_LEN);
        constexpr auto escape_units = 1U << (n - e);
        std::memset(l.token, 0, sizeof(l.token));
        std::memset(l.token + 3, n, entries - 3 - escape_units);
        l.token[SEQLZ_ESCAPE] = e;
        auto units = entries - 3; // the tokens one entry each, and the escape's
        for (unsigned bits = n - 1U; units < entries; --bits) {
            for (unsigned i = 3; i < sizeof(l.token) && units < entries; ++i) {
                units += 1U << (n - 1U - bits); // one bit shorter, twice the entries
                l.token[i] = static_cast<unsigned char>(bits);
            }
        }
    };
    auto with_bits = [&](unsigned bits, unsigned nth) {
        auto* p = std::find(l.token, l.token + sizeof(l.token), bits);
        for (unsigned k = 0; k < nth; ++k) {
            p = std::find(p + 1, l.token + sizeof(l.token), bits);
        }
        REQUIRE(p != l.token + sizeof(l.token));
        return static_cast<std::size_t>(p - l.token);
    };
    complete();
    CHECK(build(l) == 0);
    l.token[with_bits(n - 1U, 0)] = n;
    CHECK(build(l) == -EINVAL); // a gap of one n-bit code
    complete();
    l.token[with_bits(n, 0)] = n + 1U;
    CHECK(build(l) == -EINVAL); // longer than n bits
    // A complete code, and then one of n + 1 bits more: the Kraft sum over n bits is still complete,
    // only the length check stops the code of n + 1 bits.
    complete();
    auto const a = with_bits(n - 1U, 0), b = with_bits(n - 1U, 1);
    l.token[a] = 0;
    l.token[b] = n - 2U;
    CHECK(build(l) == 0);
    l.token[a] = n + 1U;
    CHECK(build(l) == -EINVAL);
    // a gap: every bit pattern must start a code, the decoder does not check
    l = seqlz_default_lengths;
    auto const shortest = std::min_element(l.value, l.value + SEQLZ_LEN_SYMBOLS);
    *shortest = static_cast<unsigned char>(*shortest + 1);
    CHECK(build(l) == -EINVAL);
}

TEST_CASE("seqlz: any input is safe for the decoder") {
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(37);
    for (int round = 0; round < 3000; ++round) {
        CAPTURE(round);
        std::vector<unsigned char> c;
        if (round % 2 == 0) {
            // random bytes with a plausible header, every other time of coded literals
            c.resize(8 + rng() % 3000);
            for (auto& b : c) {
                b = static_cast<unsigned char>(rng());
            }
            auto const n_lit = rng() % (c.size() - 1); // up to all bytes behind the header
            c[0] = static_cast<unsigned char>(n_lit);
            c[1] = static_cast<unsigned char>(n_lit >> 8 | (round % 4 == 0 ? SEQLZ_LIT_CODED >> 8 : 0U));
            c[2] &= SEQLZ_LIT_DELTA | (SEQLZ_LIT_SETS - 1);
        } else {
            // a valid page with some bits flipped
            auto const p = random_seqlz_page(rng, round % 4);
            c = encode(*st, p.sequences, p.bytes);
            REQUIRE(!c.empty());
            for (int f = 0; f < 3; ++f) {
                c[rng() % c.size()] ^= static_cast<unsigned char>(1U << (rng() % 8));
            }
        }
        expect_safe(c);
    }
}

namespace {

// the literals of a page for its sequences
std::vector<unsigned char> literals_of(std::vector<unsigned char> const& bytes, std::vector<seqlz_sequence> const& seq) {
    auto out = std::vector<unsigned char>();
    std::size_t pos = 0;
    for (auto const& s : seq) {
        out.insert(out.end(),
                   bytes.begin() + static_cast<std::ptrdiff_t>(pos),
                   bytes.begin() + static_cast<std::ptrdiff_t>(pos + s.literals));
        pos += s.literals + s.match;
    }
    return out;
}

} // namespace

TEST_CASE("seqlz: the compressor's pages come back, with a state shared over many pages") {
    // One state for all pages, as zram has one per CPU: nothing of one page may change the next.
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(43);
    for (int round = 0; round < 800; ++round) {
        CAPTURE(round);
        auto const p = random_seqlz_page(rng, round % 4);
        expect_page(compress(*st, p.bytes), p.bytes);
    }
}

TEST_CASE("seqlz: the compressor writes what seqlz_encode writes for seqlz_find's sequences") {
    // two states with the same history, one for each side
    auto a = std::make_unique<seqlz_state>();
    auto b = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(47);
    for (int round = 0; round < 300; ++round) {
        CAPTURE(round);
        auto const p = random_seqlz_page(rng, round % 4);
        CHECK(compress(*b, p.bytes) == encode(*a, find(*a, p.bytes), p.bytes));
    }
}

TEST_CASE("seqlz: the matcher finds a repeat with its whole length") {
    // Random bytes, and bytes 1 to 1 + len again at 62, with other bytes around both copies. The matcher
    // looks at every position of the page. It hashes 5 bytes, so a repeat of 4 is not found.
    auto state = std::make_unique<seqlz_state>();
    auto seq = std::vector<seqlz_sequence>(SEQLZ_MAX_SEQUENCES);
    auto rng = std::mt19937_64(67);
    for (unsigned len = 4; len <= 56; ++len) {
        CAPTURE(len);
        auto bytes = std::vector<unsigned char>(page_size);
        for (auto& b : bytes) {
            b = static_cast<unsigned char>(rng());
        }
        std::copy_n(bytes.begin() + 1, len, bytes.begin() + 62);
        bytes[61] = static_cast<unsigned char>(bytes[0] + 1);
        bytes[62 + len] = static_cast<unsigned char>(bytes[1 + len] + 1);
        auto const n = seqlz_find(state.get(), bytes.data(), seq.data());
        if (len == 4) {
            CHECK(n == 1);
            continue;
        }
        REQUIRE(n == 2);
        CHECK(seq[0].literals == 62);
        CHECK(seq[0].match == len);
        CHECK(seq[0].offset == 61);
    }
}

namespace {

// The page of the book's chapter 9, random_page() in docs/book/facts/ch07_09.c: random bytes, bytes 0 to 63
// again at 64, and 124 to 137 again at 398.
std::vector<unsigned char> late_match_page() {
    auto page = std::vector<unsigned char>(page_size);
    auto seed = 12345U;
    for (auto& b : page) {
        seed = seed * 1103515245U + 12345U;
        b = static_cast<unsigned char>(seed >> 16);
    }
    std::copy_n(page.begin(), 64, page.begin() + 64);
    std::copy_n(page.begin() + 124, 14, page.begin() + 398);
    return page;
}

// The sequence whose match covers byte at of the page, as {where the match starts, its length, its offset}.
std::array<unsigned, 3> match_at(std::vector<seqlz_sequence> const& seq, unsigned n, unsigned at) {
    for (unsigned k = 0, pos = 0; k + 1 < n; ++k) {
        pos += seq[k].literals;
        if (pos <= at && at < pos + seq[k].match) {
            return {pos, seq[k].match, seq[k].offset};
        }
        pos += seq[k].match;
    }
    return {0, 0, 0};
}

} // namespace

TEST_CASE("seqlz: the matcher does not step back into the literals") {
    // Of the match at 64 only position 126 goes into the table, so the copy at 398 is found at 400, and the
    // match starts there: 398 and 399 stay literals, although they repeat 124 and 125.
    auto const page = late_match_page();
    auto state = std::make_unique<seqlz_state>();
    auto seq = std::vector<seqlz_sequence>(SEQLZ_MAX_SEQUENCES);
    auto const n = seqlz_find(state.get(), page.data(), seq.data());
    CHECK(match_at(seq, n, 400) == std::array<unsigned, 3>{400, 12, 400 - 126});
}

TEST_CASE("seqlz: a match is taken as it is found, not a longer one at the next position") {
    // Random bytes. At 2000 a match of 5 bytes from 1950, at 2001 one of 30 bytes from 1900, each with a
    // byte that differs after it and before it.
    auto rng = std::mt19937_64(97);
    auto page = std::vector<unsigned char>(page_size);
    for (auto& b : page) {
        b = static_cast<unsigned char>(rng());
    }
    std::copy_n(page.begin() + 1900, 30, page.begin() + 2001);
    page[2031] = static_cast<unsigned char>(page[1930] ^ 1U);
    page[1899] = static_cast<unsigned char>(page[2000] ^ 1U);
    std::copy_n(page.begin() + 2000, 5, page.begin() + 1950);
    page[1955] = static_cast<unsigned char>(page[2005] ^ 1U);
    auto state = std::make_unique<seqlz_state>();
    auto seq = std::vector<seqlz_sequence>(SEQLZ_MAX_SEQUENCES);
    auto const n = seqlz_find(state.get(), page.data(), seq.data());
    CHECK(match_at(seq, n, 2000) == std::array<unsigned, 3>{2000, 5, 50});
}

TEST_CASE("seqlz: the matcher never takes a position of an earlier page") {
    // The state is shared over the pages, as zram has one per CPU. Page b repeats nothing of its own,
    // only 8 bytes of page a, so it has no match.
    auto seq = std::vector<seqlz_sequence>(SEQLZ_MAX_SEQUENCES);
    auto rng = std::mt19937_64(73);
    auto random_page = [&] {
        auto bytes = std::vector<unsigned char>(SEQLZ_BLOCK_SIZE);
        for (auto& b : bytes) {
            b = static_cast<unsigned char>(rng());
        }
        return bytes;
    };
    auto state = std::make_unique<seqlz_state>();
    for (int round = 0; round < 20; ++round) {
        CAPTURE(round);
        auto const a = random_page();
        REQUIRE(seqlz_find(state.get(), a.data(), seq.data()) == 1);
        auto b = random_page();
        std::copy_n(a.begin() + 500, 8, b.begin() + 1000);
        CHECK(seqlz_find(state.get(), b.data(), seq.data()) == 1);
    }
}

TEST_CASE("seqlz: the matcher reads nothing behind the page") {
    // The page ends where the memory ends, as a page in the kernel can, and the matcher has to look at
    // its last positions: random bytes, which have no match. The mapping is rounded up to the system's
    // pages, which may be smaller than seqlz's, and a page without access follows it.
    auto const ps = static_cast<std::size_t>(sysconf(_SC_PAGESIZE));
    auto const span = (SEQLZ_BLOCK_SIZE + ps - 1) / ps * ps;
    auto* const mem =
        static_cast<unsigned char*>(mmap(nullptr, span + ps, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    REQUIRE(mem != MAP_FAILED);
    REQUIRE(mprotect(mem + span, ps, PROT_NONE) == 0);
    unsigned char* const page = mem + span - SEQLZ_BLOCK_SIZE;
    auto st = std::make_unique<seqlz_state>();
    auto seq = std::vector<seqlz_sequence>(SEQLZ_MAX_SEQUENCES);
    auto c = std::vector<unsigned char>(2 * SEQLZ_BLOCK_SIZE);
    auto rng = std::mt19937_64(79);
    for (int round = 0; round < 20; ++round) {
        for (unsigned k = 0; k < SEQLZ_BLOCK_SIZE; ++k) {
            page[k] = static_cast<unsigned char>(rng());
        }
        CHECK(seqlz_find(st.get(), page, seq.data()) == 1);
        CHECK(seqlz_compress(page, c.data(), st.get()) > 0);
    }
    munmap(mem, span + ps);
}

TEST_CASE("seqlz: the matcher looks at every position, also far behind the last match") {
    // Random bytes with a match of 8 bytes at offset 20 at the start, and at p, 600 to 615 bytes into the
    // page, a repeat of exactly 4 bytes at the same offset, with other bytes around it. Only the check of
    // the last offset finds 4 bytes, and only at p: one position later 3 are left. lz4's step, which
    // grows with the literals since the last match, jumps over most of these positions.
    auto state = std::make_unique<seqlz_state>();
    auto seq = std::vector<seqlz_sequence>(SEQLZ_MAX_SEQUENCES);
    auto rng = std::mt19937_64(71);
    for (unsigned p = 600; p < 616; ++p) {
        CAPTURE(p);
        auto bytes = std::vector<unsigned char>(page_size);
        for (auto& b : bytes) {
            b = static_cast<unsigned char>(rng());
        }
        std::copy_n(bytes.begin() + 4, 8, bytes.begin() + 24);
        bytes[23] = static_cast<unsigned char>(bytes[3] + 1);
        bytes[32] = static_cast<unsigned char>(bytes[12] + 1);
        std::copy_n(bytes.begin() + p - 20, 4, bytes.begin() + p);
        bytes[p - 1] = static_cast<unsigned char>(bytes[p - 21] + 1);
        bytes[p + 4] = static_cast<unsigned char>(bytes[p - 16] + 1);
        auto const n = seqlz_find(state.get(), bytes.data(), seq.data());
        REQUIRE(n == 3);
        CHECK(seq[0].literals == 24);
        CHECK(seq[0].match == 8);
        CHECK(seq[0].offset == 20);
        CHECK(seq[1].literals == p - 32);
        CHECK(seq[1].match == 4);
        CHECK(seq[1].offset == 20);
    }
}

TEST_CASE("seqlz: the most bits per page fit into SEQLZ_COMPRESS_BOUND") {
    // The most bits per page byte: matches of 4 bytes without literals, each with an offset that is not
    // the last one. 12 literals, then matches up to the end of the page, cycling through 4 offsets.
    auto rng = std::mt19937_64(59);
    auto bytes = std::vector<unsigned char>();
    for (int i = 0; i < 12; ++i) {
        bytes.push_back(static_cast<unsigned char>(rng()));
    }
    auto seq = std::vector<seqlz_sequence>{{12, 4, 5}};
    unsigned short const offsets[4] = {5, 6, 7, 9};
    for (unsigned i = 1; i < (page_size - 12) / 4; ++i) {
        seq.push_back({0, 4, offsets[i % 4]});
    }
    seq.push_back({0, 0, 0});
    for (auto const& q : seq) {
        for (unsigned k = 0; k < q.match; ++k) {
            bytes.push_back(bytes[bytes.size() - q.offset]);
        }
    }
    REQUIRE(bytes.size() == page_size);
    auto st = std::make_unique<seqlz_state>();
    auto const c = encode(*st, seq, bytes);
    REQUIRE(!c.empty());
    expect_page(c, bytes);
    expect_page(compress(*st, bytes), bytes);
}

TEST_CASE("seqlz: seqlz_encode() rejects sequences that do not make a page, before writing") {
    auto st = std::make_unique<seqlz_state>();
    auto const page = std::vector<unsigned char>(page_size, 7);
    auto const rejected = [&](std::vector<seqlz_sequence> const& seq) {
        return encode(*st, seq, page).empty();
    };

    // matches of 1 byte: ml - 4 wrapped, and 1025 of them wrote past the two pages that dst has
    auto seq = std::vector<seqlz_sequence>(SEQLZ_MAX_SEQUENCES - 1, seqlz_sequence{0, 1, 4000});
    seq.push_back({0, 0, 0});
    CHECK(rejected(seq));

    // a page that is fine: 1 literal, matches of 4 bytes from 1 back, the rest literals
    auto const valid = [] {
        auto s = std::vector<seqlz_sequence>{{1, 4, 1}};
        for (unsigned pos = 5; pos + 4 <= page_size; pos += 4) {
            s.push_back({0, 4, 1});
        }
        s.push_back({static_cast<unsigned short>(page_size - 4 * (s.size()) - 1), 0, 0});
        return s;
    }();
    REQUIRE(!rejected(valid));

    auto bad = valid;
    bad[1].match = 3; // shorter than 4
    bad[2].match = 5; // the page still adds up
    CHECK(rejected(bad));
    bad = valid;
    bad[0].offset = 0;
    CHECK(rejected(bad));
    bad = valid;
    bad[0].offset = 2; // 1 byte of page before the match
    CHECK(rejected(bad));
    bad = valid;
    bad[1].match = 8; // 4 bytes past the page
    CHECK(rejected(bad));
    bad = valid;
    bad.back().literals = static_cast<unsigned short>(bad.back().literals - 1); // 1 byte short of the page
    CHECK(rejected(bad));
}

TEST_CASE("seqlz: the tables need a code for every symbol the compressor may write") {
    // a complete code where one length symbol has none: fine for the decoder, not for the
    // encoder, so the tables are not built. Two codes of 2 bits, eleven of 5 and ten of 6,
    // 2/4 + 11/32 + 10/64 = 1. The last symbol none.
    auto l = seqlz_default_lengths;
    unsigned char const value[SEQLZ_LEN_SYMBOLS] = {2, 2, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 0};
    std::memcpy(l.value, value, sizeof(value));
    // still a complete code, as its Kraft sum says, otherwise this test tests nothing
    auto kraft = 0U;
    for (auto const len : value) {
        kraft += len ? 64U >> len : 0U;
    }
    CHECK(kraft == 64U);
    CHECK(build(l) == -EINVAL);
}

namespace {

// seqlz written from docs/format.md alone, with raw literals, to pin the format: encoder and decoder share
// code, so a change to that code would still roundtrip and only change the format. last_token
// writes a token for the last sequence, ll, ml - 4 = 0 and class 0, which the format does not have.
std::vector<unsigned char>
reference_encode(std::vector<seqlz_sequence> const& seq, std::vector<unsigned char> const& literals, bool last_token = false) {
    // canonical Huffman codes, the first code of each length after the codes of all shorter lengths
    auto codes = [](unsigned char const* len, unsigned n) {
        auto count = std::array<unsigned, 17>{};
        for (unsigned s = 0; s < n; ++s) {
            ++count[len[s]];
        }
        count[0] = 0;
        auto next = std::array<unsigned, 17>{};
        auto code = 0U;
        for (unsigned l = 1; l <= 16; ++l) {
            code = (code + count[l - 1]) << 1;
            next[l] = code;
        }
        auto out = std::vector<unsigned>(n);
        for (unsigned s = 0; s < n; ++s) {
            out[s] = next[len[s]]++;
        }
        return out;
    };
    auto const token = codes(seqlz_default_lengths.token, SEQLZ_TOKEN_SYMBOLS + 1);
    auto const len_codes = codes(seqlz_default_lengths.value, SEQLZ_LEN_SYMBOLS);

    // the bitstream most significant bit first: of each code and number, and of each byte
    auto bits = std::vector<bool>();
    auto put = [&](unsigned v, unsigned n) {
        for (unsigned i = n; i-- > 0;) {
            bits.push_back(((v >> i) & 1U) != 0);
        }
    };
    auto value = [&](unsigned v) {
        if (v < 16) {
            put(len_codes[v], seqlz_default_lengths.value[v]);
            return;
        }
        auto const b = static_cast<unsigned>(std::bit_width(v) - 1);
        put(len_codes[12 + b], seqlz_default_lengths.value[12 + b]);
        put(v - (1U << b), b);
    };
    auto last_offset = 1U;
    for (std::size_t i = 0; i < seq.size(); ++i) {
        auto const last = i + 1 == seq.size();
        if (last && !last_token) {
            // the last sequence has no bits, its literals are the ones left
            break;
        }
        auto const l = static_cast<unsigned>(seq[i].literals);
        auto const m = last ? 0U : static_cast<unsigned>(seq[i].match);
        auto const o = static_cast<unsigned>(seq[i].offset);
        // class 0: the last offset, 1: offset 2 divided by 2 in 1 raw bit, 2: below 256 in 8, 3: in the
        // page bits; 4 and 5 the multiples of 8 below 256 and 2048, divided by 8, in 5 and 8
        auto const aligned = o < 2048 && o % 8 == 0;
        auto const cls = last || o == last_offset ? 0U : o == 2 ? 1U : o < 256 ? (aligned ? 4U : 2U) : (aligned ? 5U : 3U);
        auto const mlf = last ? 0U : std::min(m - 4U, SEQLZ_ML_CAP);
        auto const tok = std::min(l, SEQLZ_LL_CAP) + (mlf << SEQLZ_LL_BITS) + (cls << (SEQLZ_LL_BITS + SEQLZ_ML_BITS));
        if (seqlz_default_lengths.token[tok] != 0) {
            put(token[tok], seqlz_default_lengths.token[tok]);
        } else {
            // no code: the escape, then the token in 12 bits
            put(token[SEQLZ_ESCAPE], seqlz_default_lengths.token[SEQLZ_ESCAPE]);
            put(tok, SEQLZ_ESCAPE_BITS);
        }
        put(o / std::array<unsigned, 6>{1, 2, 1, 1, 8, 8}[cls], std::array<unsigned, 6>{0, 1, 8, SEQLZ_BLOCK_BITS, 5, 8}[cls]);
        if (l >= SEQLZ_LL_CAP) {
            value(l - SEQLZ_LL_CAP);
        }
        if (last) {
            break;
        }
        if (m - 4 >= SEQLZ_ML_CAP) {
            value(m - 4 - SEQLZ_ML_CAP);
        }
        last_offset = o;
    }
    auto out = std::vector<unsigned char>{static_cast<unsigned char>(literals.size()),
                                          static_cast<unsigned char>(literals.size() >> 8)};
    out.insert(out.end(), literals.begin(), literals.end());
    for (std::size_t i = 0; i < bits.size(); i += 8) {
        auto byte = 0U;
        for (std::size_t k = 0; k < 8 && i + k < bits.size(); ++k) {
            byte |= (bits[i + k] ? 1U : 0U) << (7 - k);
        }
        out.push_back(static_cast<unsigned char>(byte));
    }
    return out;
}

} // namespace

TEST_CASE("seqlz: the encoder writes the format as docs/format.md describes it") {
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(61);
    auto raw = 0;
    for (int round = 0; round < 400; ++round) {
        CAPTURE(round);
        auto const p = random_seqlz_page(rng, round % 4);
        auto const got = encode(*st, p.sequences, p.bytes);
        auto const expected = reference_encode(p.sequences, p.literals);
        if (lits_count(got) != p.literals.size()) {
            // almost as many literals as bytes: one run of them, see ENC_REF_MAX
            CHECK(lits_count(got) == page_size);
            continue;
        }
        // the coded literals have a test of their own
        CHECK(sequence_bytes(got) == sequence_bytes(expected));
        if (!lits_coded(got)) {
            ++raw;
            CHECK(got == expected);
        }
    }
    CHECK(raw > 100);
}

TEST_CASE("seqlz: the last sequence has no token, a page with one is invalid") {
    // 8 literals, the page but 8 + tail bytes from 3 back, tail literals that end the page; a tail of
    // 0 ends the page with the match, one of 20 needs a length value
    for (unsigned const tail : {0U, 8U, 20U}) {
        CAPTURE(tail);
        auto literals = std::vector<unsigned char>(8 + tail);
        for (unsigned i = 0; i < literals.size(); ++i) {
            literals[i] = static_cast<unsigned char>(i * 37 + 5);
        }
        auto const seq = std::vector<seqlz_sequence>{{8, static_cast<unsigned short>(page_size - 8 - tail), 3},
                                                     {static_cast<unsigned short>(tail), 0, 0}};
        auto page = std::vector<unsigned char>(literals.begin(), literals.begin() + 8);
        for (unsigned i = 0; i < page_size - 8 - tail; ++i) {
            page.push_back(page[page.size() - 3]);
        }
        page.insert(page.end(), literals.begin() + 8, literals.end());
        auto const good = reference_encode(seq, literals);
        expect_page(good, page);
        auto st = std::make_unique<seqlz_state>();
        CHECK(encode(*st, seq, page) == good);
        auto const old = reference_encode(seq, literals, true);
        REQUIRE(old.size() > good.size());
        auto out = std::vector<unsigned char>();
        CHECK(decompress(old, out) == -EINVAL);
    }
}

TEST_CASE("seqlz: sequences that need more literals than the header has are rejected, without reading past the input") {
    // 16 literals, then n sequences of 10 literals and 4 bytes from 1 back: the second one has too
    // few literals left. Decoded from a buffer of exactly the page's size, so that the sanitizer sees
    // any read behind it; n moves the end of the input across the literals that would be read.
    auto out = std::vector<unsigned char>();
    auto const literals = std::vector<unsigned char>(16, 7);
    for (unsigned n = 2; n < 80; ++n) {
        CAPTURE(n);
        auto const seq = std::vector<seqlz_sequence>(n, seqlz_sequence{10, 4, 1});
        auto const c = reference_encode(seq, literals);
        CHECK(decompress(std::vector<unsigned char>(c.begin(), c.end()), out) == -EINVAL);
    }
}

namespace {

// Gives p other literals, literal_of(k) for literal k.
template <typename F>
void set_literals(seqlz_page& p, F literal_of) {
    auto in = std::size_t{0}, pos = std::size_t{0};
    for (auto const& s : p.sequences) {
        for (unsigned k = 0; k < s.literals; ++k, ++in) {
            p.literals[in] = literal_of(in);
            p.bytes[pos++] = p.literals[in];
        }
        for (unsigned k = 0; k < s.match; ++k, ++pos) {
            p.bytes[pos] = p.bytes[pos - s.offset];
        }
    }
}

// A page from random sequences whose literals are drawn from a few bytes, so that coding them pays.
seqlz_page page_with_literals_from(std::mt19937_64& rng, int kind, std::vector<unsigned char> const& bytes) {
    auto p = random_seqlz_page(rng, kind);
    set_literals(p, [&](std::size_t) {
        return bytes[rng() % bytes.size()];
    });
    return p;
}

// a page of bytes drawn as literal table k codes them: byte b with probability 2^-length
std::vector<unsigned char> bytes_as_coded_by(std::mt19937_64& rng, unsigned k) {
    auto weights = std::vector<double>(256);
    for (unsigned b = 0; b < 256; ++b) {
        weights[b] = std::ldexp(1.0, -static_cast<int>(seqlz_default_lengths.lit[k][b]));
    }
    auto draw = std::discrete_distribution<unsigned>(weights.begin(), weights.end());
    auto bytes = std::vector<unsigned char>(page_size);
    for (auto& b : bytes) {
        b = static_cast<unsigned char>(draw(rng));
    }
    return bytes;
}

// The literals of page as they are coded as deltas (docs/format.md): each exclusive or the byte as far before
// it as the last offset, if that is a multiple of 8, else 8; the first 16 of a sequence that starts before
// byte 8 of the page as they are.
std::vector<unsigned char> deltas_of(std::vector<unsigned char> const& page, std::vector<seqlz_sequence> const& seq) {
    auto out = std::vector<unsigned char>();
    auto start = std::size_t{0};
    auto last = 1U;
    for (auto const& s : seq) {
        auto const back = last % 8 == 0 ? last : 8U;
        for (auto at = start; at < start + s.literals; ++at) {
            auto const plain = start < 8 && at < start + 16;
            out.push_back(static_cast<unsigned char>(page[at] ^ (plain ? 0 : page[at - back])));
        }
        start += s.literals + s.match;
        last = s.offset;
    }
    return out;
}

// The bytes each stream of stored takes in literal table k: its literals' code lengths, rounded up.
std::array<unsigned, SEQLZ_LIT_STREAMS> coded_sizes(std::vector<unsigned char> const& stored, unsigned k) {
    auto sizes = std::array<unsigned, SEQLZ_LIT_STREAMS>{};
    for (std::size_t i = 0; i < stored.size(); ++i) {
        sizes[i % SEQLZ_LIT_STREAMS] += seqlz_default_lengths.lit[k][stored[i]];
    }
    for (auto& s : sizes) {
        s = (s + 7) / 8;
    }
    return sizes;
}

unsigned coded_bits(std::vector<unsigned char> const& stored, unsigned k) {
    auto bits = 0U;
    for (auto const b : stored) {
        bits += seqlz_default_lengths.lit[k][b];
    }
    return bits;
}

} // namespace

TEST_CASE("seqlz: pages with coded literals come back, and are safe to decode when damaged") {
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(89);
    auto coded_pages = 0;
    auto shortest = std::array<unsigned char, 256>{};
    for (unsigned k = 0; k < 256; ++k) {
        shortest[k] = static_cast<unsigned char>(k);
    }
    std::stable_sort(shortest.begin(), shortest.end(), [](auto a, auto b) {
        return seqlz_default_lengths.lit[0][a] < seqlz_default_lengths.lit[0][b];
    });
    for (int round = 0; round < 1500; ++round) {
        CAPTURE(round);
        // literals from the 16 bytes with the shortest codes, so that coding them pays
        auto const p = page_with_literals_from(rng, round % 4, {shortest.begin(), shortest.begin() + 16});
        auto c = encode(*st, p.sequences, p.bytes);
        REQUIRE(!c.empty());
        coded_pages += lits_coded(c);
        expect_page(c, p.bytes);
        for (int f = 0; f < 3; ++f) {
            c[rng() % c.size()] ^= static_cast<unsigned char>(1U << (rng() % 8));
        }
        expect_safe(c);
    }
    CHECK(coded_pages > 1000);
}

TEST_CASE("seqlz: a page's stream sizes are its literals' code lengths per stream, rounded up") {
    // The sizes in the header come from where each stream ends in its slot, not from a sum of the code
    // lengths before the streams are written: both must agree, the last byte of a stream, partly
    // used, included.
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(73);
    auto coded = 0;
    for (int round = 0; round < 300; ++round) {
        CAPTURE(round);
        auto const p =
            page_with_literals_from(rng, round % 4, bytes_as_coded_by(rng, static_cast<unsigned>(round) % SEQLZ_LIT_SETS));
        auto const c = compress(*st, p.bytes);
        auto const seq = find(*st, p.bytes);
        auto const lits = literals_of(p.bytes, seq);
        // a page with almost as many literals as bytes is one run of them, see ENC_REF_MAX
        if (!lits_coded(c) || lits_count(c) != lits.size()) {
            continue;
        }
        ++coded;
        auto const sizes = coded_sizes(lit_deltas(c) ? deltas_of(p.bytes, seq) : lits, lit_set(c));
        for (unsigned j = 0; j < SEQLZ_LIT_STREAMS; ++j) {
            CAPTURE(j);
            CHECK(stream_size(c, j) == sizes[j]);
        }
    }
    CHECK(coded > 100);
}

namespace {

// How the encoder codes a page's literals, from every 7th of them, see pick_table() and
// seqlz_code_literals(). What the coded ones have to save is the trainer's, which the encoder's has to match.
struct lit_rule {
    bool coded = false;
    bool deltas = false;
    unsigned set = 0;
};

lit_rule sampled_rule(std::vector<unsigned char> const& literals, std::vector<unsigned char> const& deltas) {
    // the table with the fewest bits for every 7th byte, and its bytes for all of them
    auto const best = [](std::vector<unsigned char> const& all) {
        auto sample = std::vector<unsigned char>();
        for (std::size_t k = 0; k < all.size(); k += 7) {
            sample.push_back(all[k]);
        }
        auto bits = std::array<unsigned, SEQLZ_LIT_SETS>{};
        for (unsigned k = 0; k < SEQLZ_LIT_SETS; ++k) {
            bits[k] = coded_bits(sample, k);
        }
        auto const least = std::min_element(bits.begin(), bits.end());
        return std::pair{static_cast<unsigned>(least - bits.begin()), (*least * 7 + 7) / 8};
    };
    auto const plain = best(literals);
    auto const delta = best(deltas);
    auto const use_deltas = delta.second + bench::seqlz_delta_saves < plain.second;
    auto const [set, bytes] = use_deltas ? delta : plain;
    auto const n = static_cast<unsigned>(literals.size());
    return {bytes + bench::seqlz_coded_saves < n - n / 16, use_deltas, set};
}

} // namespace

TEST_CASE("seqlz: coded literals use the literal table with the fewest bits for every 7th of them") {
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(5);
    auto chosen = std::array<int, SEQLZ_LIT_SETS>{};
    for (int round = 0; round < 400; ++round) {
        CAPTURE(round);
        // literals as one of the tables expects them; in every other page every 8th literal, the first
        // stream, as another table expects them
        auto const want = static_cast<unsigned>(round) % SEQLZ_LIT_SETS;
        auto p = page_with_literals_from(rng, round % 4, bytes_as_coded_by(rng, want));
        if (round % 2 == 1) {
            auto const other = bytes_as_coded_by(rng, (want + 1) % SEQLZ_LIT_SETS);
            auto const before = p.literals;
            set_literals(p, [&](std::size_t in) {
                return in % 8 == 0 ? other[in % other.size()] : before[in];
            });
        }
        auto const c = encode(*st, p.sequences, p.bytes);
        if (!lits_coded(c) || lit_deltas(c) || lits_count(c) != p.literals.size()) {
            continue;
        }
        auto sample = std::vector<unsigned char>();
        for (std::size_t k = 0; k < p.literals.size(); k += 7) {
            sample.push_back(p.literals[k]);
        }
        for (unsigned k = 0; k < SEQLZ_LIT_SETS; ++k) {
            CHECK(coded_bits(sample, lit_set(c)) <= coded_bits(sample, k));
        }
        ++chosen[lit_set(c)];
    }
    // not always the same table
    CHECK(std::count_if(chosen.begin(), chosen.end(), [](int n) {
              return n > 0;
          }) >= 4);
}

TEST_CASE("seqlz: the literals are coded where that saves enough bytes, whatever their number") {
    // 1 literal to a page of them, drawn as a literal table codes them, then zeros: stream sizes of all
    // widths, and savings around the least one that pays
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(31);
    auto widths = std::set<unsigned>();
    auto ruled = 0;
    auto raw = 0;
    for (int round = 0; round < 1000; ++round) {
        CAPTURE(round);
        auto page = std::vector<unsigned char>(page_size);
        auto const bytes = bytes_as_coded_by(rng, static_cast<unsigned>(round) % SEQLZ_LIT_SETS);
        auto const some = page_size >> round % 7;
        std::copy_n(bytes.begin(), 1 + rng() % some, page.begin());
        auto c = compress(*st, page);
        expect_page(c, page);
        // a page with almost as many literals as bytes is one run of them, see ENC_REF_MAX
        auto const seq = find(*st, page);
        auto const lits = literals_of(page, seq);
        if (lits_count(c) == lits.size()) {
            auto const rule = sampled_rule(lits, deltas_of(page, seq));
            CHECK(lits_coded(c) == rule.coded);
            if (rule.coded) {
                CHECK(lit_deltas(c) == rule.deltas);
                CHECK(lit_set(c) == rule.set);
            }
            ++ruled;
        }
        if (!lits_coded(c)) {
            ++raw;
            continue;
        }
        widths.insert(size_width(c));
        // the sample that decides has every 7th literal, so the real saving is near the least one
        auto const n = lits_count(c);
        CHECK(literal_bytes(c) < n - n / 32);
        // byte 2 has nothing above the bit for the deltas
        for (unsigned bit = 4; bit < 8; ++bit) {
            auto reserved = c;
            reserved[2] = static_cast<unsigned char>(c[2] | 1U << bit);
            auto out = std::vector<unsigned char>();
            CHECK(decompress(reserved, out) == -EINVAL);
        }
    }
    CHECK(ruled > 500);
    CHECK(raw > 50);
    CHECK(widths.size() >= 5);
}

TEST_CASE("seqlz: a literal stream without its last byte is rejected") {
    // The codes of a stream's literals have to fit into its size. The decoder decodes past a stream
    // into the next one, and once accepted up to 50 bits more than the size, for the symbols it decodes
    // behind the last literal: then a stream one byte too short decoded with the next stream's bits.
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(23);
    auto out = std::vector<unsigned char>();
    auto checked = 0;
    for (int round = 0; round < 100; ++round) {
        CAPTURE(round);
        auto const p =
            page_with_literals_from(rng, round % 4, bytes_as_coded_by(rng, static_cast<unsigned>(round) % SEQLZ_LIT_SETS));
        auto const c = encode(*st, p.sequences, p.bytes);
        if (!lits_coded(c)) {
            continue;
        }
        expect_page(c, p.bytes);
        auto end = lit_header(c);
        for (unsigned j = 0; j < SEQLZ_LIT_STREAMS; ++j) {
            CAPTURE(j);
            auto const size = stream_size(c, j);
            end += size;
            if (size == 0) {
                continue;
            }
            auto shorter = c;
            set_stream_size(shorter, j, size - 1);
            shorter.erase(shorter.begin() + static_cast<std::ptrdiff_t>(end - 1));
            CHECK(decompress(shorter, out) == -EINVAL);
            ++checked;
        }
    }
    CHECK(checked > 500);
}

namespace {

// The canonical code of a literal table, most significant bit first: codes of the same length in the
// order of the bytes, shorter ones first. Returns code -> byte per length.
std::vector<std::vector<std::pair<unsigned, unsigned char>>> canonical_codes(unsigned char const* lengths) {
    auto by_length = std::vector<std::vector<std::pair<unsigned, unsigned char>>>(SEQLZ_LIT_BITS + 1);
    auto code = 0U;
    for (unsigned l = 1; l <= SEQLZ_LIT_BITS; ++l) {
        for (unsigned b = 0; b < 256; ++b) {
            if (lengths[b] == l) {
                by_length[l].emplace_back(code++, static_cast<unsigned char>(b));
            }
        }
        code <<= 1;
    }
    return by_length;
}

} // namespace

namespace {

enum class delta_kind { fields, records };

// Pages whose literals are mostly zeros as deltas. Fields of 8 bytes, 5 of them random and 3 that are the
// same in every field: no 4 bytes repeat, so the page is literals, and the deltas are to the byte 8 before.
// Records of 16 bytes, each the one before with a bit or two flipped: matches 16 back with literals between
// them that differ from the byte 16 before in one bit.
std::vector<unsigned char> delta_page(std::mt19937_64& rng, delta_kind kind) {
    auto page = std::vector<unsigned char>(page_size);
    for (auto& b : page) {
        b = static_cast<unsigned char>(rng());
    }
    if (kind == delta_kind::fields) {
        for (unsigned k = 8; k < page_size; k += 8) {
            std::copy_n(page.begin() + 5, 3, page.begin() + k + 5);
        }
        return page;
    }
    for (unsigned k = 16; k < page_size; k += 16) {
        std::copy_n(page.begin() + k - 16, 16, page.begin() + k);
        for (auto n = 1 + rng() % 2; n-- > 0;) {
            auto const at = k + rng() % 16;
            page[at] = static_cast<unsigned char>(page[at] ^ 1U << rng() % 8);
        }
    }
    return page;
}

} // namespace

TEST_CASE("seqlz: coded literals are 8 streams of canonical codes, most significant bit first") {
    auto state = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(11);
    auto plain = 0;
    auto deltas = 0;
    for (int round = 0; round < 300; ++round) {
        CAPTURE(round);
        auto p =
            page_with_literals_from(rng, round % 4, bytes_as_coded_by(rng, static_cast<unsigned>(round) % SEQLZ_LIT_SETS));
        if (round % 3 == 0) {
            p.bytes = delta_page(rng, delta_kind::records);
            p.sequences = find(*state, p.bytes);
            p.literals = literals_of(p.bytes, p.sequences);
        }
        auto const c = encode(*state, p.sequences, p.bytes);
        auto const n_lit = lits_count(c);
        if (!lits_coded(c) || n_lit != p.literals.size()) {
            continue;
        }
        ++(lit_deltas(c) ? deltas : plain);
        auto const codes = canonical_codes(seqlz_default_lengths.lit[lit_set(c)]);
        auto pos = lit_header(c);
        auto stored = std::vector<unsigned char>(n_lit);
        for (unsigned st = 0; st < 8; ++st) {
            auto const size = std::size_t{stream_size(c, st)};
            REQUIRE(pos + size <= c.size());
            auto bit = std::size_t{0};
            auto next = [&] {
                REQUIRE(bit < 8 * size);
                auto const v = (c[pos + bit / 8] >> (7 - bit % 8)) & 1U;
                ++bit;
                return v;
            };
            for (auto k = std::size_t{st}; k < n_lit; k += 8) {
                auto code = 0U;
                auto found = false;
                for (unsigned l = 1; l <= SEQLZ_LIT_BITS && !found; ++l) {
                    code = code << 1 | next();
                    for (auto const& [cd, b] : codes[l]) {
                        if (cd == code) {
                            stored[k] = b;
                            found = true;
                        }
                    }
                }
                REQUIRE(found);
            }
            // the stream ends with the byte of its last bits
            CHECK((bit + 7) / 8 == size);
            pos += size;
        }
        CHECK(stored == (lit_deltas(c) ? deltas_of(p.bytes, p.sequences) : p.literals));
        // then the sequences' bitstream, the same as behind raw literals
        CHECK(sequence_bytes(c) == sequence_bytes(reference_encode(p.sequences, p.literals)));
    }
    CHECK(plain > 100);
    CHECK(deltas > 50);
}

TEST_CASE("seqlz: any page with coded literals is safe for the decoder") {
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(23);
    for (int round = 0; round < 20000; ++round) {
        CAPTURE(round);
        auto c = std::vector<unsigned char>();
        if (round % 2 == 0) {
            // a coded header and random streams
            c.resize(1 + rng() % 5000);
            for (auto& b : c) {
                b = static_cast<unsigned char>(rng());
            }
            if (c.size() >= 16) {
                auto const n_lit = static_cast<unsigned>(rng() % (page_size + 1));
                c[0] = static_cast<unsigned char>(n_lit);
                c[1] = static_cast<unsigned char>((SEQLZ_LIT_CODED | n_lit) >> 8);
                c[2] &= static_cast<unsigned char>(rng() % 16 == 0 ? 0xff : 0x0f);
                auto const rest = static_cast<unsigned>(c.size() - lit_header(c));
                for (unsigned k = 0; k < 8; ++k) {
                    set_stream_size(c, k, static_cast<unsigned>(rng() % (rest / 8 + 2)));
                }
            }
        } else {
            // a page with coded literals, some bytes replaced and maybe cut short
            auto few = std::vector<unsigned char>(3 + rng() % 30);
            for (auto& b : few) {
                b = static_cast<unsigned char>(rng());
            }
            c = compress(*st, page_with_literals_from(rng, round % 4, few).bytes);
            for (auto f = 1 + rng() % 8; f > 0; --f) {
                c[rng() % c.size()] = static_cast<unsigned char>(rng());
            }
            if (rng() % 4 == 0) {
                c.resize(1 + rng() % c.size());
            }
        }
        expect_safe(c);
    }
}

TEST_CASE("seqlz: a block with coded literals has at least 16 bytes") {
    // the decoder reads the stream sizes without another check
    auto out = std::vector<unsigned char>();
    for (unsigned len = 2; len < SEQLZ_LIT_BLOCK_MIN; ++len) {
        // around every width of the sizes
        for (unsigned n : {0U, 1U, 8U, 9U, 100U, 1000U, page_size - 1U, page_size}) {
            auto c = std::vector<unsigned char>(len);
            c[0] = static_cast<unsigned char>(n);
            c[1] = static_cast<unsigned char>((SEQLZ_LIT_CODED | n) >> 8);
            REQUIRE(decompress(c, out) == -EINVAL);
        }
    }
}

namespace {

// A page of bytes drawn as literal table k codes them, with a few blocks copied from earlier in the
// page: few sequences and many literals that pay to code.
std::vector<unsigned char> skewed_page(std::mt19937_64& rng) {
    auto bytes = bytes_as_coded_by(rng, static_cast<unsigned>(rng() % SEQLZ_LIT_SETS));
    for (int k = 0; k < 8; ++k) {
        auto const len = 50 + rng() % 250;
        auto const to = 1 + rng() % (page_size - len);
        auto const from = rng() % to;
        for (std::size_t i = 0; i < len; ++i) {
            bytes[to + i] = bytes[from + i];
        }
    }
    return bytes;
}

} // namespace

TEST_CASE("seqlz: the compressor with coded literals, pages come back") {
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(97);
    auto coded_pages = 0;
    for (int round = 0; round < 800; ++round) {
        CAPTURE(round);
        auto bytes = std::vector<unsigned char>();
        if (round % 2 == 0) {
            bytes = skewed_page(rng);
        } else {
            // most bytes zero: many sequences
            bytes = random_seqlz_page(rng, round % 4).bytes;
            for (auto& b : bytes) {
                if (rng() % 4 != 0) {
                    b = 0;
                }
            }
        }
        auto const c = compress(*st, bytes);
        coded_pages += lits_coded(c);
        expect_page(c, bytes);
        // into a page at an odd address: dst needs no alignment
        auto odd = std::vector<unsigned char>(page_size + 1);
        auto scratch = std::vector<unsigned char>(SEQLZ_MEM_DECOMPRESS);
        REQUIRE(seqlz_decompress(c.data(), static_cast<unsigned>(c.size()), odd.data() + 1, scratch.data()) == 0);
        CHECK(std::equal(bytes.begin(), bytes.end(), odd.begin() + 1));
    }
    CHECK(coded_pages > 350);
}

TEST_CASE("seqlz: the compressor codes the literals of every page where that pays, also with many sequences") {
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(3);
    for (int round = 0; round < 20; ++round) {
        CAPTURE(round);
        // table 4 gives 00 2 bits: literals that save clearly more than the 1/16 and the minimum of the rule
        auto const skewed = bytes_as_coded_by(rng, 4);
        // a page of records of 4 skewed literals and 4 bytes that are the same in every record, one
        // sequence each
        auto many = std::vector<unsigned char>(page_size);
        for (std::size_t r = 0; r < page_size / 8; ++r) {
            for (std::size_t k = 0; k < 4; ++k) {
                many[8 * r + k] = skewed[4 * r + k];
                many[8 * r + 4 + k] = static_cast<unsigned char>(0xa5 + k);
            }
        }
        auto const c = compress(*st, many);
        CHECK(lits_coded(c));
        expect_page(c, many);
        auto const seq = find(*st, many);
        CHECK(seq.size() > 400);
        CHECK(encode(*st, seq, many) == c);
    }
}

TEST_CASE("seqlz: the literals' decoder writes nothing into the page, and zeros behind the literals") {
    // zram hands the decoder the page of a read with O_DIRECT, which the reader's other threads can write
    // to: nothing the decoder needs may be in it.
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(67);
    for (int round = 0; round < 20; ++round) {
        CAPTURE(round);
        auto const page = bytes_as_coded_by(rng, static_cast<unsigned>(round) % SEQLZ_LIT_SETS);
        auto c = compress(*st, page);
        if (!lits_coded(c)) {
            continue;
        }
        // what an earlier page left there
        auto scratch = std::vector<unsigned char>(SEQLZ_MEM_DECOMPRESS, 0xee);
        auto out = std::vector<unsigned char>(page_size, 0xa5);
        REQUIRE(seqlz_decompress(c.data(), static_cast<unsigned>(c.size()), out.data(), scratch.data()) == 0);
        CHECK(out == page);
        // the copies of 16 bytes read behind the last literal
        auto const behind = scratch.begin() + lits_count(c);
        CHECK(std::all_of(behind, behind + 16, [](unsigned char b) {
            return b == 0;
        }));
        // another size for the last stream: found once all literals are decoded, before the first
        // byte of the page
        set_stream_size(c, 7, stream_size(c, 7) - 1);
        CHECK(decompress(c, out) == -EINVAL);
        CHECK(std::all_of(out.begin(), out.end(), [](unsigned char b) {
            return b == 0xa5;
        }));
    }
}

TEST_CASE("seqlz: a page without matches but with literals that code well gets them coded") {
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(59);
    for (int round = 0; round < 50; ++round) {
        CAPTURE(round);
        // bytes as table 0 codes them, almost no repeats of 5 bytes
        auto const bytes = bytes_as_coded_by(rng, 0);
        auto const c = compress(*st, bytes);
        CHECK(lits_coded(c));
        CHECK(c.size() < zram_huge); // not stored raw by zram
        expect_page(c, bytes);
        // random bytes do not code: the page stays raw, and whole
        auto random = std::vector<unsigned char>(page_size);
        for (auto& b : random) {
            b = static_cast<unsigned char>(rng());
        }
        auto const r = compress(*st, random);
        CHECK(!lits_coded(r));
        expect_page(r, random);
    }
}

TEST_CASE("seqlz: the literals are coded as deltas where that is cheaper, and they come back") {
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(71);
    for (auto const kind : {delta_kind::fields, delta_kind::records}) {
        CAPTURE(static_cast<int>(kind));
        for (int round = 0; round < 20; ++round) {
            CAPTURE(round);
            auto const page = delta_page(rng, kind);
            auto const c = compress(*st, page);
            CHECK(lit_deltas(c));
            expect_page(c, page);
            // the same literals not as deltas, in the best table, take more bytes
            auto const seq = find(*st, page);
            auto const lits = literals_of(page, seq);
            for (unsigned k = 0; k < SEQLZ_LIT_SETS; ++k) {
                CHECK(coded_bits(lits, k) / 8 > literal_bytes(c));
            }
            CHECK(encode(*st, seq, page) == c);
        }
    }
}

TEST_CASE("seqlz: the deltas of literals that end near the page's end are undone, and no byte past it is written") {
    // The decoder undoes 8 deltas at a time, 16 on its fast path, which goes up to 15 bytes past a sequence's
    // literals where the page has room for that, and byte by byte where it has not. A page of deltas with a
    // run of literals and a match of 8, then a run of literals up to a match of m bytes and tail literals
    // after it, for every m + tail around 15: the runs take the decoder's slow path, and the last ones end
    // with and without that room.
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(97);
    constexpr unsigned off = 64;
    for (unsigned m = SEQLZ_MIN_MATCH; m <= 20; ++m) {
        for (unsigned tail = 0; tail <= 20; ++tail) {
            CAPTURE(m);
            CAPTURE(tail);
            auto page = delta_page(rng, delta_kind::fields);
            auto const first = off + 15 + static_cast<unsigned>(rng() % 48);
            auto const copy = [&](unsigned at, unsigned len) {
                for (unsigned k = at; k < at + len; ++k) {
                    page[k] = page[k - off];
                }
            };
            auto const at = page_size - m - tail;
            copy(first, 8);
            copy(at, m);
            auto const seq = std::vector<seqlz_sequence>{
                {static_cast<u16>(first), 8, off},
                {static_cast<u16>(at - first - 8), static_cast<u16>(m), off},
                {static_cast<u16>(tail), 0, 0},
            };
            auto const c = encode(*st, seq, page);
            REQUIRE(!c.empty());
            CHECK(lit_deltas(c));
            expect_page(c, page);
            // and the bytes after the page stay as they were
            constexpr unsigned char canary = 0x5a;
            auto out = std::vector<unsigned char>(page_size + 16, canary);
            auto scratch = std::vector<unsigned char>(SEQLZ_MEM_DECOMPRESS);
            REQUIRE(seqlz_decompress(c.data(), static_cast<unsigned>(c.size()), out.data(), scratch.data()) == 0);
            CHECK(std::all_of(out.begin() + page_size, out.end(), [](unsigned char b) {
                return b == canary;
            }));
        }
    }
}

TEST_CASE("seqlz: the bytes the deltas are to stay below the bitstream, also with the most bits for the matches") {
    // They are written without a check, see ENC_EXCESS in seqlz_encoder.h. Random bytes, and after every ll of
    // them a match of 4 or 5 bytes from a random place: a long length value, an escaped token and a far
    // offset for a short match, where the bitstream takes more bytes than the matches. Such a page does not
    // get smaller, and has to come back.
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(344);
    auto longest = std::size_t{0};
    for (unsigned ml = 4; ml <= 5; ++ml) {
        for (unsigned ll = 1; ll <= 80; ++ll) {
            CAPTURE(ml);
            CAPTURE(ll);
            auto page = std::vector<unsigned char>(page_size);
            for (auto& b : page) {
                b = static_cast<unsigned char>(rng());
            }
            auto seq = std::vector<seqlz_sequence>();
            auto at = 0U;
            for (auto lits = 64U; at + lits + ml + 1 < page_size; lits = ll) {
                at += lits;
                auto const off = 1 + static_cast<unsigned>(rng() % at);
                for (unsigned k = 0; k < ml; ++k, ++at) {
                    page[at] = page[at - off];
                }
                seq.push_back({static_cast<u16>(lits), static_cast<u16>(ml), static_cast<u16>(off)});
            }
            seq.push_back({static_cast<u16>(page_size - at), 0, 0});
            auto const c = encode(*st, seq, page);
            longest = std::max(longest, c.size());
            REQUIRE(!c.empty());
            expect_page(c, page);
            expect_page(compress(*st, page), page);
        }
    }
    // the pages do get longer than a page, which is what the room is for
    CHECK(longest > page_size);
}

TEST_CASE("seqlz: pages with about as many literals as have room for the bytes the deltas are to") {
    // ENC_REF_MAX in seqlz_encoder.h: with more literals than that the page is written as one run of them. The
    // page ends with a match, so that the literals' last copy of 16 bytes reaches as far as it can.
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(6);
    for (unsigned n = 3800; n <= 3860; ++n) {
        CAPTURE(n);
        auto page = delta_page(rng, delta_kind::fields);
        std::copy_n(page.begin() + 1, 4, page.begin() + 9);
        auto const at = n + 4;
        for (unsigned k = at; k < page_size; ++k) {
            page[k] = page[k - 800];
        }
        auto const seq = std::vector<seqlz_sequence>{
            {9, 4, 8},
            {static_cast<u16>(n - 9), static_cast<u16>(page_size - at), 800},
            {0, 0, 0},
        };
        auto const c = encode(*st, seq, page);
        REQUIRE(lit_deltas(c));
        CHECK(lits_count(c) == (n <= 3824 ? n : page_size));
        expect_page(c, page);
    }
}

TEST_CASE("seqlz: a page whose literals code well only where the sample looks comes back") {
    // The sample alone decides how the literals are coded. Where it is wrong the page gets longer than a
    // page, which zram stores as it is, and still fits SEQLZ_COMPRESS_BOUND.
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(7);
    // the sampled ones are zeros, as they are or as deltas; the others are the bytes with the longest codes
    auto longest = std::vector<unsigned char>();
    for (unsigned b = 0; b < 256; ++b) {
        if (seqlz_default_lengths.lit[4][b] == SEQLZ_LIT_BITS) {
            longest.push_back(static_cast<unsigned char>(b));
        }
    }
    REQUIRE(!longest.empty());
    for (auto const deltas : {false, true}) {
        CAPTURE(deltas);
        auto page = std::vector<unsigned char>(page_size);
        for (unsigned k = 0; k < page_size; ++k) {
            page[k] = k % 7 != 0 ? longest[rng() % longest.size()] : deltas && k >= 16 ? page[k - 8] : 0;
        }
        auto const c = compress(*st, page);
        CHECK(lits_coded(c));
        expect_page(c, page);
    }
}

TEST_CASE("seqlz: deltas to the byte of the last offset come back for every period, on both paths of the decoder") {
    // Records of period p: a run of n literals every gap bytes, each the byte p before with one of its low
    // bits flipped, the others the byte p before. So the sequences are n literals and a match at offset p, and
    // where p is a multiple of 8 the deltas are to that byte and small. Up to 14 literals, as many as the
    // decoder's fast path takes, and 40.
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(240);
    for (unsigned p = 1; p <= 64; ++p) {
        for (auto const& [gap, n] : {std::pair{7U, 1U}, std::pair{15U, 8U}, std::pair{20U, 14U}, std::pair{48U, 40U}}) {
            CAPTURE(p);
            CAPTURE(gap);
            auto page = std::vector<unsigned char>(page_size);
            for (unsigned k = 0; k < page_size; ++k) {
                if (k < p) {
                    page[k] = static_cast<unsigned char>(rng());
                } else {
                    page[k] = static_cast<unsigned char>(page[k - p] ^ (k % gap < n ? 1U << rng() % 2 : 0U));
                }
            }
            auto const c = compress(*st, page);
            if (p % 8 == 0) {
                CHECK(lit_deltas(c));
            }
            expect_page(c, page);
        }
    }
}

TEST_CASE("seqlz: a page with its delta bit flipped is another page or invalid") {
    auto st = std::make_unique<seqlz_state>();
    auto rng = std::mt19937_64(79);
    auto const page = delta_page(rng, delta_kind::fields);
    auto c = compress(*st, page);
    REQUIRE(lit_deltas(c));
    // the bit says nothing about the block's size or codes: it decodes, to the deltas themselves
    c[2] ^= SEQLZ_LIT_DELTA;
    auto out = std::vector<unsigned char>();
    REQUIRE(decompress(c, out) == 0);
    CHECK(out != page);
}

// SPDX-License-Identifier: MIT OR GPL-2.0-only
// Blocks made by hand, as docs/format.md writes them, for test/seqlz_test.cpp, test/seqlz_ref_test.cpp and
// test/seqlz_rules_test.cpp: a writer of the bits, the header and the streams of coded literals, raw blocks,
// and every decoder on a block. inline, so that each test file takes what it needs.
#ifndef SEQLZ_TEST_SEQLZ_BLOCKS_H
#define SEQLZ_TEST_SEQLZ_BLOCKS_H

// seqlz.h is C, written for the kernel
extern "C" {
#include "seqlz.h"
}
#include "seqlz_ref.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <functional>
#include <memory>
#include <vector>

// the clean-room decoders D and R, whose cr_decode() CMake renames
extern "C" {
int cr_decode_d(unsigned char const* src, std::size_t len, unsigned char* out, unsigned int p);
int cr_decode_r(unsigned char const* src, std::size_t len, unsigned char* out, unsigned int p);
}

using octets = std::vector<unsigned char>;

// docs/format.md's example, ab 2048 times
inline octets const example = {0x02, 0x00, 0x61, 0x62, 0x33, 0xf2, 0xfe, 0xfb, 0x60};

// and its example of a block of 16 KiB, ab 8192 times
inline octets const example_16k = {0x02, 0x00, 0x61, 0x62, 0x33, 0xf2, 0xff, 0xff, 0x6c};

inline octets example_page(unsigned int size = SEQLZ_BLOCK_SIZE) {
    auto page = octets(size);
    for (unsigned int k = 0; k < size; ++k) {
        page[k] = k % 2 ? 'b' : 'a';
    }
    return page;
}

inline seqlz_ref_tables format_tables() {
    return {seqlz_default_lengths.token, seqlz_default_lengths.value, seqlz_default_lengths.lit};
}

// The bits of each stream's size in a page with n coded literals, as docs/format.md has them.
inline unsigned int size_width(unsigned int n) {
    return static_cast<unsigned int>(std::bit_width(((n + 7) / 8 * 10 + 7) / 8));
}

inline std::unique_ptr<seqlz_ref> make_ref(unsigned int block_bits = SEQLZ_BLOCK_BITS) {
    auto r = std::make_unique<seqlz_ref>();
    auto const t = format_tables();
    REQUIRE(seqlz_ref_init(r.get(), &t, block_bits) == 0);
    return r;
}

// Bits most significant first, as docs/format.md writes the bitstream, for pages made by hand.
struct bit_writer {
    octets bytes;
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

// The literal count in the header: a u16 without the coded flag.
inline unsigned int header_count(octets const& c) {
    return (c[0] | static_cast<unsigned int>(c[1]) << 8) & ~SEQLZ_LIT_CODED;
}

// The 8 stream sizes of coded literals, size_width() bits each: stream st's at bit st * width, counted from
// byte 3, the end of the header.
inline unsigned int stream_size(octets const& c, unsigned int st) {
    auto const w = size_width(header_count(c));
    auto v = 0U;
    for (unsigned int i = 0; i < w; ++i) {
        auto const bit = st * w + i;
        v |= ((c[3 + bit / 8] >> (bit % 8)) & 1U) << i;
    }
    return v;
}

inline void set_stream_size(octets& c, unsigned int st, unsigned int size) {
    auto const w = size_width(header_count(c));
    for (unsigned int i = 0; i < w; ++i) {
        auto const bit = st * w + i;
        auto const mask = static_cast<unsigned char>(1U << (bit % 8));
        auto& b = c[3 + bit / 8];
        b = static_cast<unsigned char>((size >> i) & 1U ? b | mask : b & ~mask);
    }
}

// A block of raw literals, then the sequences' bitstream b.
inline octets raw_block(octets const& literals, octets const& b) {
    auto c = octets{static_cast<unsigned char>(literals.size()), static_cast<unsigned char>(literals.size() >> 8)};
    c.insert(c.end(), literals.begin(), literals.end());
    c.insert(c.end(), b.begin(), b.end());
    return c;
}

// literals raw literals, k * 7 for literal k, and no bits: valid only with BLOCK of them.
inline octets literals_only(unsigned int literals) {
    auto lits = octets(literals);
    for (unsigned int k = 0; k < literals; ++k) {
        lits[k] = static_cast<unsigned char>(k * 7);
    }
    return raw_block(lits, {});
}

// The rest of the block after n literals: all n literals with a match from 1 back, class 0 with the offset 1
// a block starts with, then only matches, also from 1 back: pieces of 4 bytes, then one of the rest. None
// for n = BLOCK.
inline octets rest_of_block(seqlz_ref const& r, unsigned int n, unsigned int pieces = 0) {
    auto w = bit_writer{};
    auto sequence = [&](unsigned int ll, unsigned int ml) {
        auto const llf = std::min(ll, 15U);
        auto const mlf = std::min(ml - 4U, 31U);
        w.token(r.tok, llf + 16U * mlf);
        if (llf == 15) {
            w.value(r.val, ll - 15U);
        }
        if (mlf == 31) {
            w.value(r.val, ml - 35U);
        }
    };
    auto const size = 1U << r.block_bits;
    if (n == size) {
        return {};
    }
    auto ll = n;
    for (unsigned int k = 0; k < pieces; ++k) {
        sequence(ll, 4);
        ll = 0;
    }
    sequence(ll, size - n - 4U * pieces);
    return w.bytes;
}

// A block with coded literals as docs/format.md lays it out: the stored literals in 8 streams, coded with
// literal table 0; deltas is the header's e, whether the literals are deltas. edit may change the streams
// before they go in. b is the sequences' bitstream, by default rest_of_block().
inline octets coded_block(seqlz_ref const& r,
                          octets const& stored,
                          bool deltas = false,
                          std::function<void(std::array<octets, 8>&)> const& edit = {},
                          octets const* b = nullptr) {
    auto const n = static_cast<unsigned int>(stored.size());
    auto writers = std::array<bit_writer, 8>{};
    for (unsigned int k = 0; k < n; ++k) {
        writers[k % 8].symbol(r.lit[0], stored[k]);
    }
    auto streams = std::array<octets, 8>{};
    for (unsigned int j = 0; j < 8; ++j) {
        streams[j] = writers[j].bytes;
    }
    if (edit) {
        edit(streams);
    }
    auto c = octets{
        static_cast<unsigned char>(n), static_cast<unsigned char>(0x80 | n >> 8), static_cast<unsigned char>(deltas ? 8 : 0)};
    c.resize(3 + size_width(n), 0);
    for (unsigned int j = 0; j < 8; ++j) {
        set_stream_size(c, j, static_cast<unsigned int>(streams[j].size()));
    }
    for (auto const& s : streams) {
        c.insert(c.end(), s.begin(), s.end());
    }
    auto const sequences = b ? *b : rest_of_block(r, n);
    c.insert(c.end(), sequences.begin(), sequences.end());
    return c;
}

inline octets cut(octets const& c, std::size_t len) {
    return {c.begin(), c.begin() + static_cast<std::ptrdiff_t>(len)};
}

// Every decoder on c, each from an allocation of exactly its size: seqlz_decompress(), seqlz_ref_decode(), and
// the clean-room D and R. They must say the same, and for a valid block decode it to the same page. Returns
// that page, empty if they call c invalid. With r for blocks of 16 KiB all but seqlz_decompress(), which does
// 4 KiB only.
inline octets decode_all(seqlz_ref const& r, octets const& c) {
    auto in = std::make_unique<unsigned char[]>(c.empty() ? 1 : c.size());
    std::copy(c.begin(), c.end(), in.get());
    auto out = std::array<octets, 4>{};
    // other bytes in each before, so that one that no decoder writes shows
    for (std::size_t k = 0; k < out.size(); ++k) {
        out[k].assign(std::size_t{1} << r.block_bits, static_cast<unsigned char>(0x11 * (k + 1)));
    }
    auto scratch = octets(SEQLZ_MEM_DECOMPRESS);
    auto const ref = seqlz_ref_decode(&r, in.get(), c.size(), out[1].data());
    CHECK((ref == 0 || ref == -1));
    auto said = std::array<bool, 4>{};
    auto const first = r.block_bits == SEQLZ_BLOCK_BITS ? std::size_t{0} : std::size_t{1};
    if (first == 0) {
        said[0] = seqlz_decompress(in.get(), static_cast<unsigned int>(c.size()), out[0].data(), scratch.data()) == 0;
    }
    said[1] = ref == 0;
    said[2] = cr_decode_d(in.get(), c.size(), out[2].data(), r.block_bits) == 0;
    said[3] = cr_decode_r(in.get(), c.size(), out[3].data(), r.block_bits) == 0;
    for (std::size_t k = first + 1; k < said.size(); ++k) {
        CAPTURE(k);
        CHECK(said[k] == said[first]);
        if (said[k] && said[first]) {
            CHECK(out[k] == out[first]);
        }
    }
    return said[first] ? out[first] : octets{};
}

// Whether decode_all() calls c valid, and if page is given, that its page is *page.
inline bool valid(seqlz_ref const& r, octets const& c, octets const* page = nullptr) {
    auto const out = decode_all(r, c);
    if (page && !out.empty()) {
        CHECK(out == *page);
    }
    return !out.empty();
}

#endif

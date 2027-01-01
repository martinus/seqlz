// SPDX-License-Identifier: MIT OR GPL-2.0-only
//
// Trains the static Huffman tables of seqlz (src/seqlz.h) on a corpus: the matches of seqlz's own
// matcher on every page, split into seqlz's symbols, counted, and turned into code lengths of at most
// SEQLZ_MAX_BITS bits. Writes a C initializer of the code lengths, with --lit-sets the literal tables.
// src/seqlz_lengths.h is made by
// tools/kernel-port/gen-seqlz-lengths.py from the counts that --counts writes, the same tables.
// --counts also writes the counts the tables are built from, --from-counts builds them from such a file
// instead of a corpus: bench/seqlz_counts.txt has the ones of the tables in src/.
// --own-counts counts only the symbols of the description of a page's own literal table, from the pages
// level 3 writes with one, and puts them into such a file.

#include "harness.h"
#include "page_stats.h"
#include "seqlz_train.h"
// seqlz.h is C, written for the kernel
extern "C" {
#include "seqlz.h"
}

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

// how lit_sets() searches: the starts, each a different seed, and the rounds at most. k-means stops
// where no page moves, after 9 to 17 rounds on the training corpora; which start wins moves the
// result on other pages by up to 5%, so it takes many (docs/explored-designs.md)
struct lit_search {
    unsigned seeds = 128;
    unsigned first_seed = 1;
    unsigned rounds = 60;
};

// how often each byte occurs in a page's literals, and in their deltas, see seqlz_delta_dist()
using lit_histogram = std::array<std::uint16_t, 256>;
using lit_page = std::array<lit_histogram, 2>;

// the literal tables, the histogram each one is built from and its pages
struct lit_result {
    std::vector<std::vector<unsigned char>> sets;
    std::vector<std::array<double, 256>> sources;
    std::vector<double> pages;
};

// what every start of the k-means shares
struct lit_input {
    std::vector<lit_page> const& pages;
    std::vector<double> weights;                 // each page's number of literals
    std::array<std::array<double, 256>, 2> mean; // of the pages' histograms
};

// the table and the form, literals or deltas, that the encoder takes for a page
struct lit_choice {
    std::size_t set = 0;
    std::size_t deltas = 0;
    unsigned bits = ~0U; // of the literals, without what the encoder wants the deltas to save
};

lit_choice choose(lit_page const& page, std::vector<std::vector<unsigned char>> const& sets) {
    auto best = lit_choice{};
    auto best_cost = ~0U;
    for (std::size_t deltas = 0; deltas < 2; ++deltas) {
        for (std::size_t k = 0; k < sets.size(); ++k) {
            auto const* const h = page[deltas].data();
            auto const* const l = sets[k].data();
            auto b = 0U;
            for (std::size_t s = 0; s < 256; ++s) {
                b += static_cast<unsigned>(h[s]) * l[s];
            }
            auto const cost = b + static_cast<unsigned>(deltas) * 8U * SEQLZ_DELTA_SAVES;
            if (cost < best_cost) {
                best = {k, deltas, b};
                best_cost = cost;
            }
        }
    }
    return best;
}

// One start of the k-means, and its bits on the pages.
std::pair<lit_result, double> lit_start(lit_input const& in, std::uint64_t seed, unsigned rounds) {
    auto const k_sets = std::size_t{SEQLZ_LIT_SETS};
    auto const& pages = in.pages;
    auto r = lit_result{};
    // a table from one page: smoothed with a tenth of the mean histogram
    auto from_page = [&](std::size_t i, std::size_t deltas) {
        auto h = std::array<double, 256>{};
        for (std::size_t s = 0; s < 256; ++s) {
            h[s] = pages[i][deltas][s] + in.mean[deltas][s] / 10.0;
        }
        return h;
    };
    // the start: pages drawn by their number of literals, for every second table their deltas
    auto rng = std::mt19937_64(seed);
    auto draw = std::discrete_distribution<std::size_t>(in.weights.begin(), in.weights.end());
    for (std::size_t k = 0; k < k_sets; ++k) {
        r.sources.push_back(from_page(draw(rng), k % 2));
        r.sets.push_back(bench::seqlz_lit_lengths(r.sources.back()));
    }
    auto assign = std::vector<std::size_t>(pages.size());
    auto total = 0.0;
    for (unsigned round = 0; round < rounds; ++round) {
        auto const before = assign;
        auto sums = std::vector<std::array<double, 256>>(k_sets, std::array<double, 256>{});
        // a table no page wants starts again from the page whose literals cost most per byte
        auto worst = std::pair<std::size_t, std::size_t>{};
        auto worst_rate = -1.0;
        r.pages.assign(k_sets, 0.0);
        total = 0.0;
        for (std::size_t i = 0; i < pages.size(); ++i) {
            auto const best = choose(pages[i], r.sets);
            // the encoder's rule
            auto const n = in.weights[i];
            auto const coded = std::ceil(best.bits / 8.0) + SEQLZ_LIT_CODED_MIN;
            if (coded >= n - std::floor(n / 16.0)) {
                assign[i] = 2 * k_sets;
                total += 8.0 * n;
                continue;
            }
            assign[i] = 2 * best.set + best.deltas;
            total += 8.0 * coded;
            ++r.pages[best.set];
            for (std::size_t s = 0; s < 256; ++s) {
                sums[best.set][s] += pages[i][best.deltas][s];
            }
            if (best.bits / n > worst_rate) {
                worst = {i, best.deltas};
                worst_rate = best.bits / n;
            }
        }
        for (std::size_t k = 0; k < k_sets; ++k) {
            r.sources[k] = r.pages[k] > 0.0 ? sums[k] : from_page(worst.first, worst.second);
            r.sets[k] = bench::seqlz_lit_lengths(r.sources[k]);
        }
        if (round > 0 && assign == before) {
            break;
        }
    }
    std::fprintf(stderr, "seed %llu: %.0f bits\n", static_cast<unsigned long long>(seed), total);
    return {std::move(r), total};
}

// SEQLZ_LIT_SETS literal tables for pages with coded literals, one chosen per page: k-means over the
// pages' histograms. Each page goes to the table that codes its literals or their deltas in the fewest
// bits, each table is the code of what its pages gave it. A page whose literals no table codes in 1/16
// fewer bytes, as seqlz_code_literals() wants, stays raw and counts for no table: otherwise the pages
// with the flattest literals got tables that never paid. The start with the fewest bits on these pages
// wins. The most used table first.
lit_result lit_sets(std::vector<lit_page> const& pages, lit_search const& opt) {
    if (pages.size() < SEQLZ_LIT_SETS) {
        throw std::runtime_error("too few pages with literals for the literal tables");
    }
    auto in = lit_input{pages, {}, {}};
    for (auto const& page : pages) {
        auto n = 0.0;
        for (std::size_t s = 0; s < 256; ++s) {
            n += page[0][s];
            in.mean[0][s] += page[0][s] / static_cast<double>(pages.size());
            in.mean[1][s] += page[1][s] / static_cast<double>(pages.size());
        }
        in.weights.push_back(n);
    }
    // the starts do not depend on each other
    auto starts = std::vector<std::pair<lit_result, double>>(opt.seeds);
    auto next = std::atomic<unsigned>{0};
    {
        auto threads = std::vector<std::jthread>();
        for (unsigned t = 0; t < std::max(1U, std::thread::hardware_concurrency() / 2); ++t) {
            threads.emplace_back([&] {
                for (auto i = next++; i < opt.seeds; i = next++) {
                    starts[i] = lit_start(in, std::uint64_t{opt.first_seed} + i, opt.rounds);
                }
            });
        }
    }
    auto const& best = std::min_element(starts.begin(), starts.end(), [](auto const& a, auto const& b) {
                           return a.second < b.second;
                       })->first;
    auto order = std::vector<std::size_t>(SEQLZ_LIT_SETS);
    for (std::size_t k = 0; k < order.size(); ++k) {
        order[k] = k;
    }
    std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) {
        return best.pages[a] > best.pages[b];
    });
    auto sorted = lit_result{};
    for (auto k : order) {
        sorted.sets.push_back(best.sets[k]);
        sorted.sources.push_back(best.sources[k]);
        sorted.pages.push_back(best.pages[k]);
    }
    return sorted;
}

// The symbols of the description of a page's own literal table (SEQLZ_LIT_OWN), counted into own: read
// with the code of seqlz_own_lengths, as the decoder reads them. Returns false for pages with another code,
// which count nothing.
bool count_own(std::span<unsigned char const> c, std::vector<double>& own) {
    if (c.size() < 3 || !(c[1] & 0x80U) || (c[2] & SEQLZ_LIT_CODE_MASK) != SEQLZ_LIT_OWN) {
        return false;
    }
    // the canonical code: the first code of each length, then the symbols in order
    static auto const symbol_of = [] {
        auto first = std::array<unsigned, 16>{};
        auto count = std::array<unsigned, 16>{};
        for (auto const l : seqlz_own_lengths) {
            ++count[l];
        }
        for (unsigned l = 2; l < 16; ++l) {
            first[l] = (first[l - 1] + count[l - 1]) << 1;
        }
        auto symbols = std::array<std::array<int, 256>, 16>{};
        for (auto& row : symbols) {
            row.fill(-1);
        }
        for (unsigned s = 0, next[16] = {}; s < SEQLZ_OWN_SYMBOLS; ++s) {
            auto const l = seqlz_own_lengths[s];
            symbols[l][first[l] + next[l]++] = static_cast<int>(s);
        }
        return symbols;
    }();
    auto const width = SEQLZ_SIZE_BITS_MIN + ((c[2] >> SEQLZ_LIT_WIDTH_AT) & 7U);
    auto pos = std::size_t{8} * SEQLZ_LIT_HEADER(width);
    auto bit = [&] {
        auto const b = pos / 8 < c.size() ? (c[pos / 8] >> (7 - pos % 8)) & 1U : 0U;
        ++pos;
        return b;
    };
    for (auto space = 0U; space < 1U << SEQLZ_LIT_BITS;) {
        auto code = 0U;
        auto sym = -1;
        for (unsigned l = 1; sym < 0 && l <= SEQLZ_OWN_CODE_BITS; ++l) {
            code = code << 1 | bit();
            sym = symbol_of[l][code];
        }
        own[static_cast<std::size_t>(sym)] += 1;
        if (static_cast<unsigned>(sym) <= SEQLZ_OWN_RUN) {
            space += (1U << SEQLZ_LIT_BITS) >> (sym + 1);
        } else {
            for (auto k = static_cast<unsigned>(sym) - SEQLZ_OWN_RUN; k > 1; --k) {
                bit();
            }
        }
    }
    return true;
}

void usage() {
    std::fprintf(stderr,
                 "usage: seqlz-train (--corpus <base> [--counts <file> | --own-counts <file>] |\n"
                 "                             --from-counts <file>)\n"
                 "                            [--lit-sets [--seeds n] [--first-seed n] [--rounds n]]\n"
                 "\n"
                 "Counts seqlz's symbols over the matches of its own matcher on every page. Prints the code\n"
                 "lengths as a C initializer.\n"
                 "--lit-sets prints the literal tables of src/seqlz_lengths.h instead, from\n"
                 "the pages with more than 64 literals: k-means from --seeds starts (128), seeds --first-seed (1)\n"
                 "on, each at most --rounds rounds (60).\n"
                 "--counts also writes the counts both kinds of tables are built from to <file>, e.g.\n"
                 "bench/seqlz_counts.txt; --from-counts builds the tables from such a file.\n"
                 "--own-counts counts only the symbols of the description of a page's own literal table, on\n"
                 "the pages level 3 gives one, and writes them into <file>, the other counts as they are.\n");
}

void print_lengths(bench::seqlz_built_tables const& t, std::string const& what) {
    auto print = [](char const* name, std::vector<unsigned char> const& l) {
        std::printf("    .%s = {", name);
        for (std::size_t i = 0; i < l.size(); ++i) {
            std::printf("%s%u", i == 0 ? "" : ", ", l[i]);
        }
        std::printf("},\n");
    };
    std::printf("/* %s, seqlz */\n{\n", what.c_str());
    print("token", t.token);
    print("ll", t.ll);
    print("ml", t.ml);
    std::printf("}\n");
}

void print_lit_sets(std::vector<std::vector<unsigned char>> const& sets, std::string const& what) {
    std::printf("/* %u tables of at most %u bits, %s, seqlz */\n{\n", SEQLZ_LIT_SETS, SEQLZ_LIT_BITS, what.c_str());
    for (auto const& l : sets) {
        std::printf("    {");
        for (std::size_t s = 0; s < l.size(); ++s) {
            std::printf("%s%u", s == 0 ? "" : ", ", l[s]);
        }
        std::printf("},\n");
    }
    std::printf("}\n");
}

} // namespace

int main(int argc, char** argv) {
    auto base = std::string();
    auto counts_out = std::string();
    auto counts_in = std::string();
    auto own_out = std::string();
    auto want_lit_sets = false;
    auto search = lit_search{};
    for (int i = 1; i < argc; ++i) {
        auto const arg = std::string_view(argv[i]);
        auto const has_value = i + 1 < argc;
        if (arg == "--corpus" && has_value) {
            base = argv[++i];
        } else if (arg == "--counts" && has_value) {
            counts_out = argv[++i];
        } else if (arg == "--own-counts" && has_value) {
            own_out = argv[++i];
        } else if (arg == "--from-counts" && has_value) {
            counts_in = argv[++i];
        } else if (arg == "--lit-sets") {
            want_lit_sets = true;
        } else if (arg == "--seeds" && has_value) {
            search.seeds = std::max(1U, static_cast<unsigned>(std::stoul(argv[++i])));
        } else if (arg == "--first-seed" && has_value) {
            search.first_seed = static_cast<unsigned>(std::stoul(argv[++i]));
        } else if (arg == "--rounds" && has_value) {
            search.rounds = std::max(1U, static_cast<unsigned>(std::stoul(argv[++i])));
        } else {
            usage();
            return 2;
        }
    }
    if (base.empty() == counts_in.empty() || (!counts_in.empty() && !(counts_out.empty() && own_out.empty())) ||
        (!counts_out.empty() && !own_out.empty())) {
        usage();
        return 2;
    }
    try {
        if (!counts_in.empty()) {
            auto in = std::ifstream(counts_in);
            if (!in) {
                throw std::runtime_error("cannot read " + counts_in);
            }
            auto const t = bench::seqlz_build_tables(bench::read_seqlz_counts(in));
            if (want_lit_sets) {
                print_lit_sets(t.lit, "from " + counts_in);
            } else {
                print_lengths(t, "from " + counts_in);
            }
            return 0;
        }
        auto const c = bench::load_corpus(base);
        if (c.page_size != SEQLZ_BLOCK_SIZE) {
            throw std::invalid_argument("the corpus has pages of " + std::to_string(c.page_size) + " bytes, this build " +
                                        std::to_string(SEQLZ_BLOCK_SIZE));
        }
        auto counts = bench::seqlz_counts{};
        counts.token.assign(SEQLZ_TOKEN_SYMBOLS, 0.0);
        counts.ll.assign(SEQLZ_LEN_SYMBOLS, 0.0);
        counts.ml.assign(SEQLZ_LEN_SYMBOLS, 0.0);
        counts.own.assign(SEQLZ_OWN_SYMBOLS, 0.0);
        auto compressed = std::vector<unsigned char>(2 * SEQLZ_BLOCK_SIZE);
        auto own_pages = std::size_t{0};
        auto state = std::make_unique<seqlz_state>();
        auto buffer = std::vector<seqlz_sequence>(SEQLZ_MAX_SEQUENCES);
        auto pages = std::size_t{0};
        auto page_lits = std::vector<lit_page>(); // per page with more than 64 literals
        for (std::size_t i = 0; i < c.size(); ++i) {
            auto const src = c.page(i);
            if (bench::analyze_page(src).same_filled) {
                continue;
            }
            ++pages;
            if (!counts_out.empty() || !own_out.empty()) {
                auto const len = seqlz_compress_block(
                    state.get(), src.data(), compressed.data(), static_cast<unsigned>(compressed.size()), SEQLZ_LEVEL_MAX);
                own_pages += count_own(std::span(compressed.data(), len), counts.own);
            }
            if (!own_out.empty()) {
                continue;
            }
            auto const sequences = std::span(buffer.data(), seqlz_find(state.get(), src.data(), buffer.data(), 2));
            // the literal bytes and their deltas, for pages with coded literals
            {
                auto in = std::size_t{0};
                auto h = lit_page{};
                auto n = std::size_t{0};
                auto last = 1U;
                for (auto const& s : sequences) {
                    auto const dist = seqlz_delta_dist(last);
                    // in the block's first 8 bytes, the first 16 literals are no deltas
                    auto const plain = in < 8 ? std::size_t{16} : std::size_t{0};
                    for (std::size_t k = 0; k < s.literals; ++k) {
                        auto const x = static_cast<unsigned char>(src[in + k]);
                        ++h[0][x];
                        ++h[1][k < plain ? x : x ^ static_cast<unsigned char>(src[in + k - dist])];
                    }
                    n += s.literals;
                    in += s.literals + s.match;
                    last = s.offset;
                }
                if (n > 64) {
                    page_lits.push_back(h);
                }
            }
            // the same symbols and the same repeat offset as seqlz_encode()
            auto last = 1U;
            auto extra = 0U;
            for (auto const& s : sequences) {
                // the last sequence, without a match, has no token and no length value
                if (s.match == 0) {
                    continue;
                }
                auto const cls = seqlz_off_class(s.offset, last);
                counts.token[seqlz_token(s.literals, s.match, cls)] += 1;
                if (s.literals >= SEQLZ_LL_CAP) {
                    counts.ll[seqlz_len_symbol(s.literals - SEQLZ_LL_CAP, &extra)] += 1;
                }
                if (s.match - 4U >= SEQLZ_ML_CAP) {
                    counts.ml[seqlz_len_symbol(s.match - 4U - SEQLZ_ML_CAP, &extra)] += 1;
                }
                last = s.offset;
            }
        }
        auto const what = "trained on " + std::to_string(pages) + " pages of " + base;
        auto const own_comment = "own: the symbols of the descriptions of the " + std::to_string(own_pages) +
                                 " pages that level 3 gives a literal table of their own, by number.";
        if (!own_out.empty()) {
            auto in = std::ifstream(own_out);
            if (!in) {
                throw std::runtime_error("cannot read " + own_out);
            }
            auto c2 = bench::read_seqlz_counts(in);
            in.close();
            c2.own = counts.own;
            std::erase_if(c2.comments, [](std::string const& l) {
                return l.starts_with("own: ");
            });
            c2.comments.push_back(own_comment);
            auto out = std::ofstream(own_out);
            bench::write_seqlz_counts(out, c2);
            if (!out) {
                throw std::runtime_error("cannot write " + own_out);
            }
            std::printf("%s\n", own_comment.c_str());
            return 0;
        }

        auto lit = lit_result{};
        if (want_lit_sets || !counts_out.empty()) {
            lit = lit_sets(page_lits, search);
        }
        if (!counts_out.empty()) {
            counts.lit = lit.sources;
            counts.lit_pages = lit.pages;
            counts.comments = {"The symbol counts seqlz's tables for " + std::to_string(SEQLZ_BLOCK_SIZE / 1024) +
                                   " KiB pages are built from: seqlz-train --from-counts <this file>",
                               "[--lit-sets] gives the code lengths. Made by seqlz-train --corpus " + base + " --counts,",
                               std::to_string(pages) + " pages, " + std::to_string(page_lits.size()) +
                                   " of them with more than 64 literals, k-means seeds " + std::to_string(search.first_seed) +
                                   " to " + std::to_string(search.first_seed + search.seeds - 1) +
                                   ". token, ll and ml: how often",
                               "each symbol occurred, by number; lit: a literal table's pages, then how often each byte",
                               "occurred as a literal on them, or as a literal's delta on the pages coded with deltas.",
                               own_comment};
            auto out = std::ofstream(counts_out);
            bench::write_seqlz_counts(out, counts);
            if (!out) {
                throw std::runtime_error("cannot write " + counts_out);
            }
        }
        if (want_lit_sets) {
            print_lit_sets(lit.sets,
                           "trained on the " + std::to_string(page_lits.size()) + " pages with more than 64 literals of " +
                               std::to_string(pages) + " pages of " + base);
        } else {
            print_lengths(bench::seqlz_build_tables(counts), what);
        }
    } catch (std::exception const& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return 0;
}

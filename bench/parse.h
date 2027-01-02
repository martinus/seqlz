// SPDX-License-Identifier: MIT OR GPL-2.0-only
#pragma once

#include <charconv>
#include <string_view>

namespace bench {

// Reads the number that s is into out; false if s is anything else.
template <typename T>
bool parse(std::string_view s, T& out) {
    auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && ptr == s.data() + s.size();
}

} // namespace bench

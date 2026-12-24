#pragma once

#include <cstddef>
#include <string>

namespace lazycode::util::token {

// Rough token estimate: one token per four characters, rounded half up.
std::size_t estimate(const char *input, std::size_t length);
inline std::size_t estimate(const std::string &input) { return estimate(input.data(), input.size()); }

}  // namespace lazycode::util::token

#include "util/token.hpp"

namespace lazycode::util::token {

std::size_t estimate(const char *, std::size_t length) { return (length + 2) / 4; }

}  // namespace lazycode::util::token

#pragma once

#include <string>
#include <string_view>

namespace lazycode::util::hash {

std::string fast(std::string_view input);    // SHA-1, hex
std::string sha256(std::string_view input);  // SHA-256, hex

}  // namespace lazycode::util::hash

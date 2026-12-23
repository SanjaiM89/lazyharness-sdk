#pragma once

#include <cstdint>
#include <vector>

namespace lazycode::ai::utils {

// Concatenate byte chunks. Upstream returns the single chunk itself when there
// is one; C++ values are copies, so a single chunk is copied unchanged.
std::vector<uint8_t> concatBytes(const std::vector<std::vector<uint8_t>> &chunks);

}  // namespace lazycode::ai::utils

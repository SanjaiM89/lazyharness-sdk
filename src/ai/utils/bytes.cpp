#include "ai/utils/bytes.hpp"

#include <cstddef>

namespace lazycode::ai::utils {

std::vector<uint8_t> concatBytes(const std::vector<std::vector<uint8_t>> &chunks) {
  if (chunks.size() == 1) return chunks[0];
  size_t total = 0;
  for (const auto &chunk : chunks) total += chunk.size();
  std::vector<uint8_t> bytes;
  bytes.reserve(total);
  for (const auto &chunk : chunks) bytes.insert(bytes.end(), chunk.begin(), chunk.end());
  return bytes;
}

}  // namespace lazycode::ai::utils

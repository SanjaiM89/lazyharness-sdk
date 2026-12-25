#pragma once

#include <string>
#include <string_view>

namespace lazycode::util::codemode_zstd {

// Compresses bytes as one standard zstd frame at the given compression level.
// The frame header pledges the uncompressed size, matching Node's async zstd
// options, so every runtime variant can read the output. Throws
// std::invalid_argument for an out-of-range level and std::runtime_error when
// libzstd fails.
std::string compress(std::string_view bytes, int level);

// Decompresses one standard zstd frame, including frames without a pledged
// content size. Throws std::runtime_error on invalid or truncated input.
std::string decompress(std::string_view bytes);

}  // namespace lazycode::util::codemode_zstd

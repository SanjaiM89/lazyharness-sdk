#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace lazycode::util {

// Unpadded URL-safe base64 of the UTF-8 encoding of value.
std::string base64Encode(std::string_view value);

// Decodes unpadded URL-safe base64 into UTF-8. Throws std::invalid_argument on
// invalid input.
std::string base64Decode(std::string_view value);

// 32-bit FNV-1a over UTF-16 code units, rendered in base 36. Empty input has no
// checksum.
std::optional<std::string> checksum(std::string_view content);
std::optional<std::string> sampledChecksum(std::string_view content, size_t limit = 500000);

}  // namespace lazycode::util

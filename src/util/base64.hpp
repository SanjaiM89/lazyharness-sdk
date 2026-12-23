#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lazycode::util {

// Standard base64 with padding.
std::string bytesToBase64(std::span<const uint8_t> bytes);

// Decodes standard base64. Throws std::invalid_argument on invalid input,
// like the browser atob.
std::vector<uint8_t> base64ToBytes(std::string_view value);

// Whether a value is standard base64 with padding.
bool isBase64(std::string_view value);

}  // namespace lazycode::util

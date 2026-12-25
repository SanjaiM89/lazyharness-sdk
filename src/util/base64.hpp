#pragma once

#include <cstdint>
#include <optional>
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

// Unpadded base64url (RFC 4648 section 5), like Buffer.toString("base64url").
std::string bytesToBase64Url(std::span<const uint8_t> bytes);

// Decodes canonical, unpadded base64url. Returns nothing for invalid
// characters, padding, a truncated group or non-zero trailing bits, so only
// text `bytesToBase64Url` would produce decodes.
std::optional<std::vector<uint8_t>> base64UrlToBytes(std::string_view value);

}  // namespace lazycode::util

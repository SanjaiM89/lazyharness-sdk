#pragma once

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lazycode::util::mime {

std::string detect(const std::vector<uint8_t> &bytes);
std::optional<std::string> detectMedia(const std::vector<uint8_t> &bytes);

// The bare type, lowercased and without parameters: `Application/PDF;
// name=a.pdf` is `application/pdf`.
std::string essence(std::string_view value);

// Validates non-empty standard base64 (ignoring ASCII whitespace).
bool isValidBase64(std::string_view value);

// Sniffs media magic bytes from the leading 48 decoded bytes of a base64
// string.
std::optional<std::string> detectMediaFromBase64(std::string_view value);

bool isTextual(std::string_view value);

const std::set<std::string> &audioVideo();

}  // namespace lazycode::util::mime

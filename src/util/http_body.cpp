#include "util/http_body.hpp"

#include <cctype>
#include <cstdint>
#include <limits>
#include <string>

namespace lazycode::util::http_body {
namespace {

// Number.parseInt(text, 10) followed by Number.isSafeInteger(value) && value >= 0.
// Parses a sign and the longest decimal digit prefix; the rest is ignored.
std::optional<uint64_t> declaredSize(const std::optional<std::string> &header) {
  if (!header) return std::nullopt;
  size_t index = 0;
  while (index < header->size() &&
         std::isspace(static_cast<unsigned char>((*header)[index])) != 0) {
    index++;
  }
  bool negative = false;
  if (index < header->size() && ((*header)[index] == '+' || (*header)[index] == '-')) {
    negative = (*header)[index] == '-';
    index++;
  }
  bool anyDigit = false;
  bool overflow = false;
  uint64_t value = 0;
  constexpr uint64_t maxSafe = 9007199254740991ULL;
  while (index < header->size() && (*header)[index] >= '0' && (*header)[index] <= '9') {
    anyDigit = true;
    const uint64_t digit = static_cast<uint64_t>((*header)[index] - '0');
    if (value > (maxSafe - digit) / 10) {
      overflow = true;
    } else {
      value = value * 10 + digit;
    }
    index++;
  }
  if (!anyDigit || overflow) return std::nullopt;
  // parseInt("-0") is negative zero, which Number.isSafeInteger accepts and
  // value >= 0 keeps.
  if (negative && value != 0) return std::nullopt;
  return value;
}

}  // namespace

Result<std::string, std::string> collectBoundedResponseBody(const Response &response, size_t maximumBytes,
                                                             const std::function<std::string()> &tooLarge) {
  if (const auto declared = declaredSize(response.contentLength);
      declared && *declared > static_cast<uint64_t>(maximumBytes)) {
    return Result<std::string, std::string>::err(tooLarge());
  }
  std::string body;
  while (response.nextChunk) {
    const std::optional<std::string> chunk = response.nextChunk();
    if (!chunk) break;
    if (chunk->empty()) continue;
    if (chunk->size() > maximumBytes - body.size() ||
        body.size() + chunk->size() > maximumBytes) {
      return Result<std::string, std::string>::err(tooLarge());
    }
    body.append(*chunk);
  }
  return Result<std::string, std::string>::ok(std::move(body));
}

}  // namespace lazycode::util::http_body

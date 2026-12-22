#include "util/encode.hpp"

#include <algorithm>
#include <cstdint>

#include "util/base64.hpp"
#include "util/js_text.hpp"

namespace lazycode::util {
namespace {

std::string base36(uint32_t value) {
  constexpr char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
  if (value == 0) return "0";
  std::string out;
  while (value > 0) {
    out.push_back(digits[value % 36]);
    value /= 36;
  }
  std::reverse(out.begin(), out.end());
  return out;
}

uint32_t fnv1a(std::u16string_view content) {
  uint32_t hash = 0x811c9dc5u;
  for (const char16_t unit : content) {
    hash ^= unit;
    hash *= 0x01000193u;
  }
  return hash;
}

std::optional<std::string> checksumUtf16(std::u16string_view content) {
  if (content.empty()) return std::nullopt;
  return base36(fnv1a(content));
}

}  // namespace

std::string base64Encode(std::string_view value) {
  const auto bytes = std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(value.data()), value.size());
  std::string encoded = bytesToBase64(bytes);
  std::replace(encoded.begin(), encoded.end(), '+', '-');
  std::replace(encoded.begin(), encoded.end(), '/', '_');
  while (!encoded.empty() && encoded.back() == '=') encoded.pop_back();
  return encoded;
}

std::string base64Decode(std::string_view value) {
  std::string standard(value);
  std::replace(standard.begin(), standard.end(), '-', '+');
  std::replace(standard.begin(), standard.end(), '_', '/');
  const auto bytes = base64ToBytes(standard);
  return std::string(reinterpret_cast<const char *>(bytes.data()), bytes.size());
}

std::optional<std::string> checksum(std::string_view content) { return checksumUtf16(utf8ToUtf16(content)); }

std::optional<std::string> sampledChecksum(std::string_view content, size_t limit) {
  const std::u16string text = utf8ToUtf16(content);
  if (text.empty()) return std::nullopt;
  if (text.size() <= limit) return checksumUtf16(text);

  constexpr int64_t size = 4096;
  const auto length = static_cast<int64_t>(text.size());
  const int64_t points[] = {0, length / 4, length / 2, length * 3 / 4, length};
  std::string sampled = std::to_string(length) + ":";
  bool first = true;
  for (const int64_t point : points) {
    const int64_t start = std::max<int64_t>(0, std::min(length - size, point - size / 2));
    if (!first) sampled += ":";
    first = false;
    sampled += checksumUtf16(std::u16string_view(text).substr(static_cast<size_t>(start), size)).value_or("");
  }
  return sampled;
}

}  // namespace lazycode::util

#include "util/base64.hpp"

#include <array>
#include <stdexcept>

namespace lazycode::util {
namespace {

constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

constexpr std::array<int8_t, 256> makeTable() {
  std::array<int8_t, 256> table{};
  for (auto &entry : table) entry = -1;
  for (int index = 0; index < 64; index++) table[static_cast<unsigned char>(alphabet[index])] = static_cast<int8_t>(index);
  return table;
}

constexpr auto table = makeTable();

bool isSpace(char value) {
  return value == ' ' || value == '\t' || value == '\n' || value == '\r' || value == '\f';
}

}  // namespace

std::string bytesToBase64(std::span<const uint8_t> bytes) {
  std::string out;
  out.reserve((bytes.size() + 2) / 3 * 4);
  size_t index = 0;
  while (index + 3 <= bytes.size()) {
    const uint32_t chunk = (uint32_t(bytes[index]) << 16) | (uint32_t(bytes[index + 1]) << 8) | bytes[index + 2];
    out.push_back(alphabet[(chunk >> 18) & 0x3f]);
    out.push_back(alphabet[(chunk >> 12) & 0x3f]);
    out.push_back(alphabet[(chunk >> 6) & 0x3f]);
    out.push_back(alphabet[chunk & 0x3f]);
    index += 3;
  }
  const size_t rest = bytes.size() - index;
  if (rest == 1) {
    const uint32_t chunk = uint32_t(bytes[index]) << 16;
    out.push_back(alphabet[(chunk >> 18) & 0x3f]);
    out.push_back(alphabet[(chunk >> 12) & 0x3f]);
    out.push_back('=');
    out.push_back('=');
  } else if (rest == 2) {
    const uint32_t chunk = (uint32_t(bytes[index]) << 16) | (uint32_t(bytes[index + 1]) << 8);
    out.push_back(alphabet[(chunk >> 18) & 0x3f]);
    out.push_back(alphabet[(chunk >> 12) & 0x3f]);
    out.push_back(alphabet[(chunk >> 6) & 0x3f]);
    out.push_back('=');
  }
  return out;
}

std::vector<uint8_t> base64ToBytes(std::string_view value) {
  std::vector<uint8_t> out;
  out.reserve(value.size() / 4 * 3);
  uint32_t buffer = 0;
  int bits = 0;
  bool padding = false;
  size_t symbols = 0;
  for (char raw : value) {
    if (isSpace(raw)) continue;
    if (raw == '=') {
      padding = true;
      continue;
    }
    if (padding) throw std::invalid_argument("invalid base64: data after padding");
    const int decoded = table[static_cast<unsigned char>(raw)];
    if (decoded < 0) throw std::invalid_argument("invalid base64 character");
    buffer = (buffer << 6) | static_cast<uint32_t>(decoded);
    bits += 6;
    symbols++;
    if (bits >= 8) {
      bits -= 8;
      out.push_back(static_cast<uint8_t>((buffer >> bits) & 0xff));
    }
  }
  if (bits >= 6) throw std::invalid_argument("invalid base64: truncated input");
  if (symbols % 4 == 1) throw std::invalid_argument("invalid base64: length");
  return out;
}

bool isBase64(std::string_view value) {
  try {
    (void)base64ToBytes(value);
    return true;
  } catch (const std::invalid_argument &) {
    return false;
  }
}

}  // namespace lazycode::util

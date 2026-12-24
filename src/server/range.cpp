#include "server/range.hpp"

#include <cctype>
#include <limits>

namespace lazycode::server::byte_range {

namespace {

bool isSpace(char c) {
  return std::isspace(static_cast<unsigned char>(c)) != 0;
}

std::string_view trim(std::string_view input) {
  while (!input.empty() && isSpace(input.front())) input.remove_prefix(1);
  while (!input.empty() && isSpace(input.back())) input.remove_suffix(1);
  return input;
}

bool consumePrefix(std::string_view &input, std::string_view prefix) {
  if (input.size() < prefix.size()) return false;
  for (std::size_t i = 0; i < prefix.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(input[i])) !=
        std::tolower(static_cast<unsigned char>(prefix[i])))
      return false;
  }
  input.remove_prefix(prefix.size());
  return true;
}

std::size_t parseDigits(std::string_view digits) {
  std::size_t value = 0;
  constexpr std::size_t kMax = std::numeric_limits<std::size_t>::max();
  for (char c : digits) {
    const std::size_t digit = static_cast<std::size_t>(c - '0');
    if (value > (kMax - digit) / 10) return kMax;
    value = value * 10 + digit;
  }
  return value;
}

}  // namespace

Parsed parse(const std::optional<std::string_view> &header, std::size_t size) {
  if (!header) return std::nullopt;
  std::string_view rest = trim(*header);
  if (!consumePrefix(rest, "bytes=")) return std::nullopt;
  while (!rest.empty() && isSpace(rest.front())) rest.remove_prefix(1);

  const std::size_t firstStart = 0;
  std::size_t firstLen = 0;
  while (firstStart + firstLen < rest.size() &&
         std::isdigit(static_cast<unsigned char>(rest[firstStart + firstLen])))
    ++firstLen;
  std::string_view firstDigits = rest.substr(0, firstLen);
  rest.remove_prefix(firstLen);

  while (!rest.empty() && isSpace(rest.front())) rest.remove_prefix(1);
  if (rest.empty() || rest.front() != '-') return std::nullopt;
  rest.remove_prefix(1);
  while (!rest.empty() && isSpace(rest.front())) rest.remove_prefix(1);

  std::size_t secondLen = 0;
  while (secondLen < rest.size() && std::isdigit(static_cast<unsigned char>(rest[secondLen])))
    ++secondLen;
  std::string_view secondDigits = rest.substr(0, secondLen);
  rest.remove_prefix(secondLen);

  while (!rest.empty() && isSpace(rest.front())) rest.remove_prefix(1);
  if (!rest.empty()) return std::nullopt;

  if (firstDigits.empty() && secondDigits.empty()) return std::nullopt;

  if (firstDigits.empty()) {
    const std::size_t suffix = parseDigits(secondDigits);
    if (suffix == 0 || size == 0) return std::variant<ByteRange, Unsatisfiable>(Unsatisfiable{});
    const std::size_t start = size > suffix ? size - suffix : 0;
    return std::variant<ByteRange, Unsatisfiable>(ByteRange{start, size - 1});
  }

  const std::size_t start = parseDigits(firstDigits);
  const std::size_t end = secondDigits.empty() ? size - 1 : parseDigits(secondDigits);
  if (start > end || start >= size) return std::variant<ByteRange, Unsatisfiable>(Unsatisfiable{});
  return std::variant<ByteRange, Unsatisfiable>(ByteRange{start, end < size - 1 ? end : size - 1});
}

}  // namespace lazycode::server::byte_range

#include "ai/claude_agent/tools/names.hpp"

#include <cctype>

#include "util/hash.hpp"
#include "util/js_text.hpp"

namespace lazycode::ai::claude_agent::tools::names {
namespace {

bool isSafeUnit(char16_t unit) {
  const unsigned char letter = static_cast<unsigned char>(unit);
  return (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') ||
         (letter >= '0' && letter <= '9') || letter == '_' || letter == '-';
}

}  // namespace

std::string shortName(std::string_view name) {
  const std::u16string units = lazycode::util::utf8ToUtf16(name);
  const std::size_t limit = 64 - PREFIX.length();
  bool safe = units.size() <= limit;
  for (const char16_t unit : units) {
    if (!isSafeUnit(unit)) {
      safe = false;
      break;
    }
  }
  if (safe) return std::string(name);

  const std::string hash = lazycode::util::hash::sha256(name).substr(0, 10);
  const std::size_t keep = limit - 11;
  std::u16string sanitized = units;
  for (auto &unit : sanitized) {
    if (!isSafeUnit(unit)) unit = u'_';
  }
  if (sanitized.size() > keep) sanitized.resize(keep);
  return lazycode::util::utf16ToUtf8(sanitized) + "_" + hash;
}

std::optional<std::string> original(std::string_view name, const std::vector<std::string> &toolNames) {
  for (const auto &tool : toolNames) {
    if (std::string(PREFIX) + shortName(tool) == name) return tool;
  }
  return std::nullopt;
}

}  // namespace lazycode::ai::claude_agent::tools::names

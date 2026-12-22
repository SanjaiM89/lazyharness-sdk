#include "util/text_boundary.hpp"

#include <optional>

#include "util/js_text.hpp"

namespace lazycode::util::text_boundary {
namespace {

// String.prototype.charCodeAt returns NaN outside the string; model that as
// an absent value because NaN fails every comparison.
std::optional<char16_t> charCodeAt(std::u16string_view text, int64_t index) {
  if (index < 0 || index >= static_cast<int64_t>(text.size())) return std::nullopt;
  return text[static_cast<size_t>(index)];
}

bool isHighSurrogate(std::optional<char16_t> code) { return code && *code >= 0xd800 && *code <= 0xdbff; }
bool isLowSurrogate(std::optional<char16_t> code) { return code && *code >= 0xdc00 && *code <= 0xdfff; }

}  // namespace

std::u16string head(std::u16string_view text, int64_t limit) {
  if (static_cast<int64_t>(text.size()) <= limit) return std::u16string(text);
  const auto code = charCodeAt(text, limit - 1);
  return jsSliceUtf16(text, 0, isHighSurrogate(code) ? limit - 1 : limit);
}

std::u16string tail(std::u16string_view text, int64_t limit) {
  if (static_cast<int64_t>(text.size()) <= limit) return std::u16string(text);
  const int64_t start = static_cast<int64_t>(text.size()) - limit;
  const auto code = charCodeAt(text, start);
  return jsSliceUtf16(text, isLowSurrogate(code) ? start + 1 : start, static_cast<int64_t>(text.size()));
}

}  // namespace lazycode::util::text_boundary

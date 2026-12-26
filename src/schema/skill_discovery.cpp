#include "schema/skill_discovery.hpp"

#include <cctype>
#include <optional>
#include <string>

#include "util/js_text.hpp"
#include "util/url.hpp"

namespace lazycode::schema::skill_discovery {

namespace {

std::optional<std::string> decodeURIComponent(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (size_t index = 0; index < text.size(); ++index) {
    if (text[index] != '%') {
      out.push_back(text[index]);
      continue;
    }
    const auto hex = [](char value) -> int {
      if (value >= '0' && value <= '9') return value - '0';
      if (value >= 'a' && value <= 'f') return value - 'a' + 10;
      if (value >= 'A' && value <= 'F') return value - 'A' + 10;
      return -1;
    };
    if (index + 2 >= text.size()) return std::nullopt;
    const int high = hex(text[index + 1]);
    const int low = hex(text[index + 2]);
    if (high < 0 || low < 0) return std::nullopt;
    out.push_back(static_cast<char>(high * 16 + low));
    index += 2;
  }
  if (util::utf16ToUtf8(util::utf8ToUtf16(out)) != out) return std::nullopt;
  return out;
}

bool isAbsoluteWin32(std::string_view value) {
  if (value.empty()) return false;
  if (value.front() == '/' || value.front() == '\\') return true;
  if (value.size() >= 3 && std::isalpha(static_cast<unsigned char>(value[0])) != 0 && value[1] == ':' &&
      (value[2] == '/' || value[2] == '\\')) {
    return true;
  }
  return false;
}

}  // namespace

bool isSafeSegment(std::string_view value) {
  if (value.empty() || value == "." || value == "..") return false;
  return value.find('/') == std::string_view::npos && value.find('\\') == std::string_view::npos &&
         value.find('\0') == std::string_view::npos;
}

bool isSafeRelativePath(std::string_view value) {
  if (value.empty()) return false;
  if (value.find('\\') != std::string_view::npos || value.find('\0') != std::string_view::npos ||
      value.find('?') != std::string_view::npos || value.find('#') != std::string_view::npos) {
    return false;
  }
  if (util::Url::parse(value).has_value()) return false;
  if (value.front() == '/' || isAbsoluteWin32(value)) return false;

  size_t start = 0;
  while (start <= value.size()) {
    const size_t slash = value.find('/', start);
    const size_t end = slash == std::string_view::npos ? value.size() : slash;
    const auto decoded = decodeURIComponent(value.substr(start, end - start));
    if (!decoded || !isSafeSegment(*decoded)) return false;
    if (slash == std::string_view::npos) break;
    start = slash + 1;
  }
  return true;
}

}  // namespace lazycode::schema::skill_discovery

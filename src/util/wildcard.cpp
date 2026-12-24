#include "util/wildcard.hpp"

#include <regex>
#include <string>

namespace lazycode::util::wildcard {

namespace {

bool defaultIgnoreCase() {
#if defined(_WIN32)
  return true;
#else
  return false;
#endif
}

std::string normalizeSlashes(std::string_view input) {
  std::string out(input);
  for (char &c : out) {
    if (c == '\\') c = '/';
  }
  return out;
}

bool isRegexMeta(char c) {
  switch (c) {
    case '.':
    case '+':
    case '^':
    case '$':
    case '{':
    case '}':
    case '(':
    case ')':
    case '|':
    case '[':
    case ']':
    case '\\':
      return true;
    default:
      return false;
  }
}

}  // namespace

bool match(std::string_view input, std::string_view pattern, std::optional<bool> ignoreCase) {
  const std::string normalized = normalizeSlashes(input);
  const std::string source = normalizeSlashes(pattern);
  std::string escaped;
  escaped.reserve(source.size() * 4);
  for (char c : source) {
    if (c == '*') {
      escaped += ".*";
    } else if (c == '?') {
      escaped += ".";
    } else if (isRegexMeta(c)) {
      escaped.push_back('\\');
      escaped.push_back(c);
    } else {
      escaped.push_back(c);
    }
  }
  // A trailing " .*" matches an optional " ..." tail.
  if (escaped.size() >= 3 && escaped.compare(escaped.size() - 3, 3, " .*") == 0) {
    escaped.replace(escaped.size() - 3, 3, "( .*)?");
  }
  // Dot-all: unescaped dots match any character, including newlines.
  std::string regexSource;
  regexSource.reserve(escaped.size() * 4);
  for (std::size_t i = 0; i < escaped.size(); ++i) {
    const char c = escaped[i];
    if (c == '\\' && i + 1 < escaped.size()) {
      regexSource.push_back(c);
      regexSource.push_back(escaped[++i]);
    } else if (c == '.') {
      regexSource += "[\\s\\S]";
    } else {
      regexSource.push_back(c);
    }
  }
  const auto flags = std::regex::ECMAScript |
                     ((ignoreCase.value_or(defaultIgnoreCase())) ? std::regex::icase : std::regex::flag_type{});
  try {
    const std::regex regex("^" + regexSource + "$", flags);
    return std::regex_search(normalized, regex);
  } catch (const std::regex_error &) {
    return false;
  }
}

}  // namespace lazycode::util::wildcard

#include "schema/codemode_api.hpp"

#include <cctype>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lazycode::schema::codemode_api {

namespace {

constexpr std::string_view PREFIX = "opencode:///";

bool startsWith(std::string_view value, std::string_view prefix) {
  return value.size() >= prefix.size() && value.substr(0, prefix.size()) == prefix;
}

std::string lowercase(std::string_view value) {
  std::string out(value);
  for (char &c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

// WHATWG URL parsing removes ASCII tab and newline before parsing.
std::string stripTabsAndNewlines(std::string_view value) {
  std::string out;
  out.reserve(value.size());
  for (char c : value) {
    if (c == '\t' || c == '\n' || c == '\r') continue;
    out += c;
  }
  return out;
}

void appendEncoded(std::string &out, unsigned char byte) {
  char buffer[4];
  std::snprintf(buffer, sizeof(buffer), "%%%02X", byte);
  out += buffer;
}

bool singleDot(const std::string &segment) {
  if (segment == ".") return true;
  return lowercase(segment) == "%2e";
}

bool doubleDot(const std::string &segment) {
  if (segment == "..") return true;
  const std::string lower = lowercase(segment);
  return lower == ".%2e" || lower == "%2e." || lower == "%2e%2e";
}

// Path percent-encode set (C0 controls, space, `"`, `#`, `<`, `>`, `?`, `` ` ``,
// `{`, `}` and non-ASCII). `#` and `?` cannot remain in the path after
// splitting, but are kept for completeness.
bool encodePathByte(unsigned char byte) {
  if (byte <= 0x20 || byte >= 0x7f) return true;
  switch (byte) {
    case '"':
    case '#':
    case '<':
    case '>':
    case '?':
    case '`':
    case '{':
    case '}':
      return true;
    default:
      return false;
  }
}

bool encodeQueryByte(unsigned char byte) {
  if (byte <= 0x20 || byte >= 0x7f) return true;
  switch (byte) {
    case '"':
    case '#':
    case '<':
    case '>':
      return true;
    default:
      return false;
  }
}

std::string encodeComponent(std::string_view value, bool (*predicate)(unsigned char)) {
  std::string out;
  out.reserve(value.size());
  for (const char c : value) {
    const auto byte = static_cast<unsigned char>(c);
    if (predicate(byte)) {
      appendEncoded(out, byte);
    } else {
      out += c;
    }
  }
  return out;
}

std::string normalizePath(std::string_view path) {
  // `path` starts with `/`. Split after the leading slash so a trailing slash
  // stays an empty segment and double slashes are preserved.
  std::string_view content = path.substr(1);
  std::vector<std::string> segments;
  size_t start = 0;
  while (true) {
    const size_t slash = content.find('/', start);
    segments.emplace_back(content.substr(start, slash == std::string_view::npos ? std::string_view::npos : slash - start));
    if (slash == std::string_view::npos) break;
    start = slash + 1;
  }

  std::vector<std::string> out;
  for (size_t index = 0; index < segments.size(); ++index) {
    const std::string &segment = segments[index];
    const bool last = index + 1 == segments.size();
    if (singleDot(segment)) {
      if (last) out.emplace_back();
      continue;
    }
    if (doubleDot(segment)) {
      if (!out.empty()) out.pop_back();
      if (last) out.emplace_back();
      continue;
    }
    out.push_back(segment);
  }

  std::string joined;
  for (size_t index = 0; index < out.size(); ++index) {
    if (index != 0) joined += '/';
    joined += out[index];
  }
  return "/" + encodeComponent(joined, encodePathByte);
}

InvalidUri invalid(std::string_view raw) { return InvalidUri{std::string(raw)}; }

}  // namespace

std::string InvalidUri::message() const {
  return "Invalid opencode URI \"" + raw +
         "\": use opencode:///api/..., for example \"opencode:///api/session\".";
}

std::string_view unavailableMessage() { return "opencode:// URLs are unavailable in this environment."; }

std::string_view disabledMessage() {
  return "opencode:// URLs are off. In a local or dev build, enable them with OPENCODE_FLAGS=opencode_api or "
         "\"experimental\": { \"opencode_api\": true }.";
}

Result<std::string, InvalidUri> path(std::string_view raw) {
  if (!startsWith(raw, PREFIX)) return Result<std::string, InvalidUri>::err(invalid(raw));

  const std::string cleaned = stripTabsAndNewlines(raw);
  // Drop the `opencode://` scheme and empty authority; the remaining text
  // starts with the path.
  const std::string_view rest = std::string_view(cleaned).substr(std::string_view("opencode://").size());

  const size_t hash = rest.find('#');
  const std::string_view beforeHash = hash == std::string_view::npos ? rest : rest.substr(0, hash);
  const size_t query = beforeHash.find('?');
  const std::string_view rawPath = query == std::string_view::npos ? beforeHash : beforeHash.substr(0, query);
  const std::string_view rawQuery =
      query == std::string_view::npos ? std::string_view() : beforeHash.substr(query + 1);

  const std::string pathname = normalizePath(rawPath);
  if (!startsWith(pathname, "/api/")) return Result<std::string, InvalidUri>::err(invalid(raw));

  std::string out = pathname;
  if (!rawQuery.empty()) {
    out += '?';
    out += encodeComponent(rawQuery, encodeQueryByte);
  }
  return Result<std::string, InvalidUri>::ok(std::move(out));
}

}  // namespace lazycode::schema::codemode_api

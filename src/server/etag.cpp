#include "server/etag.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <vector>

#include "util/base64.hpp"
#include "util/hash.hpp"

namespace lazycode::server::etag {
namespace {

bool isSpace(char value) {
  return value == ' ' || value == '\t' || value == '\n' || value == '\r' || value == '\f' || value == '\v';
}

std::string trim(std::string_view value) {
  std::size_t begin = 0;
  std::size_t end = value.size();
  while (begin < end && isSpace(value[begin])) ++begin;
  while (end > begin && isSpace(value[end - 1])) --end;
  return std::string(value.substr(begin, end - begin));
}

std::string lower(std::string_view value) {
  std::string out;
  out.reserve(value.size());
  for (const char character : value) {
    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
  }
  return out;
}

bool hasNoStore(const std::string &cacheControl) {
  const std::string value = lower(cacheControl);
  static constexpr std::string_view token = "no-store";
  std::size_t at = value.find(token);
  while (at != std::string::npos) {
    const bool before = at == 0 || isSpace(value[at - 1]) || value[at - 1] == ',';
    const std::size_t after = at + token.size();
    const bool afterOk =
        after == value.size() || isSpace(value[after]) || value[after] == '=' || value[after] == ';';
    if (before && afterOk) return true;
    at = value.find(token, at + 1);
  }
  return false;
}

bool isCacheablePath(std::string_view pathname) {
  static constexpr std::array<std::string_view, 8> paths = {
      "/api/config",   "/api/config/shell", "/api/model",    "/api/provider",
      "/api/agent",    "/api/skill",        "/api/project",  "/api/location",
  };
  return std::find(paths.begin(), paths.end(), pathname) != paths.end();
}

std::vector<uint8_t> hexBytes(std::string_view hex) {
  auto value = [](char character) -> uint8_t {
    if (character >= '0' && character <= '9') return static_cast<uint8_t>(character - '0');
    if (character >= 'a' && character <= 'f') return static_cast<uint8_t>(character - 'a' + 10);
    if (character >= 'A' && character <= 'F') return static_cast<uint8_t>(character - 'A' + 10);
    return 0;
  };
  std::vector<uint8_t> out;
  out.reserve(hex.size() / 2);
  for (std::size_t index = 0; index + 1 < hex.size(); index += 2) {
    out.push_back(static_cast<uint8_t>((value(hex[index]) << 4) | value(hex[index + 1])));
  }
  return out;
}

}  // namespace

std::string requestPathname(std::string_view url) {
  std::string_view withoutOrigin = url;
  if (!url.starts_with('/')) {
    const std::size_t marker = url.find("//");
    if (marker != std::string_view::npos && url.substr(0, marker).find('/') == std::string_view::npos) {
      std::size_t hostEnd = marker + 2;
      while (hostEnd < url.size() && url[hostEnd] != '/') ++hostEnd;
      withoutOrigin = url.substr(hostEnd);
    }
  }
  const std::size_t end = withoutOrigin.find_first_of("?#");
  return std::string(withoutOrigin.substr(0, end));
}

bool isJsonContentType(const std::optional<std::string> &contentType) {
  if (!contentType) return false;
  const std::size_t semi = contentType->find(';');
  const std::string media =
      lower(trim(semi == std::string::npos ? std::string_view(*contentType) : std::string_view(*contentType).substr(0, semi)));
  return media == "application/json" || media.ends_with("+json");
}

std::string stripWeak(std::string_view tag) {
  const std::string trimmed = trim(tag);
  if (trimmed.starts_with("W/") || trimmed.starts_with("w/")) return trimmed.substr(2);
  return trimmed;
}

bool matchesIfNoneMatch(const std::optional<std::string> &header, std::string_view etag) {
  if (!header) return false;
  const std::string trimmed = trim(*header);
  if (trimmed == "*") return true;
  const std::string target = stripWeak(etag);
  bool matched = false;
  std::size_t index = 0;
  while (index < trimmed.size()) {
    while (index < trimmed.size() &&
           (trimmed[index] == ' ' || trimmed[index] == '\t' || trimmed[index] == ',')) {
      ++index;
    }
    if (index >= trimmed.size()) break;
    if ((trimmed[index] == 'W' || trimmed[index] == 'w') && index + 1 < trimmed.size() &&
        trimmed[index + 1] == '/') {
      index += 2;
    }
    if (index >= trimmed.size() || trimmed[index] != '"') return false;
    const std::size_t close = trimmed.find('"', index + 1);
    if (close == std::string::npos) return false;
    if (trimmed.substr(index, close - index + 1) == target) matched = true;
    index = close + 1;
    while (index < trimmed.size() && (trimmed[index] == ' ' || trimmed[index] == '\t')) ++index;
    if (index < trimmed.size()) {
      if (trimmed[index] != ',') return false;
      ++index;
    }
  }
  return matched;
}

std::string mergeVary(const std::optional<std::string> &existing) {
  static constexpr std::array<std::string_view, 3> varyHeaders = {
      "Accept-Encoding", "Authorization", "X-OpenCode-Directory"};
  auto join = [](const std::vector<std::string> &tokens) {
    std::string out;
    for (std::size_t index = 0; index < tokens.size(); ++index) {
      if (index > 0) out += ", ";
      out += tokens[index];
    }
    return out;
  };
  if (!existing || trim(*existing).empty()) {
    return join({"Accept-Encoding", "Authorization", "X-OpenCode-Directory"});
  }
  std::vector<std::string> tokens;
  std::size_t start = 0;
  while (true) {
    const std::size_t comma = existing->find(',', start);
    const std::string token =
        trim(comma == std::string::npos ? std::string_view(*existing).substr(start)
                                        : std::string_view(*existing).substr(start, comma - start));
    if (!token.empty()) tokens.push_back(token);
    if (comma == std::string::npos) break;
    start = comma + 1;
  }
  std::vector<std::string> seen;
  for (const auto &token : tokens) seen.push_back(lower(token));
  if (std::find(seen.begin(), seen.end(), "*") != seen.end()) return "*";
  for (const std::string_view header : varyHeaders) {
    const std::string lowerHeader = lower(header);
    if (std::find(seen.begin(), seen.end(), lowerHeader) == seen.end()) {
      tokens.emplace_back(header);
      seen.push_back(lowerHeader);
    }
  }
  return join(tokens);
}

std::string etagFor(std::span<const uint8_t> bytes) {
  const std::string_view text(reinterpret_cast<const char *>(bytes.data()), bytes.size());
  const std::vector<uint8_t> digest = hexBytes(util::hash::sha256(text));
  return "W/\"" + util::bytesToBase64Url(digest) + "\"";
}

std::optional<Applied> apply(const Request &request, const Response &response) {
  if (request.method != "GET" && request.method != "HEAD") return std::nullopt;
  if (!isCacheablePath(requestPathname(request.url))) return std::nullopt;
  if (response.status != 200) return std::nullopt;
  if (response.etag.has_value()) return std::nullopt;
  if (response.contentEncoding.has_value()) return std::nullopt;
  if (response.cacheControl.has_value() && hasNoStore(*response.cacheControl)) return std::nullopt;
  if (response.body != Response::Body::buffered) return std::nullopt;
  if (!isJsonContentType(response.contentType)) return std::nullopt;
  if (response.contentLength.has_value() && *response.contentLength > MAX_ETAG_BYTES) return std::nullopt;
  if (response.bytes.size() > MAX_ETAG_BYTES) return std::nullopt;

  Applied out;
  out.etag = etagFor(response.bytes);
  out.cacheControl = response.cacheControl.value_or("no-cache");
  out.vary = mergeVary(response.vary);
  out.notModified = matchesIfNoneMatch(request.ifNoneMatch, out.etag);
  return out;
}

}  // namespace lazycode::server::etag

#include "util/gateway_url.hpp"

#include <algorithm>
#include <cctype>
#include <vector>

namespace lazycode::util {

namespace {

std::string lower(std::string_view input) {
  std::string out(input);
  for (char &c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

std::string trim(std::string_view input) {
  while (!input.empty() && static_cast<unsigned char>(input.front()) <= 0x20) input.remove_prefix(1);
  while (!input.empty() && static_cast<unsigned char>(input.back()) <= 0x20) input.remove_suffix(1);
  return std::string(input);
}

// Resolves `.` and `..` path segments the way the WHATWG URL parser does.
std::string normalizePath(std::string_view path) {
  std::vector<std::string> segments;
  std::size_t i = 0;
  bool trailingSlash = !path.empty() && path.back() == '/';
  while (i < path.size()) {
    while (i < path.size() && path[i] == '/') ++i;
    const std::size_t start = i;
    while (i < path.size() && path[i] != '/') ++i;
    if (i == start) break;
    const std::string_view segment = path.substr(start, i - start);
    if (segment == ".") {
      trailingSlash = trailingSlash || i == path.size();
    } else if (segment == "..") {
      if (!segments.empty()) segments.pop_back();
      trailingSlash = trailingSlash || i == path.size();
    } else {
      segments.emplace_back(segment);
    }
  }
  std::string out;
  for (const auto &segment : segments) {
    out.push_back('/');
    out += segment;
  }
  if (trailingSlash || out.empty()) out.push_back('/');
  return out;
}

}  // namespace

std::optional<std::string> gatewayURL(std::string_view rawInput, std::string_view suffix) {
  const std::string input = trim(rawInput);
  const std::size_t schemeEnd = input.find("://");
  if (schemeEnd == std::string::npos) return std::nullopt;
  const std::string scheme = lower(std::string_view(input).substr(0, schemeEnd));
  if (scheme != "http" && scheme != "https") return std::nullopt;
  std::string_view rest = std::string_view(input).substr(schemeEnd + 3);
  const std::size_t authorityEnd = rest.find_first_of("/?#");
  std::string authority(rest.substr(0, authorityEnd));
  std::string pathText =
      authorityEnd == std::string_view::npos ? std::string() : std::string(rest.substr(authorityEnd));
  // Drop query and hash.
  const std::size_t cut = pathText.find_first_of("?#");
  if (cut != std::string::npos) pathText.resize(cut);
  // Drop credentials.
  const std::size_t at = authority.rfind('@');
  if (at != std::string::npos) authority.erase(0, at + 1);
  if (authority.empty()) return std::nullopt;
  // A colon in brackets belongs to an IPv6 literal, not a port.
  const std::size_t portColon = authority.rfind(':');
  if (portColon != std::string::npos &&
      authority.find(']', portColon) == std::string::npos &&
      authority.find(']') == std::string::npos) {
    const std::string port = authority.substr(portColon + 1);
    if ((scheme == "http" && port == "80") || (scheme == "https" && port == "443")) {
      authority.resize(portColon);
    }
  }
  std::string origin = scheme + "://" + lower(authority);
  const std::string pathname = normalizePath(pathText.empty() ? "/" : pathText);
  std::string path = origin + (pathname == "/" && pathText.empty() ? "/" : pathname);
  while (!path.empty() && path.back() == '/') path.pop_back();
  if (!suffix.empty() && path.size() >= suffix.size() &&
      path.compare(path.size() - suffix.size(), suffix.size(), suffix) == 0) {
    path.resize(path.size() - suffix.size());
  }
  return path;
}

}  // namespace lazycode::util

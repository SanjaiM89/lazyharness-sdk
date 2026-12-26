#include "server/request_site.hpp"

#include <cctype>
#include <regex>
#include <string_view>

namespace lazycode::server::request_site {

namespace {

bool isReservedUriChar(unsigned char c) {
  switch (c) {
    case ';':
    case ',':
    case '/':
    case '?':
    case ':':
    case '@':
    case '&':
    case '=':
    case '+':
    case '$':
    case '#':
      return true;
    default:
      return false;
  }
}

int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// decodeURI: decodes percent escapes except those for reserved characters.
std::optional<std::string> decodeUri(std::string_view input) {
  std::string out;
  out.reserve(input.size());
  for (std::size_t i = 0; i < input.size(); ++i) {
    if (input[i] != '%') {
      out.push_back(input[i]);
      continue;
    }
    if (i + 2 >= input.size()) return std::nullopt;
    const int high = hexValue(input[i + 1]);
    const int low = hexValue(input[i + 2]);
    if (high < 0 || low < 0) return std::nullopt;
    const auto byte = static_cast<unsigned char>((high << 4) | low);
    if (byte < 0x80 && isReservedUriChar(byte)) {
      out.append(input.substr(i, 3));
    } else {
      out.push_back(static_cast<char>(byte));
    }
    i += 2;
  }
  return out;
}

std::string collapseSlashes(std::string_view input) {
  std::string out;
  out.reserve(input.size());
  bool previousSlash = false;
  for (char c : input) {
    if (c == '/') {
      if (previousSlash) continue;
      previousSlash = true;
    } else {
      previousSlash = false;
    }
    out.push_back(c);
  }
  return out;
}

std::string requestPathname(const std::string &url) {
  std::string withoutOrigin;
  if (!url.empty() && url.front() == '/') {
    withoutOrigin = url;
  } else {
    static const std::regex prefix("^[^/]*//[^/]*");
    withoutOrigin = std::regex_replace(url, prefix, "", std::regex_constants::format_first_only);
  }
  const auto delimiter = withoutOrigin.find_first_of("?;#");
  const std::string_view raw = delimiter == std::string::npos
                                   ? std::string_view(withoutOrigin)
                                   : std::string_view(withoutOrigin).substr(0, delimiter);
  const auto decoded = decodeUri(raw);
  if (!decoded) return collapseSlashes(raw);
  return collapseSlashes(*decoded);
}

std::optional<std::string> headerValue(const std::map<std::string, std::string> &headers,
                                       const char *name) {
  const auto found = headers.find(name);
  if (found == headers.end()) return std::nullopt;
  return found->second;
}

}  // namespace

bool rejected(const RequestSiteRequest &request, const CorsOptions &options) {
  const auto site = headerValue(request.headers, "sec-fetch-site");
  if (!site || (*site != "cross-site" && *site != "same-site")) return false;
  std::string pathname = requestPathname(request.url);
  for (char &c : pathname) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  if (pathname != "/api" && pathname.rfind("/api/", 0) != 0) return false;
  // Artifact pages render in sandboxed frames, so their own requests come from
  // an opaque origin.
  static const std::regex artifact("^/api/experimental/artifacts/[^/]+/view(/|$)");
  if (std::regex_search(pathname, artifact)) return false;
  const auto mode = headerValue(request.headers, "sec-fetch-mode");
  if (mode && *mode == "navigate") return true;
  const auto origin = headerValue(request.headers, "origin");
  if (!origin) return false;
  return !isAllowedRequestOrigin(*origin, headerValue(request.headers, "host"), options);
}

std::optional<MiddlewareResponse> middleware(const RequestSiteRequest &request,
                                             const CorsOptions &options) {
  if (!rejected(request, options)) return std::nullopt;
  return MiddlewareResponse{403,
                            schema::Json{{"_tag", "ForbiddenError"},
                                         {"message", "Cross-site requests to the API are not allowed"}}};
}

}  // namespace lazycode::server::request_site

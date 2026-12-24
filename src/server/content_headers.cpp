#include "server/content_headers.hpp"

#include <cctype>
#include <cstdio>

namespace lazycode::server::content_headers {

namespace {

constexpr std::string_view TEXT_TYPE = "text/plain; charset=utf-8";

std::string lower(std::string_view input) {
  std::string out;
  out.reserve(input.size());
  for (char c : input) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
  return out;
}

bool wordBoundary(char c) {
  return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

bool matchesMimePattern(std::string_view mime) {
  // /^(text\/html|text\/javascript|application\/(x-)?javascript)\b|[/+]xml\b/i
  const std::string lowered = lower(mime);
  for (std::string_view prefix :
       {"text/html", "text/javascript", "application/javascript", "application/x-javascript"}) {
    if (lowered.rfind(prefix, 0) == 0) {
      if (lowered.size() == prefix.size() || !wordBoundary(lowered[prefix.size()])) return true;
    }
  }
  for (std::size_t i = 0; i + 3 <= lowered.size(); ++i) {
    if (lowered[i] != '/' && lowered[i] != '+') continue;
    if (lowered.compare(i + 1, 3, "xml") != 0) continue;
    if (i + 4 == lowered.size() || !wordBoundary(lowered[i + 4])) return true;
  }
  return false;
}

// POSIX path.basename semantics, matching node:path on the server.
std::string basename(std::string_view path) {
  while (!path.empty() && path.back() == '/') path.remove_suffix(1);
  if (path.empty()) return "";
  const auto slash = path.find_last_of('/');
  if (slash == std::string_view::npos) return std::string(path);
  return std::string(path.substr(slash + 1));
}

bool isUnreserved(unsigned char c) {
  return std::isalnum(c) != 0 || c == '-' || c == '_' || c == '.' || c == '!' || c == '~';
}

std::string encodeUriComponent(std::string_view input) {
  std::string out;
  constexpr char kHex[] = "0123456789ABCDEF";
  for (unsigned char c : input) {
    if (isUnreserved(c)) {
      out.push_back(static_cast<char>(c));
    } else {
      out.push_back('%');
      out.push_back(kHex[c >> 4]);
      out.push_back(kHex[c & 0x0F]);
    }
  }
  return out;
}

}  // namespace

std::string disposition(std::string_view name) {
  if (name.empty()) return "attachment";
  std::string fallback;
  fallback.reserve(name.size());
  for (std::size_t i = 0; i < name.size();) {
    const auto lead = static_cast<unsigned char>(name[i]);
    std::size_t length = 1;
    if (lead >= 0xC2 && lead <= 0xDF) {
      length = 2;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
      length = 3;
    } else if (lead >= 0xF0 && lead <= 0xF4) {
      length = 4;
    }
    bool valid = i + length <= name.size();
    for (std::size_t k = 1; valid && k < length; ++k) {
      if ((static_cast<unsigned char>(name[i + k]) & 0xC0) != 0x80) valid = false;
    }
    if (length == 1 && lead >= 0x80) valid = false;
    if (valid && length == 1) {
      const char c = name[i];
      if (lead < 0x20 || lead > 0x7E || c == '"' || c == '\\' || c == '%') {
        fallback.push_back('_');
      } else {
        fallback.push_back(c);
      }
      i += 1;
      continue;
    }
    // A non-ASCII code point is replaced as a whole, matching JavaScript.
    fallback.push_back('_');
    i += valid ? length : 1;
  }
  std::string encoded = encodeUriComponent(name);
  // Also encode the characters encodeURIComponent leaves alone.
  std::string escaped;
  escaped.reserve(encoded.size());
  for (char c : encoded) {
    if (c == '\'' || c == '(' || c == ')' || c == '*') {
      char buffer[4];
      std::snprintf(buffer, sizeof(buffer), "%%%02X", static_cast<unsigned char>(c));
      escaped += buffer;
    } else {
      escaped.push_back(c);
    }
  }
  return "attachment; filename=\"" + fallback + "\"; filename*=UTF-8''" + escaped;
}

std::map<std::string, std::string> download(const DownloadInput &input) {
  std::map<std::string, std::string> headers;
  headers["content-type"] = matchesMimePattern(input.mime) ? std::string(TEXT_TYPE) : input.mime;
  headers["content-disposition"] = disposition(input.path ? basename(*input.path) : std::string());
  headers["content-security-policy"] = std::string(CONTENT_SECURITY_POLICY);
  headers["referrer-policy"] = "no-referrer";
  headers["x-content-type-options"] = "nosniff";
  return headers;
}

}  // namespace lazycode::server::content_headers

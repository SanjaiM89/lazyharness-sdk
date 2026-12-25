#include "util/url.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>

namespace lazycode::util {

namespace {

std::string lowerAscii(std::string value) {
  for (char &character : value) {
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  }
  return value;
}

int hexDigit(char character) {
  if (character >= '0' && character <= '9') return character - '0';
  if (character >= 'a' && character <= 'f') return character - 'a' + 10;
  if (character >= 'A' && character <= 'F') return character - 'A' + 10;
  return -1;
}

std::string encodeComponent(std::string_view value) {
  // application/x-www-form-urlencoded, as URLSearchParams serializes.
  std::string out;
  for (const char c : value) {
    const auto byte = static_cast<unsigned char>(c);
    if (std::isalnum(byte) != 0 || c == '*' || c == '-' || c == '.' || c == '_') {
      out += c;
    } else if (c == ' ') {
      out += '+';
    } else {
      char buffer[4];
      std::snprintf(buffer, sizeof(buffer), "%%%02X", byte);
      out += buffer;
    }
  }
  return out;
}

std::string decodeComponent(std::string_view value) {
  std::string out;
  for (size_t index = 0; index < value.size(); ++index) {
    if (value[index] == '+') {
      out += ' ';
    } else if (value[index] == '%' && index + 2 < value.size()) {
      const int high = hexDigit(value[index + 1]);
      const int low = hexDigit(value[index + 2]);
      if (high >= 0 && low >= 0) {
        out += static_cast<char>((high << 4) | low);
        index += 2;
      } else {
        out += value[index];
      }
    } else {
      out += value[index];
    }
  }
  return out;
}

bool isSpecialScheme(const std::string &scheme) {
  return scheme == "http" || scheme == "https" || scheme == "ws" || scheme == "wss" || scheme == "ftp";
}

bool isValidHostname(std::string_view host) {
  if (host.empty()) return false;
  for (const char c : host) {
    const auto byte = static_cast<unsigned char>(c);
    if (byte <= 0x20 || byte == 0x7f) return false;
    if (c == '/' || c == '\\' || c == '?' || c == '#' || c == '@' || c == ':' || c == '[' || c == ']') return false;
  }
  return true;
}

std::optional<std::string> normalizePort(const std::string &scheme, std::string_view raw) {
  if (raw.empty()) return std::string();
  unsigned int number = 0;
  const char *begin = raw.data();
  const char *end = begin + raw.size();
  const auto result = std::from_chars(begin, end, number);
  if (result.ec != std::errc() || result.ptr != end) return std::nullopt;
  if (number > 65535) return std::nullopt;
  if ((scheme == "http" || scheme == "ws") && number == 80) return std::string();
  if (scheme == "https" && number == 443) return std::string();
  if (scheme == "wss" && number == 443) return std::string();
  if (scheme == "ftp" && number == 21) return std::string();
  return std::to_string(number);
}

}  // namespace

std::optional<Url> Url::parse(std::string_view value) {
  const size_t colon = value.find(':');
  if (colon == std::string_view::npos || colon == 0) return std::nullopt;
  if (std::isalpha(static_cast<unsigned char>(value[0])) == 0) return std::nullopt;
  for (size_t index = 1; index < colon; ++index) {
    const char c = value[index];
    if (std::isalnum(static_cast<unsigned char>(c)) == 0 && c != '+' && c != '-' && c != '.') return std::nullopt;
  }

  Url out;
  out.scheme_ = lowerAscii(std::string(value.substr(0, colon)));
  const bool special = isSpecialScheme(out.scheme_);
  std::string_view rest = value.substr(colon + 1);
  const bool hasSlashes = rest.size() >= 2 && rest[0] == '/' && rest[1] == '/';
  if (special && !hasSlashes) return std::nullopt;

  if (hasSlashes) {
    out.hasAuthority_ = true;
    rest.remove_prefix(2);
    const size_t authorityEnd = std::min(rest.find_first_of("/?#"), rest.size());
    const std::string_view authority = rest.substr(0, authorityEnd);
    rest.remove_prefix(authorityEnd);

    std::string_view hostport = authority;
    const size_t at = authority.rfind('@');
    if (at != std::string_view::npos) {
      const std::string_view userinfo = authority.substr(0, at);
      hostport = authority.substr(at + 1);
      const size_t passwordColon = userinfo.find(':');
      if (passwordColon == std::string_view::npos) {
        out.username_ = std::string(userinfo);
      } else {
        out.username_ = std::string(userinfo.substr(0, passwordColon));
        out.password_ = std::string(userinfo.substr(passwordColon + 1));
      }
    }

    std::string_view rawHost;
    std::string_view rawPort;
    if (!hostport.empty() && hostport[0] == '[') {
      const size_t close = hostport.find(']');
      if (close == std::string_view::npos) return std::nullopt;
      rawHost = hostport.substr(0, close + 1);
      const std::string_view after = hostport.substr(close + 1);
      if (!after.empty()) {
        if (after[0] != ':') return std::nullopt;
        rawPort = after.substr(1);
      }
    } else {
      if (hostport.find(':') != std::string_view::npos) {
        const size_t portColon = hostport.find(':');
        if (hostport.find(':', portColon + 1) != std::string_view::npos) return std::nullopt;
        rawHost = hostport.substr(0, portColon);
        rawPort = hostport.substr(portColon + 1);
      } else {
        rawHost = hostport;
      }
      if (!rawHost.empty() && !isValidHostname(rawHost)) return std::nullopt;
    }
    if (rawHost.empty()) {
      if (special) return std::nullopt;
    } else {
      out.hostname_ = lowerAscii(std::string(rawHost));
    }
    const auto port = normalizePort(out.scheme_, rawPort);
    if (!port) return std::nullopt;
    out.port_ = *port;
  }

  const size_t hashStart = rest.find('#');
  std::string_view beforeHash = hashStart == std::string_view::npos ? rest : rest.substr(0, hashStart);
  if (hashStart != std::string_view::npos) out.hash_ = std::string(rest.substr(hashStart + 1));

  const size_t queryStart = beforeHash.find('?');
  std::string_view pathPart = queryStart == std::string_view::npos ? beforeHash : beforeHash.substr(0, queryStart);
  if (pathPart.empty() && out.hasAuthority_) {
    out.pathname_ = "/";
  } else {
    out.pathname_ = std::string(pathPart);
  }

  if (queryStart != std::string_view::npos) {
    const std::string_view query = beforeHash.substr(queryStart + 1);
    size_t start = 0;
    while (start <= query.size()) {
      const size_t amp = query.find('&', start);
      const std::string_view pair =
          query.substr(start, amp == std::string_view::npos ? std::string_view::npos : amp - start);
      if (!pair.empty()) {
        const size_t equals = pair.find('=');
        out.query_.emplace_back(
            decodeComponent(pair.substr(0, equals)),
            equals == std::string_view::npos ? std::string() : decodeComponent(pair.substr(equals + 1)));
      }
      if (amp == std::string_view::npos) break;
      start = amp + 1;
    }
  }
  return out;
}

std::string Url::host() const {
  if (port_.empty()) return hostname_;
  return hostname_ + ":" + port_;
}

std::string Url::origin() const {
  if (scheme_ != "http" && scheme_ != "https" && scheme_ != "ws" && scheme_ != "wss") return "null";
  return scheme_ + "://" + host();
}

std::string Url::search() const {
  if (query_.empty()) return std::string();
  std::string out = "?";
  bool first = true;
  for (const auto &[key, value] : query_) {
    if (!first) out += '&';
    first = false;
    out += encodeComponent(key);
    out += '=';
    out += encodeComponent(value);
  }
  return out;
}

std::string Url::href() const {
  std::string out = scheme_ + ":";
  if (hasAuthority_) {
    out += "//";
    if (!username_.empty() || !password_.empty()) {
      out += username_;
      if (!password_.empty()) {
        out += ':';
        out += password_;
      }
      out += '@';
    }
    out += host();
  }
  out += pathname_;
  out += search();
  if (!hash_.empty()) {
    out += '#';
    out += hash_;
  }
  return out;
}

bool Url::hasSearchParam(std::string_view key) const {
  return std::any_of(query_.begin(), query_.end(), [&](const auto &item) { return item.first == key; });
}

std::optional<std::string> Url::getSearchParam(std::string_view key) const {
  for (const auto &item : query_) {
    if (item.first == key) return item.second;
  }
  return std::nullopt;
}

void Url::setSearchParam(const std::string &key, const std::string &value) {
  bool replaced = false;
  for (auto item = query_.begin(); item != query_.end();) {
    if (item->first != key) {
      ++item;
      continue;
    }
    if (!replaced) {
      item->second = value;
      replaced = true;
      ++item;
    } else {
      item = query_.erase(item);
    }
  }
  if (!replaced) query_.emplace_back(key, value);
}

void Url::deleteSearchParam(std::string_view key) {
  query_.erase(
      std::remove_if(query_.begin(), query_.end(), [&](const auto &item) { return item.first == key; }),
      query_.end());
}

void Url::appendSearchParam(const std::string &key, const std::string &value) {
  query_.emplace_back(key, value);
}

}  // namespace lazycode::util

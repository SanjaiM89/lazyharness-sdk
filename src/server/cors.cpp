#include "server/cors.hpp"

#include <algorithm>
#include <cctype>

namespace lazycode::server {
namespace {

bool startsWith(const std::string &value, const std::string &prefix) {
  return value.size() >= prefix.size() && value.compare(0, prefix.size(), prefix) == 0;
}

std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return value;
}

// Mirrors `^https:\/\/([a-z0-9-]+\.)*opencode\.ai$`.
bool isOpencodeOrigin(const std::string &input) {
  const std::string prefix = "https://";
  if (!startsWith(input, prefix)) return false;
  const std::string host = input.substr(prefix.size());
  const std::string suffix = "opencode.ai";
  if (host.size() < suffix.size()) return false;
  if (host.compare(host.size() - suffix.size(), suffix.size(), suffix) != 0) return false;
  std::string subdomains = host.substr(0, host.size() - suffix.size());
  if (subdomains.empty()) return true;
  // Either a single label or labels each followed by a dot.
  if (subdomains.front() == '.' || subdomains.back() != '.') return false;
  subdomains.pop_back();
  if (subdomains.empty()) return false;
  for (char ch : subdomains) {
    const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-';
    if (!ok) return false;
  }
  return true;
}

// Extracts URL.host from an origin string the way WHATWG URL does for the
// inputs the server receives: lowercase host and port, dropping the default
// port of http/https.
std::optional<std::string> urlHost(const std::string &input) {
  const auto schemeEnd = input.find("://");
  if (schemeEnd == std::string::npos) return std::nullopt;
  const std::string scheme = lower(input.substr(0, schemeEnd));
  if (scheme.empty()) return std::nullopt;
  for (char ch : scheme) {
    const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '+' || ch == '-' || ch == '.';
    if (!ok) return std::nullopt;
  }
  std::string rest = input.substr(schemeEnd + 3);
  const auto end = rest.find_first_of("/?#");
  if (end != std::string::npos) rest.resize(end);
  const auto at = rest.rfind('@');
  if (at != std::string::npos) rest = rest.substr(at + 1);
  if (rest.empty()) return std::nullopt;
  rest = lower(rest);
  if (rest.front() != '[') {
    const auto colon = rest.rfind(':');
    if (colon != std::string::npos) {
      const std::string port = rest.substr(colon + 1);
      if ((scheme == "http" && port == "80") || (scheme == "https" && port == "443")) {
        rest.resize(colon);
      }
    }
  }
  if (rest.empty()) return std::nullopt;
  return rest;
}

bool sameHost(const std::string &origin, const std::string &host) {
  const auto parsed = urlHost(origin);
  if (!parsed) return false;
  return lower(*parsed) == lower(host);
}

}  // namespace

bool isAllowedCorsOrigin(const std::optional<std::string> &input,
                         const CorsOptions &opts) {
  if (!input || input->empty()) return true;
  const std::string &origin = *input;
  if (startsWith(origin, "http://localhost:")) return true;
  if (startsWith(origin, "http://127.0.0.1:")) return true;
  if (startsWith(origin, "oc://renderer")) return true;
  if (origin == "tauri://localhost" || origin == "http://tauri.localhost" ||
      origin == "https://tauri.localhost") {
    return true;
  }
  if (isOpencodeOrigin(origin)) return true;
  if (opts.cors) {
    return std::find(opts.cors->begin(), opts.cors->end(), origin) != opts.cors->end();
  }
  return false;
}

bool isAllowedRequestOrigin(const std::optional<std::string> &input,
                            const std::optional<std::string> &host,
                            const CorsOptions &opts) {
  if (!input || input->empty()) return true;
  if (host && sameHost(*input, *host)) return true;
  return isAllowedCorsOrigin(input, opts);
}

}  // namespace lazycode::server

#include "util/mcp_codemode_defaults.hpp"

#include <cctype>
#include <map>
#include <optional>
#include <string>
#include <variant>

namespace lazycode::util::mcp_codemode_defaults {
namespace {

std::string lower(std::string value) {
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

std::string decodeQueryComponent(const std::string &value) {
  std::string out;
  for (size_t index = 0; index < value.size(); ++index) {
    if (value[index] == '+') {
      out.push_back(' ');
    } else if (value[index] == '%' && index + 2 < value.size()) {
      const int high = hexDigit(value[index + 1]);
      const int low = hexDigit(value[index + 2]);
      if (high >= 0 && low >= 0) {
        out.push_back(static_cast<char>((high << 4) | low));
        index += 2;
      } else {
        out.push_back(value[index]);
      }
    } else {
      out.push_back(value[index]);
    }
  }
  return out;
}

struct ParsedUrl {
  std::string scheme;
  std::string hostname;
  std::string origin;
  std::string pathname;
  std::string search;
  bool http = false;
};

std::optional<ParsedUrl> parseUrl(const std::string &input) {
  const auto colon = input.find(':');
  if (colon == std::string::npos || colon == 0) return std::nullopt;
  if (!std::isalpha(static_cast<unsigned char>(input[0]))) return std::nullopt;
  for (size_t index = 1; index < colon; ++index) {
    const char character = input[index];
    const bool ok = std::isalnum(static_cast<unsigned char>(character)) || character == '+' || character == '-' ||
                    character == '.';
    if (!ok) return std::nullopt;
  }
  ParsedUrl out;
  out.scheme = lower(input.substr(0, colon));
  if (out.scheme != "http" && out.scheme != "https") {
    // Other absolute schemes parse but never match the default URL patterns or PostHog's host.
    return std::nullopt;
  }
  out.http = true;
  std::string rest = input.substr(colon + 1);
  if (rest.starts_with("//")) rest = rest.substr(2);
  const auto hashPos = rest.find('#');
  if (hashPos != std::string::npos) rest.resize(hashPos);
  const auto queryPos = rest.find('?');
  if (queryPos != std::string::npos) {
    out.search = rest.substr(queryPos);
    rest.resize(queryPos);
  }
  const auto pathPos = rest.find('/');
  std::string authority = pathPos == std::string::npos ? rest : rest.substr(0, pathPos);
  out.pathname = pathPos == std::string::npos ? "/" : rest.substr(pathPos);
  const auto at = authority.rfind('@');
  if (at != std::string::npos) authority = authority.substr(at + 1);
  if (authority.empty()) return std::nullopt;

  std::string host;
  std::optional<std::string> port;
  if (authority.front() == '[') {
    const auto close = authority.find(']');
    if (close == std::string::npos) return std::nullopt;
    host = authority.substr(0, close + 1);
    if (close + 1 < authority.size() && authority[close + 1] == ':') {
      port = authority.substr(close + 2);
    }
  } else {
    const auto portColon = authority.rfind(':');
    if (portColon != std::string::npos) {
      host = authority.substr(0, portColon);
      port = authority.substr(portColon + 1);
    } else {
      host = authority;
    }
  }
  out.hostname = lower(host);
  if (out.hostname.empty()) return std::nullopt;
  out.origin = out.scheme + "://" + out.hostname;
  if (port && !port->empty() && !((out.scheme == "http" && *port == "80") ||
                                  (out.scheme == "https" && *port == "443"))) {
    out.origin += ":" + *port;
  }
  return out;
}

bool queryHas(const std::string &search, const std::string &name) {
  if (search.size() <= 1) return false;
  const std::string query = search.substr(1);
  size_t start = 0;
  while (start <= query.size()) {
    const size_t amp = query.find('&', start);
    const std::string pair =
        amp == std::string::npos ? query.substr(start) : query.substr(start, amp - start);
    if (!pair.empty()) {
      const size_t equals = pair.find('=');
      const std::string key = decodeQueryComponent(pair.substr(0, equals));
      if (key == name) return true;
    }
    if (amp == std::string::npos) break;
    start = amp + 1;
  }
  return false;
}

bool isExecutorEndpoint(const std::string &endpoint) {
  const std::string prefix = "https://executor.sh/";
  if (!endpoint.starts_with(prefix)) return false;
  const std::string rest = endpoint.substr(prefix.size());
  const auto slash = rest.find('/');
  if (slash == std::string::npos || slash == 0) return false;
  return rest.compare(slash, rest.size() - slash, "/mcp") == 0;
}

bool isPosthogHost(const std::string &hostname) {
  return hostname == "mcp.posthog.com" || hostname == "mcp-eu.posthog.com" || hostname == "mcp.us.posthog.com" ||
         hostname == "mcp.eu.posthog.com";
}

bool hasHeader(const std::map<std::string, std::string> &headers, const std::string &name) {
  for (const auto &[key, value] : headers) {
    (void)value;
    if (lower(key) == name) return true;
  }
  return false;
}

}  // namespace

void apply(schema::mcp::ServerConfig &server) {
  if (auto *local = std::get_if<schema::mcp::LocalConfig>(&server)) {
    if (local->codemode.has_value()) return;
    if (local->command.size() >= 2 && local->command[0] == "executor" && local->command[1] == "mcp") {
      local->codemode = false;
    }
    return;
  }
  auto &remote = std::get<schema::mcp::RemoteConfig>(server);
  if (remote.codemode.has_value()) return;
  const auto parsed = parseUrl(remote.url);
  if (!parsed) return;

  std::string path = parsed->pathname;
  while (!path.empty() && path.back() == '/') path.pop_back();
  const std::string endpoint = parsed->origin + path;
  if (isExecutorEndpoint(endpoint)) remote.codemode = false;

  if (isPosthogHost(parsed->hostname) && !queryHas(parsed->search, "mode") &&
      !(remote.headers && hasHeader(*remote.headers, POSTHOG_MODE_HEADER))) {
    if (!remote.headers) remote.headers.emplace();
    (*remote.headers)[POSTHOG_MODE_HEADER] = "tools";
  }
}

}  // namespace lazycode::util::mcp_codemode_defaults

#include "util/websocket_options.hpp"

#include <cctype>
#include <cstdlib>
#include <stdexcept>

#include "util/url.hpp"

namespace lazycode::util::websocket_options {

namespace {

std::string lowerAscii(std::string value) {
  for (char &character : value) {
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  }
  return value;
}

std::optional<std::string> environmentValue(const Environment &environment, const std::string &name) {
  if (const auto exact = environment.find(name); exact != environment.end()) return exact->second;
  if (const auto lower = environment.find(lowerAscii(name)); lower != environment.end()) return lower->second;
  return std::nullopt;
}

bool isSeparator(char character) {
  return character == ',' || std::isspace(static_cast<unsigned char>(character)) != 0;
}

std::vector<std::string> splitEntries(std::string_view value) {
  std::vector<std::string> entries;
  size_t index = 0;
  while (index < value.size()) {
    while (index < value.size() && isSeparator(value[index])) ++index;
    const size_t start = index;
    while (index < value.size() && !isSeparator(value[index])) ++index;
    if (index > start) entries.emplace_back(value.substr(start, index - start));
  }
  return entries;
}

bool allDigits(std::string_view value) {
  if (value.empty()) return false;
  for (const char character : value) {
    if (character < '0' || character > '9') return false;
  }
  return true;
}

bool bypassesProxy(const Url &url, const std::optional<std::string> &value) {
  if (!value || value->empty()) return false;
  const std::string port = !url.port().empty() ? url.port() : (url.scheme() == "wss" ? "443" : "80");
  const std::string &hostname = url.hostname();
  for (const std::string &entry : splitEntries(*value)) {
    if (entry == "*") return true;
    std::string host = entry;
    const size_t colon = entry.rfind(':');
    if (colon != std::string::npos && colon > 0 && allDigits(std::string_view(entry).substr(colon + 1))) {
      if (entry.substr(colon + 1) != port) continue;
      host = entry.substr(0, colon);
    }
    host = lowerAscii(std::move(host));
    if (!host.empty() && host[0] == '*') host.erase(0, 1);
    if (!host.empty() && host[0] == '.') {
      if (hostname.size() >= host.size() && hostname.compare(hostname.size() - host.size(), host.size(), host) == 0)
        return true;
    } else if (hostname == host) {
      return true;
    }
  }
  return false;
}

Environment processProxyEnvironment() {
  Environment environment;
  for (const std::string name : {"WSS_PROXY", "HTTPS_PROXY", "WS_PROXY", "HTTP_PROXY", "ALL_PROXY", "NO_PROXY"}) {
    if (const char *value = std::getenv(name.c_str())) environment.emplace(name, value);
    const std::string lower = lowerAscii(name);
    if (const char *value = std::getenv(lower.c_str())) environment.emplace(lower, value);
  }
  return environment;
}

}  // namespace

std::optional<std::string> proxy(std::string_view value, const Environment &environment) {
  const auto url = Url::parse(value);
  if (!url) throw std::invalid_argument("Invalid URL");
  if (url->hostname() == "127.0.0.1" || url->hostname() == "localhost" || url->hostname() == "::1")
    return std::nullopt;
  if (bypassesProxy(*url, environmentValue(environment, "NO_PROXY"))) return std::nullopt;
  const bool secure = url->scheme() == "wss";
  if (const auto protocol = environmentValue(environment, secure ? "WSS_PROXY" : "WS_PROXY")) return protocol;
  if (const auto standard = environmentValue(environment, secure ? "HTTPS_PROXY" : "HTTP_PROXY")) return standard;
  return environmentValue(environment, "ALL_PROXY");
}

std::optional<std::string> proxy(std::string_view value) { return proxy(value, processProxyEnvironment()); }

ClientOptions constructorOptions(const ConstructorInput &input) {
  if (std::holds_alternative<std::string>(input)) {
    return ClientOptions{std::nullopt, std::get<std::string>(input)};
  }
  if (std::holds_alternative<std::vector<std::string>>(input)) {
    return ClientOptions{std::nullopt, std::get<std::vector<std::string>>(input)};
  }
  if (std::holds_alternative<ClientOptions>(input)) {
    const auto &options = std::get<ClientOptions>(input);
    return ClientOptions{options.headers, options.protocols};
  }
  return ClientOptions{};
}

}  // namespace lazycode::util::websocket_options

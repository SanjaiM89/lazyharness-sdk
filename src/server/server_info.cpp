#include "server/server_info.hpp"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>

#include <algorithm>
#include <set>
#include <string>

namespace lazycode::server {
namespace {

struct ParsedUrl {
  std::string scheme;
  std::optional<std::string> username;
  std::optional<std::string> password;
  std::string hostname;
  std::optional<std::string> port;
  std::string path;
  std::string search;
  std::string hash;
  bool valid = false;
};

ParsedUrl parseUrl(const std::string &input) {
  ParsedUrl out;
  const auto schemeEnd = input.find("://");
  if (schemeEnd == std::string::npos) return out;
  out.scheme = input.substr(0, schemeEnd);
  std::string rest = input.substr(schemeEnd + 3);
  const auto hashPos = rest.find('#');
  if (hashPos != std::string::npos) {
    out.hash = rest.substr(hashPos);
    rest.resize(hashPos);
  }
  const auto queryPos = rest.find('?');
  if (queryPos != std::string::npos) {
    out.search = rest.substr(queryPos);
    rest.resize(queryPos);
  }
  const auto pathPos = rest.find('/');
  std::string authority = rest;
  if (pathPos != std::string::npos) {
    out.path = rest.substr(pathPos);
    authority = rest.substr(0, pathPos);
  }
  const auto at = authority.rfind('@');
  if (at != std::string::npos) {
    const std::string userinfo = authority.substr(0, at);
    const auto colon = userinfo.find(':');
    if (colon == std::string::npos) {
      out.username = userinfo;
    } else {
      out.username = userinfo.substr(0, colon);
      out.password = userinfo.substr(colon + 1);
    }
    authority = authority.substr(at + 1);
  }
  if (!authority.empty() && authority.front() == '[') {
    const auto close = authority.find(']');
    if (close == std::string::npos) return out;
    out.hostname = authority.substr(0, close + 1);
    if (close + 1 < authority.size() && authority[close + 1] == ':') {
      out.port = authority.substr(close + 2);
    }
  } else {
    const auto colon = authority.rfind(':');
    if (colon != std::string::npos) {
      out.hostname = authority.substr(0, colon);
      out.port = authority.substr(colon + 1);
    } else {
      out.hostname = authority;
    }
  }
  out.valid = !out.scheme.empty();
  return out;
}

std::string formatUrl(const ParsedUrl &url, const std::string &hostname) {
  std::string out = url.scheme + "://";
  if (url.username) {
    out += *url.username;
    if (url.password) out += ":" + *url.password;
    out += "@";
  }
  out += hostname;
  if (url.port) out += ":" + *url.port;
  out += url.path;
  out += url.search;
  out += url.hash;
  if (!out.empty() && out.back() == '/') out.pop_back();
  return out;
}

}  // namespace

InterfaceMap systemNetworkInterfaces() {
  InterfaceMap out;
  ifaddrs *addresses = nullptr;
  if (getifaddrs(&addresses) != 0) return out;
  for (ifaddrs *entry = addresses; entry != nullptr; entry = entry->ifa_next) {
    if (entry->ifa_addr == nullptr) continue;
    const int family = entry->ifa_addr->sa_family;
    if (family != AF_INET && family != AF_INET6) continue;
    char buffer[INET6_ADDRSTRLEN] = {};
    if (family == AF_INET) {
      auto *address = reinterpret_cast<sockaddr_in *>(entry->ifa_addr);
      if (inet_ntop(AF_INET, &address->sin_addr, buffer, sizeof(buffer)) == nullptr) continue;
    } else {
      auto *address = reinterpret_cast<sockaddr_in6 *>(entry->ifa_addr);
      if (inet_ntop(AF_INET6, &address->sin6_addr, buffer, sizeof(buffer)) == nullptr) continue;
    }
    NetworkInterface item;
    item.address = buffer;
    item.family = family == AF_INET ? "IPv4" : "IPv6";
    item.internal = (entry->ifa_flags & IFF_LOOPBACK) != 0;
    out[entry->ifa_name ? entry->ifa_name : ""].push_back(std::move(item));
  }
  freeifaddrs(addresses);
  return out;
}

std::vector<std::string> connectionURLs(const std::string &value,
                                        const std::optional<std::string> &requestedHostname,
                                        const InterfacesProvider &interfaces) {
  const ParsedUrl url = parseUrl(value);
  if (!url.valid) return {value};
  const std::string hostname = requestedHostname.value_or(url.hostname);
  std::optional<std::string> family;
  if (hostname == "0.0.0.0") family = "IPv4";
  else if (hostname == "::" || hostname == "[::]") family = "IPv6";
  if (!family) return {value};

  InterfaceMap entries;
  try {
    entries = interfaces ? interfaces() : InterfaceMap{};
  } catch (...) {
    entries.clear();
  }

  const std::string loopbackHost = *family == "IPv6" ? "[::1]" : "127.0.0.1";
  std::vector<std::string> out;
  std::set<std::string> seen;
  auto add = [&](const std::string &candidate) {
    if (seen.insert(candidate).second) out.push_back(candidate);
  };
  add(formatUrl(url, loopbackHost));
  for (const auto &[name, list] : entries) {
    (void)name;
    for (const auto &entry : list) {
      if (entry.internal || entry.family != *family) continue;
      const std::string host = *family == "IPv6" ? "[" + entry.address + "]" : entry.address;
      add(formatUrl(url, host));
    }
  }
  return out;
}

}  // namespace lazycode::server

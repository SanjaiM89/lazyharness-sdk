#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lazycode::server {

struct NetworkInterface {
  std::string address;
  std::string family;  // "IPv4" or "IPv6"
  bool internal = false;
};

using InterfaceMap = std::map<std::string, std::vector<NetworkInterface>>;
using InterfacesProvider = std::function<InterfaceMap()>;

// Enumerates the host's network interfaces through getifaddrs.
InterfaceMap systemNetworkInterfaces();

std::vector<std::string> connectionURLs(const std::string &value,
                                        const std::optional<std::string> &requestedHostname = std::nullopt,
                                        const InterfacesProvider &interfaces = systemNetworkInterfaces);

}  // namespace lazycode::server

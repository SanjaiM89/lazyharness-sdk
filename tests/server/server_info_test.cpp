#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "server/server_info.hpp"

namespace {
using namespace lazycode::server;
}  // namespace

TEST_CASE("lists non-internal interfaces of the bound family after loopback", "[server][server-info]") {
  const auto urls = connectionURLs(
      "http://0.0.0.0:4096", std::nullopt, []() {
        return InterfaceMap{
            {"lo",
             {NetworkInterface{"127.0.0.1", "IPv4", true}}},
            {"eth0",
             {NetworkInterface{"10.0.0.2", "IPv4", false}}},
        };
      });
  REQUIRE(urls == std::vector<std::string>{"http://127.0.0.1:4096", "http://10.0.0.2:4096"});
}

TEST_CASE("falls back to loopback when interface enumeration fails", "[server][server-info]") {
  InterfacesProvider fail = []() -> InterfaceMap {
    throw std::runtime_error("A system error occurred: getifaddrs returned an error");
  };
  REQUIRE(connectionURLs("http://0.0.0.0:4096", std::nullopt, fail) ==
          std::vector<std::string>{"http://127.0.0.1:4096"});
  REQUIRE(connectionURLs("http://[::]:4096", std::string("::"), fail) ==
          std::vector<std::string>{"http://[::1]:4096"});
}

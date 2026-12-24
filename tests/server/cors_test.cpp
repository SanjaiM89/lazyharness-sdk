#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "server/cors.hpp"

namespace {
using lazycode::server::CorsOptions;
using lazycode::server::isAllowedCorsOrigin;
using lazycode::server::isAllowedRequestOrigin;

std::optional<std::string> opt(const char *value) {
  if (value == nullptr) return std::nullopt;
  return std::string(value);
}
}  // namespace

TEST_CASE("custom origins extend the defaults without allowing other origins", "[server][cors]") {
  CorsOptions options;
  options.cors = std::vector<std::string>{"http://192.168.1.10:3001", "https://example.com"};
  REQUIRE_FALSE(isAllowedCorsOrigin(opt("http://192.168.1.10:3001")));
  REQUIRE(isAllowedCorsOrigin(opt("http://192.168.1.10:3001"), options));
  REQUIRE(isAllowedCorsOrigin(opt("https://example.com"), options));
  REQUIRE(isAllowedCorsOrigin(opt("http://localhost:3001"), options));
  REQUIRE(isAllowedCorsOrigin(opt("https://app.opencode.ai"), options));
  REQUIRE(isAllowedCorsOrigin(std::nullopt, options));
  REQUIRE_FALSE(isAllowedCorsOrigin(opt("http://192.168.1.10:3002"), options));
  REQUIRE_FALSE(isAllowedCorsOrigin(opt("https://example.com.evil.test"), options));
  REQUIRE_FALSE(isAllowedCorsOrigin(opt("http://example.com"), options));
  REQUIRE_FALSE(isAllowedCorsOrigin(opt("null"), options));
}

TEST_CASE("PTY origin checks use the same allowlist and retain same-host access", "[server][cors]") {
  CorsOptions options;
  options.cors = std::vector<std::string>{"http://192.168.1.10:3001"};
  REQUIRE_FALSE(isAllowedRequestOrigin(opt("http://192.168.1.10:3001"), opt("192.168.1.10:1029")));
  REQUIRE(isAllowedRequestOrigin(opt("http://192.168.1.10:3001"), opt("192.168.1.10:1029"), options));
  REQUIRE(isAllowedRequestOrigin(opt("http://192.168.1.10:1029"), opt("192.168.1.10:1029"), options));
  REQUIRE_FALSE(isAllowedRequestOrigin(opt("http://192.168.1.10:3002"), opt("192.168.1.10:1029"), options));
}

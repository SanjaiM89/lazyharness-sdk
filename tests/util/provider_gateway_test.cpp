#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "util/gateway_url.hpp"
#include "util/hash.hpp"
#include "util/provider_gateway.hpp"

using lazycode::util::gatewayURL;
using lazycode::util::provider_gateway::fingerprint;

TEST_CASE("keeps the URL as entered without its query, hash, trailing slashes or suffix", "[provider-gateway]") {
  REQUIRE(gatewayURL(" https://proxy.example.com/team/v1/?x=1#top ", "/v1") == "https://proxy.example.com/team");
  REQUIRE(gatewayURL("http://localhost:4000", "/v1") == "http://localhost:4000");
  REQUIRE(gatewayURL("https://kong.example.com/openai/chat/completions", "/chat/completions") ==
          "https://kong.example.com/openai");
}

TEST_CASE("strips the suffix once, only at the end", "[provider-gateway]") {
  REQUIRE(gatewayURL("https://proxy.example.com/v1/v1", "/v1") == "https://proxy.example.com/v1");
  REQUIRE(gatewayURL("https://proxy.example.com/v1beta", "/v1") == "https://proxy.example.com/v1beta");
}

TEST_CASE("rejects anything but an http(s) URL", "[provider-gateway]") {
  REQUIRE_FALSE(gatewayURL("proxy.example.com", "/v1").has_value());
  REQUIRE_FALSE(gatewayURL("ftp://proxy.example.com", "/v1").has_value());
}

TEST_CASE("is the shared cache's fingerprint, or empty without a secret", "[provider-gateway]") {
  REQUIRE(fingerprint("sk-secret") == lazycode::util::hash::sha256("sk-secret").substr(0, 16));
  REQUIRE(fingerprint(std::nullopt).empty());
  REQUIRE(fingerprint("").empty());
}

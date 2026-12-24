#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "schema/codec.hpp"
#include "util/config_provider_options.hpp"

namespace {

using lazycode::schema::Json;
using namespace lazycode::util::config_provider_options;

}  // namespace

TEST_CASE("splits provider overlays without changing package settings", "[config-provider-options]") {
  const Json options = Json{
      {"apiKey", "secret"},
      {"baseURL", "https://openai.example/v1"},
      {"organization", "org"},
      {"headers", Json{{"x-test", "1"}, {"invalid", true}}},
      {"body", Json{{"store", true}}},
      {"nested", Json{{"camelCase", true}}},
  };
  const auto result = provider(options);
  REQUIRE(result.settings == Json{{"apiKey", "secret"},
                                  {"baseURL", "https://openai.example/v1"},
                                  {"organization", "org"},
                                  {"nested", Json{{"camelCase", true}}}});
  REQUIRE(result.headers == std::optional<Json>(Json{{"x-test", "1"}}));
  REQUIRE(result.body == std::optional<Json>(Json{{"store", true}}));
}

TEST_CASE("moves openai-compatible options the package does not read into the body", "[config-provider-options]") {
  const Json options = Json{
      {"reasoningEffort", "high"},
      {"timeout", 1000},
      {"allowed_openai_params", Json::array({"reasoning_effort"})},
      {"chat_template_kwargs", Json{{"enable_thinking", true}}},
  };
  const auto result = compatibleModel(options);
  REQUIRE(result.settings == Json{{"reasoningEffort", "high"}, {"timeout", 1000}});
  REQUIRE(result.body ==
          std::optional<Json>(Json{{"allowed_openai_params", Json::array({"reasoning_effort"})},
                                   {"chat_template_kwargs", Json{{"enable_thinking", true}}}}));
  const auto small = compatibleModel(Json{{"reasoningEffort", "low"}});
  REQUIRE(small.settings == Json{{"reasoningEffort", "low"}});
  REQUIRE_FALSE(small.body.has_value());
}

TEST_CASE("uses mechanical lowering for custom provider options", "[config-provider-options]") {
  const auto result = provider(Json{{"enabled", true}});
  REQUIRE(result.settings == Json{{"enabled", true}});
  REQUIRE_FALSE(result.headers.has_value());
  REQUIRE_FALSE(result.body.has_value());
}

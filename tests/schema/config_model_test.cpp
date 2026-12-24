#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <string>

#include "schema/codec.hpp"
#include "schema/config/model.hpp"

namespace {

using lazycode::schema::Json;
using lazycode::schema::decodeSync;
using lazycode::schema::config::model::Selection;

}  // namespace

TEST_CASE("normalizes short and explicit model selections", "[config-model]") {
  const auto shortForm = decodeSync<Selection>(Json("openrouter/openai/gpt-5#high"));
  REQUIRE(shortForm.providerID == "openrouter");
  REQUIRE(shortForm.model == "openai/gpt-5");
  REQUIRE(shortForm.variant == std::optional<std::string>("high"));

  const auto explicitForm =
      decodeSync<Selection>(Json{{"providerID", "anthropic"}, {"model", "claude-sonnet"}, {"variant", "high"}});
  REQUIRE(explicitForm.providerID == "anthropic");
  REQUIRE(explicitForm.model == "claude-sonnet");
  REQUIRE(explicitForm.variant == std::optional<std::string>("high"));
}

TEST_CASE("rejects malformed selections and reserved fragments", "[config-model]") {
  REQUIRE_THROWS_AS(decodeSync<Selection>(Json("gpt-5")), std::exception);
  REQUIRE_THROWS_AS(decodeSync<Selection>(Json("openai/gpt-5#")), std::exception);
  REQUIRE_THROWS_AS(decodeSync<Selection>(Json{{"providerID", "openai"}, {"model", "gpt-5#high"}}), std::exception);
}

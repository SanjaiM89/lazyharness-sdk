#include <catch2/catch_test_macros.hpp>

#include "ai/providers/open_responses_options.hpp"
#include "schema/codec.hpp"

namespace {

namespace open_responses = lazycode::ai::providers::open_responses_options;
using Json = lazycode::schema::Json;

}  // namespace

TEST_CASE("stateless responses keep nothing stored and request encrypted reasoning", "[providers]") {
  const auto &options = open_responses::statelessResponses();
  REQUIRE(options.native.has_value());
  const Json expected{{"store", false}, {"include", Json::array({"reasoning.encrypted_content"})}};
  REQUIRE(*options.native == expected);
  REQUIRE(options.native == open_responses::statelessResponses().native);
}

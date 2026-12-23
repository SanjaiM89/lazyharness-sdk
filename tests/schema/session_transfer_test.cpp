#include <catch2/catch_test_macros.hpp>

#include "schema/session_transfer.hpp"

using namespace lazycode::schema;
namespace transfer = lazycode::schema::session_transfer;

TEST_CASE("SessionTransfer.Data round-trips info and messages", "[session-transfer]") {
  const Json value = {{"info",
                       {{"id", "ses_test"},
                        {"projectID", "global"},
                        {"cost", 0},
                        {"tokens", {{"input", 0}, {"output", 0}, {"reasoning", 0}, {"cache", {{"read", 0}, {"write", 0}}}}},
                        {"time", {{"created", 0}, {"updated", 0}}},
                        {"location", {{"directory", "/project"}}}}},
                      {"messages", Json::array({Json{{"type", "user"}, {"id", "msg_1"}, {"time", {{"created", 1}}}, {"text", "hi"}}})}};
  const auto decoded = decode<transfer::Data>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == value);

  Json bad = value;
  bad["messages"] = Json::array({Json{{"type", "nope"}}});
  REQUIRE_FALSE(decode<transfer::Data>(bad).hasValue());
}

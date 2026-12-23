#include <catch2/catch_test_macros.hpp>

#include "schema/session_context_usage.hpp"

using namespace lazycode::schema;
namespace usage = lazycode::schema::session_context_usage;

TEST_CASE("SessionContextUsage.Info round-trips", "[session-context-usage]") {
  const Json value = {{"sessionID", "ses_test"},
                      {"throughSeq", 3},
                      {"compacted", false},
                      {"compactionCount", 1},
                      {"estimatedTotal", 120},
                      {"window",
                       {{"measured", 100},
                        {"limit", 200},
                        {"compactionTrigger", 150},
                        {"lastOutput", 10},
                        {"lastReasoning", 5},
                        {"model", {{"id", "m"}, {"providerID", "p"}}}}},
                      {"cache",
                       {{"last", {{"input", 1}, {"cacheRead", 2}, {"cacheWrite", 3}}},
                        {"session", {{"input", 4}, {"cacheRead", 5}, {"cacheWrite", 6}}},
                        {"misses", 1}}},
                      {"media", {{"count", 1}, {"bytes", 2048}}},
                      {"prompt",
                       {{"source", "live"},
                        {"system", Json::array({Json{{"label", "rules"}, {"source", "system"}, {"chars", 10}, {"tokens", 3}}})},
                        {"tools", Json::array()}}},
                      {"buckets",
                       Json::array({Json{{"id", "chat"},
                                          {"tokens", 50},
                                          {"count", 1},
                                          {"items",
                                           Json::array({Json{{"id", "i1"},
                                                              {"label", "msg"},
                                                              {"tokens", 50},
                                                              {"chars", 200},
                                                              {"ref", {{"kind", "message"}, {"messageID", "msg_1"}}}}})}}})},
                      {"steps",
                       Json::array({Json{{"seq", 1},
                                          {"messageID", "msg_1"},
                                          {"prompt", 40},
                                          {"input", 10},
                                          {"output", 5},
                                          {"reasoning", 0},
                                          {"cacheRead", 0},
                                          {"cacheWrite", 0},
                                          {"delta", -3},
                                          {"label", "step"}}})}};
  const auto decoded = decode<usage::Info>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == value);

  Json bad = value;
  bad["throughSeq"] = -1;
  REQUIRE_FALSE(decode<usage::Info>(bad).hasValue());
  bad = value;
  bad["buckets"][0]["id"] = "everything";
  REQUIRE_FALSE(decode<usage::Info>(bad).hasValue());
}

TEST_CASE("SessionContextUsage.RawInfo round-trips", "[session-context-usage]") {
  const Json value = {{"sessionID", "ses_test"},
                      {"throughSeq", 1},
                      {"source", "estimated"},
                      {"measuredPrompt", 10},
                      {"parts",
                       Json::array({Json{{"index", 0},
                                          {"slot", "messages"},
                                          {"wire", "{}"},
                                          {"role", "user"},
                                          {"category", "chat"},
                                          {"title", "hello"},
                                          {"chars", 5},
                                          {"tokens", 2},
                                          {"offsetTokens", 0}}})}};
  const auto decoded = decode<usage::RawInfo>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == value);
}

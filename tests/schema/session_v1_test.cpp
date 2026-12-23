#include <catch2/catch_test_macros.hpp>

#include "schema/v1/session.hpp"

using namespace lazycode::schema;
namespace sv1 = lazycode::schema::session_v1;

TEST_CASE("SessionV1.User message round-trips", "[session-v1]") {
  const Json value = {{"id", "msg_1"},
                      {"sessionID", "ses_test"},
                      {"role", "user"},
                      {"time", {{"created", 1}}},
                      {"agent", "build"},
                      {"model", {{"providerID", "anthropic"}, {"modelID", "claude"}}},
                      {"format", {{"type", "json_schema"}, {"schema", {{"type", "object"}}}}}};
  const auto decoded = decode<sv1::Info>(value);
  REQUIRE(decoded.hasValue());
  const Json encoded = encode(decoded.value());
  REQUIRE(encoded["format"]["retryCount"] == Json(2));
  REQUIRE(encoded["time"] == value["time"]);
  REQUIRE(encoded["agent"] == "build");
}

TEST_CASE("SessionV1.Assistant message round-trips with an API error", "[session-v1]") {
  const Json value = {{"id", "msg_2"},
                      {"sessionID", "ses_test"},
                      {"role", "assistant"},
                      {"time", {{"created", 1}, {"completed", 2}}},
                      {"error",
                       {{"name", "APIError"},
                        {"data", {{"message", "boom"}, {"isRetryable", true}, {"statusCode", 500}}}}},
                      {"parentID", "msg_1"},
                      {"modelID", "claude"},
                      {"providerID", "anthropic"},
                      {"mode", "build"},
                      {"agent", "build"},
                      {"path", {{"cwd", "/project"}, {"root", "/project"}}},
                      {"cost", 0.5},
                      {"tokens", {{"input", 1}, {"output", 2}, {"reasoning", 0}, {"cache", {{"read", 3}, {"write", 4}}}}},
                      {"finish", "stop"}};
  const auto decoded = decode<sv1::Info>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == value);

  Json bad = value;
  bad["time"]["created"] = -1;
  REQUIRE_FALSE(decode<sv1::Info>(bad).hasValue());
  bad = value;
  bad["error"]["name"] = "MysteryError";
  REQUIRE_FALSE(decode<sv1::Info>(bad).hasValue());
}

TEST_CASE("SessionV1 parts round-trip", "[session-v1]") {
  const Json text = {{"id", "prt_1"},
                     {"sessionID", "ses_test"},
                     {"messageID", "msg_1"},
                     {"type", "text"},
                     {"text", "hi"},
                     {"time", {{"start", 1}}}};
  const auto decodedText = decode<sv1::Part>(text);
  REQUIRE(decodedText.hasValue());
  REQUIRE(encode(decodedText.value()) == text);

  const Json tool = {{"id", "prt_2"},
                     {"sessionID", "ses_test"},
                     {"messageID", "msg_1"},
                     {"type", "tool"},
                     {"callID", "call_1"},
                     {"tool", "read"},
                     {"state",
                      {{"status", "completed"},
                       {"input", Json::object()},
                       {"output", "ok"},
                       {"title", "Read"},
                       {"metadata", Json::object()},
                       {"time", {{"start", 1}, {"end", 2}}},
                       {"attachments",
                        Json::array({Json{{"id", "prt_3"},
                                           {"sessionID", "ses_test"},
                                           {"messageID", "msg_1"},
                                           {"type", "file"},
                                           {"mime", "text/plain"},
                                           {"url", "file:///tmp/a.txt"},
                                           {"source",
                                            {{"type", "symbol"},
                                             {"text", {{"value", "v"}, {"start", 0}, {"end", 1}}},
                                             {"path", "/tmp/a.txt"},
                                             {"range", {{"start", {{"line", 0}, {"character", 0}}}, {"end", {{"line", 0}, {"character", 1}}}}},
                                             {"name", "v"},
                                             {"kind", 12}}}}})}}}};
  const auto decodedTool = decode<sv1::Part>(tool);
  REQUIRE(decodedTool.hasValue());
  REQUIRE(encode(decodedTool.value()) == tool);

  Json bad = text;
  bad["id"] = "nope";
  REQUIRE_FALSE(decode<sv1::Part>(bad).hasValue());
}

TEST_CASE("SessionV1.Info round-trips", "[session-v1]") {
  const Json value = {{"id", "ses_test"},
                      {"slug", "slug-1"},
                      {"projectID", "global"},
                      {"directory", "/project"},
                      {"version", "1"},
                      {"time", {{"created", 1}, {"updated", 2}}}};
  const auto decoded = decode<sv1::SessionInfo>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == value);

  Json full = value;
  full["cost"] = 1.5;
  full["permission"] = Json::array({Json{{"permission", "read"}, {"pattern", "*"}, {"action", "allow"}}});
  full["revert"] = {{"messageID", "msg_1"}, {"snapshot", "tree"}};
  const auto decodedFull = decode<sv1::SessionInfo>(full);
  REQUIRE(decodedFull.hasValue());
  REQUIRE(encode(decodedFull.value()) == full);
}

TEST_CASE("owns all SessionV1 definitions", "[session-v1]") {
  std::vector<std::string> types;
  int durable = 0;
  for (const auto &definition : sv1::events::Definitions()) {
    types.push_back(definition.type());
    if (definition.isDurable()) {
      ++durable;
      REQUIRE(definition.durable()->aggregate == "sessionID");
      REQUIRE(definition.durable()->version == 1);
    }
  }
  REQUIRE(types == std::vector<std::string>{"session.created",
                                            "session.updated",
                                            "session.deleted",
                                            "message.updated",
                                            "message.removed",
                                            "message.part.updated",
                                            "message.part.removed",
                                            "message.part.delta",
                                            "session.diff",
                                            "session.error"});
  REQUIRE(durable == 7);
}

TEST_CASE("SessionV1 identifiers ascend", "[session-v1]") {
  REQUIRE(sv1::isValidMessageID(sv1::ascendingMessageID()));
  REQUIRE(sv1::isValidPartID(sv1::ascendingPartID()));
  REQUIRE(sv1::ascendingMessageID("msg_given") == "msg_given");
  REQUIRE_FALSE(sv1::isValidMessageID("prt_1"));
  REQUIRE_FALSE(sv1::isValidPartID("msg_1"));
}

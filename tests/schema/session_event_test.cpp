#include <catch2/catch_test_macros.hpp>

#include "schema/session_event.hpp"
#include "schema/session_message.hpp"

using namespace lazycode::schema;
namespace se = lazycode::schema::session_event;

TEST_CASE("session event definitions inventory splits durable and ephemeral", "[session-event]") {
  REQUIRE(se::Definitions().size() == 53);
  REQUIRE(se::EphemeralDefinitions().size() == 6);
  REQUIRE(se::DurableDefinitions().size() == 49);
  bool usageRecorded = false;
  bool contentUpdated = false;
  for (const auto &definition : se::DurableDefinitions()) {
    if (definition.type() == "session.usage.recorded") usageRecorded = true;
    if (definition.type() == "session.message.content.updated") contentUpdated = true;
  }
  REQUIRE(usageRecorded);
  REQUIRE(contentUpdated);
  for (const auto &definition : se::Definitions()) {
    REQUIRE(definition.type() != "session.usage.recorded");
    REQUIRE(definition.type() != "session.message.content.updated");
  }
  REQUIRE(se::Deleted().durable()->version == 2);
  REQUIRE(se::Forked().durable()->version == 2);
  REQUIRE(se::Created().durable()->version == 1);
  REQUIRE(se::Created().durable()->aggregate == "sessionID");
  REQUIRE_FALSE(se::text::Delta().isDurable());
}

TEST_CASE("session.created round-trips its data", "[session-event]") {
  const Json value = {{"sessionID", "ses_test"},
                      {"projectID", "global"},
                      {"location", {{"directory", "/project"}}},
                      {"slug", "slug-1"},
                      {"version", "1"},
                      {"title", "Hello"},
                      {"parentID", "ses_parent"}};
  const auto decoded = se::Created().decodeData(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(se::Created().encodeData(decoded.value()) == value);
}

TEST_CASE("session.inbox.enqueued carries the nested item payload", "[session-event]") {
  const Json value = {{"sessionID", "ses_test"},
                      {"inboxID", "msg_1"},
                      {"item", {{"type", "user"}, {"payload", {{"text", "hello"}}}, {"delivery", "queue"}}}};
  const auto decoded = se::InboxEnqueued().decodeData(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(se::InboxEnqueued().encodeData(decoded.value()) == value);
}

TEST_CASE("session.tool.success requires non-empty content", "[session-event]") {
  const Json base = {{"sessionID", "ses_test"}, {"assistantMessageID", "msg_1"}, {"id", "call_1"}, {"executed", true}};
  Json empty = base;
  empty["content"] = Json::array();
  REQUIRE_FALSE(se::tool::Success().decodeData(empty).hasValue());
  Json good = base;
  good["content"] = Json::array({Json{{"type", "text"}, {"text", "ok"}}});
  const auto decoded = se::tool::Success().decodeData(good);
  REQUIRE(decoded.hasValue());
  REQUIRE(se::tool::Success().encodeData(decoded.value()) == good);
}

TEST_CASE("session.retry.scheduled requires a positive attempt", "[session-event]") {
  const Json value = {{"sessionID", "ses_test"},
                      {"assistantMessageID", "msg_1"},
                      {"attempt", 0},
                      {"at", 10},
                      {"error", {{"type", "provider.error"}, {"message", "boom"}}}};
  REQUIRE_FALSE(se::RetryScheduled().decodeData(value).hasValue());
}

TEST_CASE("assistant terminal diagnostics remain optional and round trip", "[session-terminal]") {
  const Json assistant = {{"id", "msg_terminal"},
                          {"type", "assistant"},
                          {"agent", "build"},
                          {"model", {{"providerID", "openai"}, {"id", "gpt-test"}}},
                          {"content", Json::array()},
                          {"time", {{"created", 0}}}};
  const auto decoded = decode<session_message::Info>(assistant);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == assistant);

  Json withFinish = assistant;
  withFinish["finish"] = "content-filter";
  withFinish["rawFinish"] = "SAFETY";
  withFinish["native"] = Json{{"promptFeedback", {{"blockReason", "SAFETY"}}}};
  const auto decodedFull = decode<session_message::Info>(withFinish);
  REQUIRE(decodedFull.hasValue());
  REQUIRE(encode(decodedFull.value()) == withFinish);
}

TEST_CASE("failed steps only override the assistant finish for content filters", "[session-terminal]") {
  const Json base = {{"sessionID", "ses_terminal"},
                     {"assistantMessageID", "msg_terminal"},
                     {"error", {{"type", "provider.content-filter"}, {"message", "Blocked"}}}};
  const auto decoded = se::step::Failed().decodeData(base);
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value() == base);

  Json filtered = base;
  filtered["finish"] = "content-filter";
  filtered["rawFinish"] = "SAFETY";
  const auto decodedFiltered = se::step::Failed().decodeData(filtered);
  REQUIRE(decodedFiltered.hasValue());
  REQUIRE(decodedFiltered.value() == filtered);

  Json stopped = base;
  stopped["finish"] = "stop";
  REQUIRE_FALSE(se::step::Failed().decodeData(stopped).hasValue());
}

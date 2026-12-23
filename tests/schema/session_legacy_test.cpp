#include <catch2/catch_test_macros.hpp>

#include "schema/session_event.hpp"
#include "schema/session_legacy.hpp"
#include "schema/session_message.hpp"

using namespace lazycode::schema;
namespace legacy = lazycode::schema::session_legacy;

namespace {

const Json ref = {{"sessionID", "ses_legacy"}, {"assistantMessageID", "msg_legacy"}};
const Json tokens = {{"input", 0}, {"output", 0}, {"reasoning", 0}, {"cache", {{"read", 0}, {"write", 0}}}};
const Json native = {{"signature", "kept"}};
const Json textPart = {{"type", "text"}, {"text", "hi"}, {"state", native}};
const Json result = {{"result", "kept"}};
const Json toolPart = {{"type", "tool"},
                       {"id", "call"},
                       {"name", "search"},
                       {"providerState", native},
                       {"providerResultState", result},
                       {"state", {{"status", "streaming"}, {"input", ""}}},
                       {"time", {{"created", 0}}}};

Json decodeEvent(const std::string &type, const Json &data) {
  const auto definitions = event::durableMap(session_event::DurableDefinitions());
  const auto found = definitions.find(type);
  REQUIRE(found != definitions.end());
  const Json upgraded = legacy::event(found->second.type(), data);
  const auto decoded = found->second.decodeData(upgraded);
  REQUIRE(decoded.hasValue());
  return decoded.value();
}

Json merged(Json base, const Json &extra) {
  for (const auto &[key, value] : extra.items()) base[key] = value;
  return base;
}

}  // namespace

TEST_CASE("upgrades %s", "[session-legacy]") {
  const std::vector<std::pair<std::string, Json>> cases = {
      {"session.text.ended.1", merged(ref, {{"ordinal", 0}, {"text", "hi"}, {"state", native}})},
      {"session.reasoning.started.1", merged(ref, {{"ordinal", 0}, {"state", native}})},
      {"session.reasoning.ended.1", merged(ref, {{"ordinal", 0}, {"text", "thought"}, {"state", native}})},
      {"session.tool.called.1", merged(ref, {{"id", "call"}, {"input", Json::object()}, {"executed", true}, {"state", native}})},
      {"session.step.ended.1", merged(ref, {{"finish", "stop"}, {"providerState", native}, {"cost", 0}, {"tokens", tokens}})},
      {"session.step.failed.1",
       merged(ref, {{"error", {{"type", "provider.unknown"}, {"message", "failed"}}}, {"providerState", native}})},
      {"session.compaction.ended.1",
       {{"sessionID", "ses_legacy"}, {"reason", "auto"}, {"text", "s"}, {"recent", ""}, {"providerState", native}}},
  };
  for (const auto &[type, data] : cases) {
    CAPTURE(type);
    REQUIRE(decodeEvent(type, data)["native"] == native);
  }
}

TEST_CASE("upgrades %s result native data", "[session-legacy]") {
  const std::vector<std::pair<std::string, Json>> cases = {
      {"session.tool.success.2",
       merged(ref, {{"id", "call"}, {"content", Json::array({Json{{"type", "text"}, {"text", "done"}}})}, {"executed", true}})},
      {"session.tool.failed.2",
       merged(ref, {{"id", "call"}, {"error", {{"type", "tool.execution"}, {"message", "failed"}}}, {"executed", true}})},
  };
  for (const auto &[type, data] : cases) {
    CAPTURE(type);
    REQUIRE(decodeEvent(type, merged(data, {{"resultState", native}}))["native"] == native);
  }
}

TEST_CASE("upgrades replaced assistant content without touching tool status", "[session-legacy]") {
  const Json decoded = decodeEvent("session.message.content.updated.1",
                                   {{"sessionID", "ses_legacy"},
                                    {"messageID", ref["assistantMessageID"]},
                                    {"content", Json::array({textPart, toolPart})}});
  REQUIRE(decoded["content"][0]["native"] == native);
  REQUIRE(decoded["content"][1]["native"] == merged(native, result));
  REQUIRE(decoded["content"][1]["state"] == toolPart["state"]);
}

TEST_CASE("leaves current and unrelated payloads unchanged", "[session-legacy]") {
  Json current = merged(ref, {{"ordinal", 0}, {"text", "hi"}, {"native", native}});
  REQUIRE(legacy::event("session.text.ended", current) == current);
  Json success = merged(ref, {{"id", "call"}, {"content", Json::array()}, {"executed", true}, {"native", native}});
  REQUIRE(legacy::event("session.tool.success", success) == success);
  const Json user = {{"type", "user"}, {"text", "hi"}, {"state", native}};
  REQUIRE(legacy::message(Json("user"), user) == user);
}

TEST_CASE("keeps the current name when a payload carries both", "[session-legacy]") {
  REQUIRE(legacy::event("session.text.ended", Json{{"text", "hi"}, {"state", {{"old", true}}}, {"native", native}}) ==
          Json({{"text", "hi"}, {"native", native}}));
}

TEST_CASE("merges legacy tool result data over call data without touching lifecycle state", "[session-legacy]") {
  Json part = toolPart;
  part["native"] = {{"itemId", "shared"}, {"call", true}};
  part["providerResultState"] = {{"itemId", "shared"}, {"result", true}};
  const Json upgraded = legacy::message(Json("assistant"), Json{{"content", Json::array({part})}});
  REQUIRE(upgraded["content"][0]["native"] == Json({{"itemId", "shared"}, {"call", true}, {"result", true}}));
  REQUIRE(upgraded["content"][0]["state"] == toolPart["state"]);
}

TEST_CASE("upgrades assistant and compaction messages", "[session-legacy]") {
  const Json assistant = legacy::message(Json("assistant"), {{"providerState", native}, {"content", Json::array({textPart, toolPart})}});
  const Json expectedAssistant = {
      {"native", native},
      {"content",
       Json::array(
           {textPart, {{"type", "tool"}, {"id", "call"}, {"name", "search"}, {"native", merged(native, result)}, {"state", toolPart["state"]}, {"time", toolPart["time"]}}})}};
  // The text part upgrades its state to native as well.
  Json expectedText = textPart;
  expectedText.erase("state");
  expectedText["native"] = native;
  Json expected = expectedAssistant;
  expected["content"][0] = expectedText;
  REQUIRE(assistant == expected);

  REQUIRE(legacy::message(Json("compaction"), {{"status", "completed"}, {"providerState", native}}) ==
          Json({{"status", "completed"}, {"native", native}}));
}

TEST_CASE("moves the kept text a compaction stored in recent into metadata", "[session-legacy]") {
  REQUIRE(legacy::message(Json("compaction"),
                          {{"status", "completed"}, {"recent", "[User]: kept"}, {"metadata", {{"source", "x"}}}}) ==
          Json({{"status", "completed"}, {"metadata", {{"recent", "[User]: kept"}, {"source", "x"}}}}));
  REQUIRE(legacy::message(Json("compaction"), {{"status", "completed"}, {"recent", ""}}) == Json({{"status", "completed"}}));
  REQUIRE(legacy::event("session.compaction.ended", {{"reason", "auto"}, {"text", "s"}, {"recent", "[User]: kept"}}) ==
          Json({{"reason", "auto"}, {"text", "s"}}));
  REQUIRE(legacy::event("session.compaction.started", {{"reason", "auto"}, {"recent", ""}}) == Json({{"reason", "auto"}}));
}

TEST_CASE("moves a provider compaction's window from providerContext into native", "[session-legacy]") {
  const Json messages = Json::array({Json{{"role", "assistant"},
                                           {"content", Json::array({Json{{"type", "compaction"},
                                                                           {"provider", "openai"},
                                                                           {"encrypted", "opaque"}}})}}});
  const Json providerContext = {{"version", 1}, {"provenance", {{"providerID", "openai"}}}, {"messages", messages}};
  REQUIRE(legacy::message(Json("compaction"),
                          {{"status", "completed"}, {"summary", ""}, {"native", {{"step", true}}}, {"providerContext", providerContext}}) ==
          Json({{"status", "completed"}, {"summary", ""}, {"native", {{"messages", messages}}}}));
  REQUIRE(legacy::event("session.compaction.ended", {{"reason", "auto"}, {"text", ""}, {"providerContext", providerContext}}) ==
          Json({{"reason", "auto"}, {"text", ""}, {"native", {{"messages", messages}}}}));
}

TEST_CASE("upgrades exported messages before decoding", "[session-legacy]") {
  const Json message = {{"id", "msg_legacy"},
                        {"type", "assistant"},
                        {"agent", "build"},
                        {"model", {{"providerID", "anthropic"}, {"id", "claude"}}},
                        {"providerState", native},
                        {"content", Json::array({textPart, Json{{"type", "reasoning"}, {"text", "thought"}, {"state", native}}})},
                        {"time", {{"created", 0}}}};
  const Json upgraded = legacy::messages(Json::array({message}));
  const auto decoded = decode<std::vector<session_message::Info>>(upgraded);
  REQUIRE(decoded.hasValue());
  const auto &assistant = std::get<session_message::Assistant>(decoded.value()[0]);
  REQUIRE(assistant.native == std::optional<session_message::Native>(session_message::Native{{"signature", "kept"}}));
  REQUIRE(std::holds_alternative<session_message::AssistantText>(assistant.content[0]));
  REQUIRE(std::holds_alternative<session_message::AssistantReasoning>(assistant.content[1]));
}

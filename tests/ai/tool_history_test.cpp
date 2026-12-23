#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/tool_history.hpp"

namespace {

namespace ais = lazycode::ai::schema;
using Json = lazycode::schema::Json;
using lazycode::ai::tool_history::normalizeToolHistory;
using Message = ais::Message;

// Messages are compared by their wire encoding: not every part struct has a
// C++ equality operator, and the wire form is the contract that matters.
Json encoded(const std::vector<Message> &messages) { return lazycode::schema::encode(messages); }

ais::ToolCallPart toolCall(std::string id, std::optional<std::string> name = std::nullopt,
                           std::optional<bool> providerExecuted = std::nullopt) {
  ais::ToolCallPart part;
  part.id = std::move(id);
  part.name = name.value_or(part.id);
  part.input = Json::object();
  part.providerExecuted = providerExecuted;
  return part;
}

ais::ToolResultPart toolResultPart(std::string id, Json value, std::optional<std::string> name = std::nullopt,
                                   std::optional<std::string> type = std::nullopt) {
  const std::string resolved = name.value_or(id);
  return ais::ToolResultPart{
      .id = std::move(id),
      .name = resolved,
      .result = ais::makeToolResultValue(value, type),
  };
}

Message toolResult(std::string id, Json value, std::optional<std::string> name = std::nullopt,
                   std::optional<std::string> type = std::nullopt) {
  return ais::ToolMessage{std::nullopt,
                          {toolResultPart(std::move(id), std::move(value), std::move(name), std::move(type))}};
}

Message assistantMessage(std::vector<ais::AssistantPart> parts) {
  ais::AssistantMessage message;
  message.content = std::move(parts);
  return message;
}

std::vector<std::string> roles(const std::vector<Message> &messages) {
  std::vector<std::string> out;
  for (const auto &message : messages) out.emplace_back(ais::role(message));
  return out;
}

const ais::ToolMessage &toolAt(const std::vector<Message> &messages, std::size_t index) {
  REQUIRE(index < messages.size());
  REQUIRE(std::holds_alternative<ais::ToolMessage>(messages[index]));
  return std::get<ais::ToolMessage>(messages[index]);
}

}  // namespace

TEST_CASE("fills missing local results before the next step", "[tool-history]") {
  const auto normalized = normalizeToolHistory({
      assistantMessage({toolCall("first"), toolCall("second")}),
      toolResult("first", "done", "wrong", "text"),
      ais::user("Continue."),
      assistantMessage({toolCall("trailing")}),
  });

  REQUIRE(roles(normalized) ==
          std::vector<std::string>{"assistant", "tool", "tool", "user", "assistant", "tool"});
  const auto &first = toolAt(normalized, 1);
  REQUIRE(first.content[0].id == "first");
  REQUIRE(first.content[0].name == "first");
  REQUIRE(toolAt(normalized, 2).content ==
          std::vector<ais::ToolResultPart>{toolResultPart("second", "Tool result missing", "second", "error")});
  const auto &trailing = std::get<ais::AssistantMessage>(normalized[4]);
  REQUIRE(std::get<ais::ToolCallPart>(trailing.content.at(0)) == toolCall("trailing"));
  REQUIRE(toolAt(normalized, 5).content ==
          std::vector<ais::ToolResultPart>{toolResultPart("trailing", "Tool result missing", "trailing", "error")});
}

TEST_CASE("fills missing results for trailing calls without replacing available results", "[tool-history]") {
  const auto calls = assistantMessage({toolCall("answered"), toolCall("unanswered")});
  const auto answered = toolResult("answered", "done", "answered", "text");
  const auto hosted = toolCall("hosted", "web_search", true);

  REQUIRE(encoded(normalizeToolHistory({calls, answered})) ==
          encoded(std::vector<Message>{calls, answered,
                                       toolResult("unanswered", "Tool result missing", "unanswered", "error")}));
  REQUIRE(encoded(normalizeToolHistory({assistantMessage({hosted})})) ==
          encoded(std::vector<Message>{assistantMessage({hosted})}));
}

TEST_CASE("normalizes empty results without changing whitespace or media", "[tool-history]") {
  const Json media = {{"type", "file"}, {"uri", "data:image/png;base64,AQID"}, {"mime", "image/png"}};
  const auto normalized = normalizeToolHistory({
      assistantMessage({toolCall("text"), toolCall("content"), toolCall("error"), toolCall("undefined"),
                         toolCall("mixed"), toolCall("whitespace")}),
      toolResult("text", "", "text", "text"),
      toolResult("content", Json::array(), "content", "content"),
      toolResult("error", "", "error", "error"),
      toolResult("undefined", Json(), "undefined"),
      toolResult("mixed", Json::array({Json{{"type", "text"}, {"text", ""}}, media}), "mixed", "content"),
      toolResult("whitespace", "   ", "whitespace", "text"),
  });

  const std::vector<ais::ToolResultValue> expected = {
      ais::ToolResultText{Json("(no tool output)")},
      ais::ToolResultText{Json("(no tool output)")},
      ais::ToolResultError{Json("(no tool output)")},
      ais::ToolResultText{Json("(no tool output)")},
      ais::ToolResultContent{{lazycode::schema::tool::Content{
          lazycode::schema::tool::FileContent{.uri = "data:image/png;base64,AQID", .mime = "image/png"}}}},
      ais::ToolResultText{Json("   ")},
  };

  std::vector<ais::ToolResultValue> actual;
  for (std::size_t index = 1; index < normalized.size(); ++index) {
    actual.push_back(toolAt(normalized, index).content[0].result);
  }
  REQUIRE(actual == expected);
}

TEST_CASE("leaves unmatched and provider-executed history unchanged", "[tool-history]") {
  const auto hostedCall = toolCall("hosted", "web_search", true);
  auto hostedResult = toolResultPart("hosted", "", "web_search", "text");
  hostedResult.providerExecuted = true;
  const auto hosted = assistantMessage({hostedCall, hostedResult});
  const auto orphan = toolResult("orphan", "ignored", "orphan", "text");

  REQUIRE(encoded(normalizeToolHistory({orphan, hosted})) == encoded(std::vector<Message>{orphan, hosted}));
}

TEST_CASE("uses a matching call as the complete tool identity", "[tool-history]") {
  auto stale = toolResultPart("call_1", "done", "wrong");
  stale.nameSpace = "stale";
  const auto normalized = normalizeToolHistory({
      assistantMessage({toolCall("call_1", "lookup")}),
      ais::ToolMessage{std::nullopt, {stale}},
  });

  const auto &result = toolAt(normalized, 1).content[0];
  REQUIRE(result.name == "lookup");
  REQUIRE(!result.nameSpace.has_value());
}

TEST_CASE("moves system updates after the results of pending calls", "[tool-history]") {
  const auto calls = assistantMessage({toolCall("first"), toolCall("second")});
  const auto first = toolResult("first", "one", "first", "text");
  const auto second = toolResult("second", "two", "second", "text");
  const auto update = ais::system("First update.");
  const auto later = ais::system("Second update.");
  const auto user = ais::user("Continue.");
  const auto missing = [](const std::string &id) {
    return toolResult(id, "Tool result missing", id, "error");
  };

  REQUIRE(encoded(normalizeToolHistory({calls, first, update, later, second, user})) ==
          encoded(std::vector<Message>{calls, first, second, update, later, user}));
  REQUIRE(encoded(normalizeToolHistory({assistantMessage({toolCall("first")}), update, user})) ==
          encoded(std::vector<Message>{assistantMessage({toolCall("first")}), missing("first"), update, user}));
  REQUIRE(encoded(normalizeToolHistory({assistantMessage({toolCall("first")}), update})) ==
          encoded(std::vector<Message>{assistantMessage({toolCall("first")}), missing("first"), update}));
}

TEST_CASE("moves effort updates after the results of pending calls", "[tool-history]") {
  const auto call = assistantMessage({toolCall("first")});
  const auto result = toolResult("first", "one", "first", "text");
  const auto effort = ais::effort("low", "high");

  REQUIRE(encoded(normalizeToolHistory({call, effort, result})) ==
          encoded(std::vector<Message>{call, result, effort}));
}

TEST_CASE("keeps system updates in place when no call is pending", "[tool-history]") {
  const std::vector<Message> history = {assistantMessage({toolCall("first")}),
                                        toolResult("first", "one", "first", "text")};
  const auto update = ais::system("Update.");
  std::vector<Message> input = {ais::user("Start."), update};
  input.insert(input.end(), history.begin(), history.end());
  input.push_back(update);
  input.push_back(ais::user("Continue."));

  // Upstream checks array identity; values are equal, which is all a C++ copy exposes.
  REQUIRE(encoded(normalizeToolHistory(input)) == encoded(input));
}

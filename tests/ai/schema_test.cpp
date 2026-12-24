#include <catch2/catch_test_macros.hpp>

#include <string>
#include <variant>
#include <vector>

#include "ai/schema/events.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/tools.hpp"
#include "schema/codec.hpp"

using namespace lazycode::ai::schema;
using lazycode::schema::decode;
using lazycode::schema::Json;

TEST_CASE("rejects invalid event type", "[ai-schema]") {
  REQUIRE_FALSE(decode<StreamEvent>(Json{{"type", "bogus"}}).hasValue());
}

TEST_CASE("finish constructors accept usage input", "[ai-schema]") {
  Usage input;
  input.inputTokens = 1;
  StepFinish step;
  step.index = 0;
  step.reason = lazycode::schema::llm::FinishReason::stop;
  step.usage = input;
  const StreamEvent stepEvent = stream_event::stepFinish(step);
  const auto &stepOut = std::get<StepFinish>(stepEvent);
  REQUIRE(stepOut.usage.has_value());
  REQUIRE(stepOut.usage->inputTokens == 1.0);

  Usage output;
  output.outputTokens = 2;
  Finish finish;
  finish.reason = lazycode::schema::llm::FinishReason::stop;
  finish.usage = output;
  const StreamEvent finishEvent = stream_event::finish(finish);
  const auto &finishOut = std::get<Finish>(finishEvent);
  REQUIRE(finishOut.usage.has_value());
  REQUIRE(finishOut.usage->outputTokens == 2.0);
}

TEST_CASE("content part tagged union exposes guards", "[ai-schema]") {
  const Json value = Json{{"type", "text"}, {"text", "hi"}};
  REQUIRE(content_part::text(value));
  REQUIRE_FALSE(content_part::media(value));
}

TEST_CASE("usage make reuses usage instances", "[ai-schema]") {
  Usage usage;
  usage.inputTokens = 1;
  const Usage copy = usage;
  REQUIRE(copy.inputTokens == 1.0);
  REQUIRE(copy == usage);
}

TEST_CASE("part makers accept optional fields", "[ai-schema]") {
  const NativeMetadata native = Json{{"openai", {{"id", "x"}}}};
  const TextPart text = textPart("hi", std::nullopt, std::optional<NativeMetadata>(native));
  REQUIRE(text.text == "hi");
  REQUIRE(text.native.has_value());
  REQUIRE(*text.native == native);

  SystemPart system;
  system.text = "rules";
  system.metadata = std::map<std::string, Json>{{"source", "agent"}};
  REQUIRE(system.text == "rules");
  REQUIRE(system.metadata->at("source") == "agent");

  const ReasoningPart reasoning = reasoningPart("think", "abc");
  REQUIRE(reasoning.text == "think");
  REQUIRE(reasoning.encrypted == "abc");

  const EffortPart effort = effortPart("high", "low");
  REQUIRE(effort.effort == "high");
  REQUIRE(effort.previous == "low");
  const EffortPart empty = effortPart();
  REQUIRE_FALSE(empty.effort.has_value());
  REQUIRE_FALSE(empty.previous.has_value());
}

TEST_CASE("text part makers accept the part without its type", "[ai-schema]") {
  const NativeMetadata native = Json{{"openai", {{"id", "x"}}}};
  const Json textPartValue = lazycode::schema::encode<TextPart>(TextPart{"hi", std::nullopt, std::optional<NativeMetadata>(native)});
  REQUIRE(textPartValue == Json{{"type", "text"}, {"text", "hi"}, {"native", Json(native)}});

  SystemPart system;
  system.text = "rules";
  system.metadata = std::map<std::string, Json>{{"source", "agent"}};
  REQUIRE(system.text == "rules");
  REQUIRE(system.metadata->at("source") == "agent");

  const ReasoningPart reasoning = reasoningPart("think", "abc");
  REQUIRE(reasoning.text == "think");
  REQUIRE(reasoning.encrypted == "abc");
}

TEST_CASE("uses the canonical schema guard", "[ai-schema]") {
  struct Case {
    Json value;
    bool expected;
  };
  const std::vector<Case> cases = {
      {Json{{"type", "json"}, {"value", {{"ok", true}}}}, true},
      {Json{{"type", "text"}, {"value", "done"}}, true},
      {Json{{"type", "error"}, {"value", "failed"}}, true},
      {Json{{"type", "content"}, {"value", {{{"type", "text"}, {"text", "done"}}}}}, true},
      {Json{{"type", "content"}, {"value", {{{"type", "text"}}}}}, false},
      {Json{{"type", "content"}, {"value", "done"}}, false},
      {Json{{"type", "json"}}, false},
      {Json{{"type", "unknown"}, {"value", "done"}}, false},
  };
  for (const auto &item : cases) REQUIRE(isToolResultValue(item.value) == item.expected);
}

TEST_CASE("accepts canonical results with extra fields", "[ai-schema]") {
  REQUIRE(isToolResultValue(Json{{"type", "json"}, {"value", {{"ok", true}}}, {"metadata", {{"source", "tool"}}}}));
  REQUIRE(isToolResultValue(Json{{"type", "content"},
                                 {"value",
                                  {{{"type", "file"},
                                    {"uri", "https://example.test/result.txt"},
                                    {"mime", "text/plain"},
                                    {"checksum", "abc"}}}},
                                 {"metadata", {{"source", "tool"}}}}));
}

TEST_CASE("defaults strings to text and non-strings to json unless overridden", "[ai-schema]") {
  REQUIRE(makeToolResultValue(Json("22°C and clear")) == ToolResultValue(ToolResultText{Json("22°C and clear")}));
  REQUIRE(makeToolResultValue(Json{{"temperature", 22}}) ==
          ToolResultValue(ToolResultJson{Json{{"temperature", 22}}}));
  REQUIRE(makeToolResultValue(Json(42)) == ToolResultValue(ToolResultJson{Json(42)}));
  REQUIRE(makeToolResultValue(Json(nullptr)) == ToolResultValue(ToolResultJson{Json(nullptr)}));
  REQUIRE(makeToolResultValue(Json("22°C and clear"), "json") ==
          ToolResultValue(ToolResultJson{Json("22°C and clear")}));
}

TEST_CASE("AI errors expose the shared runtime tag", "[ai-schema]") {
  InvalidRequest invalid;
  invalid.message = "invalid";
  const AIError error{invalid, std::nullopt};
  REQUIRE(AIError::type == "AI.Error");
  REQUIRE(error.message() == "invalid");
  REQUIRE(message(error.reason) == "invalid");
}

TEST_CASE("AI error reason enrichment preserves non-enumerable diagnostics", "[ai-schema]") {
  Network reason;
  reason.message = "Connection closed";
  reason.body = "close frame detail";
  reason.http = HttpContext{"https://provider.test/responses", 101, {{"upgrade", "websocket"}}};
  reason.cause = Defect{"Error", "socket disconnected", std::nullopt};
  reason.transport = TransportType::websocket;
  reason.operation = TransportOperation::read;
  reason.phase = NetworkPhase::close;
  Network enriched = reason;
  enriched.delivery = Delivery::ambiguous;
  enriched.recovery = Recovery::retry_full;
  const AIError error{enriched, std::nullopt};
  REQUIRE(error.message() == reason.message);
  REQUIRE(enriched.cause == reason.cause);
  REQUIRE(enriched.body == reason.body);
  REQUIRE(enriched.http == reason.http);
  REQUIRE(enriched.phase == NetworkPhase::close);
  REQUIRE(enriched.delivery == Delivery::ambiguous);
  REQUIRE(enriched.recovery == Recovery::retry_full);
}

TEST_CASE("AI errors support reason-specific handlers", "[ai-schema]") {
  RateLimit rateLimit;
  rateLimit.message = "Slow down";
  rateLimit.retryAfterMs = 2000;
  InvalidRequest invalid;
  invalid.message = "Invalid request";
  invalid.parameter = "model";
  ContextOverflow overflow;
  overflow.message = "Too long";
  Timeout timeout;
  timeout.message = "Timed out";
  timeout.scope = TimeoutScope::headers;

  const std::vector<AIErrorReason> reasons = {rateLimit, invalid, overflow, timeout};
  std::vector<Json> handled;
  for (const auto &reason : reasons) {
    handled.push_back(std::visit(
        [](const auto &item) -> Json {
          using T = std::decay_t<decltype(item)>;
          if constexpr (std::is_same_v<T, RateLimit>) return item.retryAfterMs.value_or(0);
          else if constexpr (std::is_same_v<T, InvalidRequest>) return item.parameter.value_or("");
          else if constexpr (std::is_same_v<T, ContextOverflow>) return item.message;
          else if constexpr (std::is_same_v<T, Timeout>) {
            return item.scope ? std::string(toString(*item.scope)) : std::string();
          } else return item.message;
        },
        reason));
  }
  REQUIRE(handled == std::vector<Json>{2000, "model", "Too long", "headers"});
}

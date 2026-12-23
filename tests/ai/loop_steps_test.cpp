#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/loop.hpp"
#include "ai/route/request.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/messages.hpp"
#include "ai/tool_runtime.hpp"

namespace {

namespace ais = lazycode::ai::schema;
namespace loop = lazycode::ai::loop;
namespace tools = lazycode::ai::tool_runtime;
using lazycode::schema::Json;

std::optional<ais::TextResponse> responseOf(std::vector<ais::StreamEvent> events) {
  auto state = ais::ResponseFold::empty();
  for (const auto &event : events) ais::ResponseFold::reduce(state, event);
  return ais::ResponseFold::complete(state);
}

ais::TextResponse step(const std::vector<ais::StreamEvent> &events) {
  std::vector<ais::StreamEvent> all = events;
  all.push_back(ais::Finish{{ais::FinishReason::tool_calls, std::nullopt, std::nullopt}, std::nullopt, std::nullopt});
  return *responseOf(std::move(all));
}

ais::TextResponse cutOff(const std::vector<ais::StreamEvent> &events) {
  std::vector<ais::StreamEvent> all = events;
  all.push_back(ais::Finish{{ais::FinishReason::length, std::nullopt, std::nullopt}, std::nullopt, std::nullopt});
  return *responseOf(std::move(all));
}

const ais::StreamEvent readEvent =
    ais::ToolCall{"call-1", "read_file", std::nullopt, Json{{"path", "a.txt"}}, std::nullopt, std::nullopt};
const ais::StreamEvent hostedEvent =
    ais::ToolCall{"call-2", "web_search", std::nullopt, Json::object(), true, std::nullopt};
const ais::ToolInputError invalidEvent{"call-4", "read_file", std::nullopt, "{\"path\": \"a"};

tools::PendingCall pendingOf(const ais::ToolCall &call) {
  tools::PendingCall out;
  out.call = ais::ToolCallPart{call.id, call.name, call.nameSpace, call.input, call.providerExecuted,
                              std::nullopt, call.native};
  return out;
}

}  // namespace

TEST_CASE("returns client calls and skips provider-executed ones", "[loop-steps]") {
  const auto calls = loop::pendingCalls(step({readEvent, hostedEvent}), {});
  REQUIRE(calls.size() == 1);
  REQUIRE(calls[0].call.id == "call-1");
}

TEST_CASE("answers input that is not valid JSON with an error and an empty replayed call", "[loop-steps]") {
  const auto calls = loop::pendingCalls(step({ais::StreamEvent(invalidEvent)}), {invalidEvent});
  REQUIRE(calls.size() == 1);
  REQUIRE(calls[0].call.id == "call-4");
  REQUIRE(calls[0].call.name == "read_file");
  REQUIRE(calls[0].call.input == Json::object());
  REQUIRE(calls[0].error ==
          std::optional<std::string>(
              "Invalid tool arguments: the input is not valid JSON. Received: {\"path\": \"a"));
}

TEST_CASE("returns nothing when the step hit the output token limit", "[loop-steps]") {
  REQUIRE(loop::pendingCalls(cutOff({readEvent, ais::StreamEvent(invalidEvent)}), {invalidEvent}).empty());
}

TEST_CASE("appends the assistant message and one tool message per call", "[loop-steps]") {
  lazycode::ai::route::Request request;
  request.messages = {ais::user("Read the file.")};
  const auto response = step({readEvent});
  std::vector<tools::PendingCall> calls{pendingOf(std::get<ais::ToolCall>(readEvent))};
  std::vector<tools::DispatchResult> results;
  results.push_back({ais::ToolResultText{Json("hello")}, {}});
  const auto next = loop::nextRequest(request, response, calls, results);

  REQUIRE(next.messages.size() == 3);
  REQUIRE(ais::role(next.messages[0]) == "user");
  REQUIRE(ais::role(next.messages[1]) == "assistant");
  REQUIRE(ais::role(next.messages[2]) == "tool");
  REQUIRE(std::get<ais::AssistantMessage>(next.messages[1]) == response.message);
  REQUIRE(next.messages[2] ==
          ais::tool({ais::ToolResultPart{"call-1", "read_file", std::nullopt, ais::ToolResultText{Json("hello")},
                                         false, std::nullopt, std::nullopt, std::nullopt}}));
}

TEST_CASE("resets a forced toolChoice and adds the replayed call for invalidEvent input", "[loop-steps]") {
  lazycode::ai::route::Request request;
  request.messages = {ais::user("Read the file.")};
  request.toolChoice = ais::ToolChoice{"required"};
  const auto response = step({ais::StreamEvent(invalidEvent)});
  const auto calls = loop::pendingCalls(response, {invalidEvent});
  std::vector<tools::DispatchResult> results;
  results.push_back({ais::ToolResultError{Json("bad")}, {}});
  const auto next = loop::nextRequest(request, response, calls, results);

  REQUIRE(next.toolChoice.has_value());
  REQUIRE(next.toolChoice->type == "auto");
  REQUIRE(std::get<ais::AssistantMessage>(next.messages[1]).content ==
          std::vector<ais::AssistantPart>{ais::AssistantPart(calls[0].call)});
}

TEST_CASE("sums counts and keeps the latest context size", "[loop-steps]") {
  const auto total = loop::addUsage(ais::Usage{.contextTokens = 12, .inputTokens = 10, .outputTokens = 2},
                                   ais::Usage{.contextTokens = 34, .inputTokens = 20});
  REQUIRE(total == std::optional<ais::Usage>(ais::Usage{.contextTokens = 34, .inputTokens = 30, .outputTokens = 2}));
}

TEST_CASE("sums media meters, web searches and experimental units key by key", "[loop-steps]") {
  const auto total = loop::addUsage(
      ais::Usage{
          .webSearches = 1,
          .image = ais::Usage::ImageUse{ais::ImageMeter{258, std::nullopt, std::nullopt}, std::nullopt},
          .audio = ais::Usage::AudioUse{std::nullopt, ais::AudioMeter{std::nullopt, 2}},
          .experimental = ais::Usage::Experimental{20, std::nullopt},
      },
      ais::Usage{
          .webSearches = 2,
          .image = ais::Usage::ImageUse{ais::ImageMeter{10, 1, std::nullopt}, ais::ImageMeter{std::nullopt, 2, std::nullopt}},
          .video = ais::Usage::VideoUse{std::nullopt, ais::VideoMeter{std::nullopt, 4}},
          .experimental = ais::Usage::Experimental{5, 3},
      });
  const ais::Usage expected{
      .webSearches = 3,
      .image = ais::Usage::ImageUse{ais::ImageMeter{268, 1, std::nullopt}, ais::ImageMeter{std::nullopt, 2, std::nullopt}},
      .audio = ais::Usage::AudioUse{std::nullopt, ais::AudioMeter{std::nullopt, 2}},
      .video = ais::Usage::VideoUse{std::nullopt, ais::VideoMeter{std::nullopt, 4}},
      .experimental = ais::Usage::Experimental{25, 3},
  };
  REQUIRE(total == std::optional<ais::Usage>(expected));
}

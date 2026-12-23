#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/schema/events.hpp"
#include "ai/schema/finish.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "schema/codec.hpp"

namespace {

namespace ais = lazycode::ai::schema;
using ais::AssistantPart;
using ais::StreamEvent;

struct Folded {
  ais::TextResponse response;
  std::vector<StreamEvent> events;
  std::string text;
  std::string reasoning;
  std::vector<ais::ToolCall> toolCalls;
};

// test/lib/response.ts responseOf: the response folded from collected events,
// with the events and the folded message's text, reasoning and calls.
std::optional<Folded> responseOf(std::vector<StreamEvent> events) {
  auto state = ais::ResponseFold::empty();
  for (const auto &event : events) ais::ResponseFold::reduce(state, event);
  auto response = ais::ResponseFold::complete(state);
  if (!response) return std::nullopt;
  Folded out;
  out.response = std::move(*response);
  out.events = std::move(events);
  out.text = ais::text(ais::Message(out.response.message));
  out.reasoning = ais::reasoning(out.response.message);
  for (const auto &event : out.events) {
    if (const auto *call = std::get_if<ais::ToolCall>(&event)) out.toolCalls.push_back(*call);
  }
  return out;
}

ais::Finish finish(ais::FinishReason reason, std::optional<ais::Usage> usage = std::nullopt,
                   std::optional<std::string> raw = std::nullopt) {
  return ais::Finish{ais::FinishDetails{reason, std::nullopt, std::move(raw)}, std::move(usage), std::nullopt};
}

}  // namespace

TEST_CASE("assembles interleaved reasoning and text with end metadata", "[response]") {
  const ais::NativeMetadata signature = lazycode::schema::Json{{"anthropic", lazycode::schema::Json{{"signature", "sig"}}}};
  const std::vector<StreamEvent> events{
      ais::ReasoningStart{"r1", std::nullopt},
      ais::ReasoningDelta{"r1", "I should ", std::nullopt},
      ais::TextStart{"t1", std::nullopt},
      ais::ReasoningDelta{"r1", "compare...", std::nullopt},
      ais::ReasoningEnd{"r1", std::nullopt, std::optional<ais::NativeMetadata>(signature)},
      ais::TextDelta{"t1", "Answer", std::nullopt},
      ais::TextEnd{"t1", std::nullopt, std::nullopt},
      finish(ais::FinishReason::stop, ais::Usage{.outputTokens = 5}),
  };
  const auto response = responseOf(events);
  REQUIRE(response.has_value());
  REQUIRE(response->response.finish == ais::FinishDetails{ais::FinishReason::stop, std::nullopt, std::nullopt});
  REQUIRE(response->response.usage.has_value());
  REQUIRE(response->response.usage->outputTokens == 5);
  REQUIRE(response->events.size() == events.size());
  for (std::size_t index = 0; index < events.size(); ++index) {
    REQUIRE(ais::tag(response->events[index]) == ais::tag(events[index]));
  }
  REQUIRE(response->response.message.content ==
          std::vector<AssistantPart>{
              ais::ReasoningPart{"I should compare...", std::nullopt, std::nullopt,
                                  std::optional<ais::NativeMetadata>(signature)},
              ais::TextPart{"Answer", std::nullopt, std::nullopt},
          });
}

TEST_CASE("preserves partial content without completing a failed stream", "[response]") {
  auto state = ais::ResponseFold::empty();
  ais::ResponseFold::reduce(state, ais::TextStart{"t1", std::nullopt});
  ais::ResponseFold::reduce(state, ais::TextDelta{"t1", "partial", std::nullopt});

  REQUIRE(!ais::ResponseFold::complete(state).has_value());
  REQUIRE(state.message().content ==
          std::vector<AssistantPart>{ais::TextPart{"partial", std::nullopt, std::nullopt}});
}

TEST_CASE("does not complete ended content without a terminal finish", "[response]") {
  auto state = ais::ResponseFold::empty();
  ais::ResponseFold::reduce(state, ais::TextStart{"t1", std::nullopt});
  ais::ResponseFold::reduce(state, ais::TextDelta{"t1", "partial", std::nullopt});
  ais::ResponseFold::reduce(state, ais::TextEnd{"t1", std::nullopt, std::nullopt});

  REQUIRE(!ais::ResponseFold::complete(state).has_value());
  REQUIRE(state.message().content ==
          std::vector<AssistantPart>{ais::TextPart{"partial", std::nullopt, std::nullopt}});
}

TEST_CASE("assembles a long text stream", "[response]") {
  std::vector<StreamEvent> events{ais::TextStart{"t1", std::nullopt}};
  std::string expected;
  for (int index = 0; index < 50000; ++index) {
    const std::string digit = std::to_string(index % 10);
    expected += digit;
    events.push_back(ais::TextDelta{"t1", digit, std::nullopt});
  }
  events.push_back(finish(ais::FinishReason::stop));
  const auto response = responseOf(std::move(events));

  REQUIRE(response.has_value());
  REQUIRE(response->events.size() == 50002);
  REQUIRE(response->text == expected);
}

TEST_CASE("completes a step without reading the partial input of its tool-input deltas", "[response]") {
  // The upstream delta's `input` is a lazy getter and the test counts reads.
  // The port's ToolInputDelta carries the decoded input as data, so the
  // equivalent check is that folding a delta adds no content and leaves the
  // delta event as it was; see DIVERGENCES.md.
  const ais::ToolInputDelta delta{"call-1", "write", std::nullopt, R"({"path":)", std::nullopt};
  const auto response = responseOf({
      ais::ToolInputStart{"call-1", "write", std::nullopt, std::nullopt, std::nullopt},
      delta,
      ais::ToolCall{"call-1", "write", std::nullopt, lazycode::schema::Json{{"path", "a.txt"}}, std::nullopt,
                    std::nullopt},
      finish(ais::FinishReason::tool_calls),
  });

  REQUIRE(response.has_value());
  REQUIRE(std::holds_alternative<ais::ToolInputDelta>(response->events[1]));
  REQUIRE(std::get<ais::ToolInputDelta>(response->events[1]) == delta);
  REQUIRE(response->response.message.content.size() == 1);
  REQUIRE(std::get<ais::ToolCallPart>(response->response.message.content[0]).id == "call-1");
}

TEST_CASE("keeps completed responses independent of later folding", "[response]") {
  auto state = ais::ResponseFold::empty();
  ais::ResponseFold::reduce(state, ais::TextStart{"t1", std::nullopt});
  ais::ResponseFold::reduce(state, ais::TextDelta{"t1", "a", std::nullopt});
  ais::ResponseFold::reduce(state, finish(ais::FinishReason::stop));
  const auto response = ais::ResponseFold::complete(state);
  const auto partial = ais::ResponseFold::partial(state);
  ais::ResponseFold::reduce(state, ais::TextDelta{"t1", "b", std::nullopt});

  REQUIRE(response.has_value());
  REQUIRE(response->message.content ==
          std::vector<AssistantPart>{ais::TextPart{"a", std::nullopt, std::nullopt}});
  REQUIRE(partial == std::optional<ais::PartialResponse>(ais::PartialResponse{"a"}));

  auto first = ais::ResponseFold::empty();
  const auto second = ais::ResponseFold::empty();
  ais::ResponseFold::reduce(first, ais::TextDelta{"t1", "x", std::nullopt});
  REQUIRE(second.parts.empty());
}

TEST_CASE("uses terminal usage when present and keeps prior usage when finish omits it", "[response]") {
  const auto withFinishUsage = responseOf({
      ais::StepFinish{ais::FinishDetails{ais::FinishReason::stop, std::nullopt, std::nullopt}, 0,
                      ais::Usage{.inputTokens = 3}, std::nullopt},
      finish(ais::FinishReason::stop, ais::Usage{.outputTokens = 2}),
  });
  const auto withoutFinishUsage = responseOf({
      ais::StepFinish{ais::FinishDetails{ais::FinishReason::stop, std::nullopt, std::nullopt}, 0,
                      ais::Usage{.inputTokens = 3}, std::nullopt},
      finish(ais::FinishReason::stop),
  });

  REQUIRE(withFinishUsage.has_value());
  REQUIRE(withFinishUsage->response.usage.has_value());
  REQUIRE(withFinishUsage->response.usage->outputTokens == 2);
  REQUIRE(withoutFinishUsage.has_value());
  REQUIRE(withoutFinishUsage->response.usage.has_value());
  REQUIRE(withoutFinishUsage->response.usage->inputTokens == 3);
}

TEST_CASE("preserves the raw finish reason", "[response]") {
  const auto response = responseOf({finish(ais::FinishReason::unknown, std::nullopt, "provider_limit")});

  REQUIRE(response.has_value());
  REQUIRE(response->response.finish ==
          ais::FinishDetails{ais::FinishReason::unknown, std::nullopt, std::string("provider_limit")});
}

TEST_CASE("assembles tool-call content only after the completed tool call event", "[response]") {
  auto pending = ais::ResponseFold::empty();
  ais::ResponseFold::reduce(pending, ais::ToolInputStart{"call_1", "lookup", std::nullopt, std::nullopt, std::nullopt});
  ais::ResponseFold::reduce(pending, ais::ToolInputDelta{"call_1", "lookup", std::nullopt, R"({"query")", std::nullopt});

  REQUIRE(pending.message().content.empty());
  REQUIRE(ais::ResponseFold::partial(pending) == std::optional<ais::PartialResponse>(ais::PartialResponse{""}));

  const auto response = responseOf({
      ais::ToolInputStart{"call_1", "lookup", std::nullopt, std::nullopt, std::nullopt},
      ais::ToolInputDelta{"call_1", "lookup", std::nullopt, R"({"query")", std::nullopt},
      ais::ToolInputDelta{"call_1", "lookup", std::nullopt, R"(:"weather"})", std::nullopt},
      ais::ToolInputEnd{"call_1", "lookup", std::nullopt, std::nullopt},
      ais::ToolCall{"call_1", "lookup", std::nullopt, lazycode::schema::Json{{"query", "weather"}}, std::nullopt,
                    std::nullopt},
      finish(ais::FinishReason::tool_calls),
  });

  REQUIRE(response.has_value());
  REQUIRE(response->response.message.content ==
          std::vector<AssistantPart>{ais::ToolCallPart{
              "call_1", "lookup", std::nullopt, lazycode::schema::Json{{"query", "weather"}}, std::nullopt,
              std::nullopt, std::nullopt}});
}

TEST_CASE("authoritative text-end value replaces accumulated deltas", "[response]") {
  const auto response = responseOf({
      ais::TextStart{"t1", std::nullopt},
      ais::TextDelta{"t1", "Hel", std::nullopt},
      ais::TextEnd{"t1", std::string("Hello!"), std::nullopt},
      finish(ais::FinishReason::stop),
  });

  REQUIRE(response.has_value());
  REQUIRE(response->response.message.content ==
          std::vector<AssistantPart>{ais::TextPart{"Hello!", std::nullopt, std::nullopt}});
  REQUIRE(response->text == "Hello!");
}

TEST_CASE("text-end without value keeps joined deltas", "[response]") {
  const auto response = responseOf({
      ais::TextStart{"t1", std::nullopt},
      ais::TextDelta{"t1", "Hel", std::nullopt},
      ais::TextDelta{"t1", "lo", std::nullopt},
      ais::TextEnd{"t1", std::nullopt, std::nullopt},
      finish(ais::FinishReason::stop),
  });

  REQUIRE(response.has_value());
  REQUIRE(response->response.message.content ==
          std::vector<AssistantPart>{ais::TextPart{"Hello", std::nullopt, std::nullopt}});
  REQUIRE(response->text == "Hello");
}

TEST_CASE("authoritative reasoning-end value replaces only its own fragment", "[response]") {
  const auto response = responseOf({
      ais::ReasoningStart{"r1:0", std::nullopt},
      ais::ReasoningDelta{"r1:0", "First summ", std::nullopt},
      ais::ReasoningEnd{"r1:0", std::string("First summary."), std::nullopt},
      ais::ReasoningStart{"r1:1", std::nullopt},
      ais::ReasoningDelta{"r1:1", "Second summary.", std::nullopt},
      ais::ReasoningEnd{"r1:1", std::nullopt, std::nullopt},
      finish(ais::FinishReason::stop),
  });

  REQUIRE(response.has_value());
  REQUIRE(response->response.message.content ==
          std::vector<AssistantPart>{ais::ReasoningPart{"First summary.", std::nullopt, std::nullopt, std::nullopt},
                                     ais::ReasoningPart{"Second summary.", std::nullopt, std::nullopt, std::nullopt}});
  REQUIRE(response->reasoning == "First summary.Second summary.");
}

TEST_CASE("end value recovers a fragment that streamed no deltas", "[response]") {
  const auto response = responseOf({
      ais::TextStart{"t1", std::nullopt},
      ais::TextEnd{"t1", std::string("Hello!"), std::nullopt},
      finish(ais::FinishReason::stop),
  });

  REQUIRE(response.has_value());
  REQUIRE(response->response.message.content ==
          std::vector<AssistantPart>{ais::TextPart{"Hello!", std::nullopt, std::nullopt}});
  REQUIRE(response->text == "Hello!");
}

TEST_CASE("message helpers read the same text, reasoning and tool calls as the events", "[response]") {
  const auto response = responseOf({
      ais::ReasoningDelta{"r1", "Think", std::nullopt},
      ais::ReasoningEnd{"r1", std::string("Thought."), std::nullopt},
      ais::TextDelta{"t1", "Hel", std::nullopt},
      ais::TextEnd{"t1", std::string("Hello"), std::nullopt},
      ais::TextEnd{"t2", std::string(" there"), std::nullopt},
      ais::ToolCall{"call_1", "lookup", std::nullopt, lazycode::schema::Json{{"query", "weather"}}, std::nullopt,
                    std::nullopt},
      ais::ToolCall{"call_2", "web_search", std::nullopt, lazycode::schema::Json::object(), true, std::nullopt},
      ais::TextDelta{"t1", "!", std::nullopt},
      finish(ais::FinishReason::tool_calls),
  });
  REQUIRE(response.has_value());

  const auto& message = response->response.message;
  REQUIRE(ais::text(ais::Message(message)) == "Hello! there");
  REQUIRE(ais::text(ais::Message(message)) == response->text);
  REQUIRE(ais::reasoning(message) == response->reasoning);
  const auto calls = ais::toolCalls(message);
  REQUIRE(calls.size() == response->toolCalls.size());
  for (std::size_t index = 0; index < calls.size(); ++index) {
    REQUIRE(calls[index].id == response->toolCalls[index].id);
    REQUIRE(calls[index].name == response->toolCalls[index].name);
    REQUIRE(calls[index].input == response->toolCalls[index].input);
  }
}

TEST_CASE("Message.text reads any message role", "[response]") {
  const std::vector<ais::Message> messages{
      ais::user("Hi"),
      ais::system("Be brief"),
      ais::assistant("Hello"),
  };
  const std::vector<std::string> expected{"Hi", "Be brief", "Hello"};
  for (std::size_t index = 0; index < messages.size(); ++index) {
    REQUIRE(ais::text(messages[index]) == expected[index]);
  }
}

TEST_CASE("clears malformed tool input without appending an executable call", "[response]") {
  auto state = ais::ResponseFold::empty();
  ais::ResponseFold::reduce(state, ais::ToolInputStart{"call_1", "lookup", std::nullopt, std::nullopt, std::nullopt});
  ais::ResponseFold::reduce(state, ais::ToolInputDelta{"call_1", "lookup", std::nullopt, R"({"query":"partial)", std::nullopt});
  ais::ResponseFold::reduce(state,
                            ais::ToolInputError{"call_1", "lookup", std::nullopt, R"({"query":"partial)"});

  REQUIRE(state.invalid.size() == 1);
  REQUIRE(state.message().content.empty());
}

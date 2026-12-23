#include <catch2/catch_test_macros.hpp>

#include <string>
#include <variant>
#include <vector>

#include "ai/protocols/utils/lifecycle.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/finish.hpp"

namespace {

namespace lifecycle = lazycode::ai::protocols::utils::lifecycle;
namespace schema = lazycode::ai::schema;

using Events = std::vector<schema::StreamEvent>;

}  // namespace

TEST_CASE("starts once and emits each text block start once", "[lifecycle]") {
  lifecycle::State state = lifecycle::initial();
  Events events;
  state = lifecycle::textStart(state, events, "text-0");
  REQUIRE(state.started);
  REQUIRE(state.text.count("text-0") == 1);
  REQUIRE(events.size() == 1);
  REQUIRE(std::holds_alternative<schema::TextStart>(events[0]));

  const auto again = lifecycle::textStart(state, events, "text-0");
  REQUIRE(again == state);
  REQUIRE(events.size() == 1);
}

TEST_CASE("a delta opens its block first", "[lifecycle]") {
  lifecycle::State state = lifecycle::initial();
  Events events;
  state = lifecycle::reasoningDelta(state, events, "reasoning-0", "think");
  REQUIRE(events.size() == 2);
  REQUIRE(std::holds_alternative<schema::ReasoningStart>(events[0]));
  REQUIRE(std::holds_alternative<schema::ReasoningDelta>(events[1]));

  state = lifecycle::textDelta(state, events, "text-0", "hi");
  REQUIRE(events.size() == 4);
  REQUIRE(std::holds_alternative<schema::TextStart>(events[2]));
  REQUIRE(std::holds_alternative<schema::TextDelta>(events[3]));
}

TEST_CASE("ends only close open blocks and carry the authoritative text", "[lifecycle]") {
  lifecycle::State state = lifecycle::initial();
  Events events;
  const auto untouched = lifecycle::textEnd(state, events, "text-0");
  REQUIRE(untouched == state);
  REQUIRE(events.empty());

  state = lifecycle::textStart(state, events, "text-0");
  events.clear();
  state = lifecycle::textEnd(state, events, "text-0", std::nullopt, std::string("complete"));
  REQUIRE(events.size() == 1);
  const auto &end = std::get<schema::TextEnd>(events[0]);
  REQUIRE(end.id == "text-0");
  REQUIRE(end.text == std::optional<std::string>("complete"));
  REQUIRE(state.text.empty());
}

TEST_CASE("finish closes open blocks in reasoning-then-text order and resets", "[lifecycle]") {
  lifecycle::State state = lifecycle::initial();
  Events events;
  state = lifecycle::textStart(state, events, "text-0");
  state = lifecycle::reasoningStart(state, events, "reasoning-0");
  events.clear();

  schema::Finish input;
  input.reason = schema::FinishReason::stop;
  state = lifecycle::finish(state, events, input);

  REQUIRE(events.size() == 3);
  REQUIRE(std::holds_alternative<schema::ReasoningEnd>(events[0]));
  REQUIRE(std::holds_alternative<schema::TextEnd>(events[1]));
  REQUIRE(std::holds_alternative<schema::Finish>(events[2]));
  REQUIRE(!state.started);
  REQUIRE(state.text.empty());
  REQUIRE(state.reasoning.empty());
}

TEST_CASE("a structured refusal turns a stop into a content filter", "[lifecycle]") {
  lifecycle::State state = lifecycle::refused(lifecycle::initial());
  REQUIRE(state.refused);

  Events events;
  schema::Finish input;
  input.reason = schema::FinishReason::stop;
  state = lifecycle::finish(state, events, input);

  const auto &finish = std::get<schema::Finish>(events.back());
  REQUIRE(finish.reason == schema::FinishReason::content_filter);
  REQUIRE(finish.raw == std::optional<std::string>("refusal"));
  REQUIRE(!state.refused);
}

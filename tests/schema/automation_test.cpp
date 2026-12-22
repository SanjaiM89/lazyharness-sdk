#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "schema/automation.hpp"

using namespace lazycode::schema;

TEST_CASE("subagent targets accept an optional model and leave the old shape unchanged", "[automation]") {
  const std::string helper = "helper";
  const auto decodeTarget = [](const Json &value) { return decode<automation::Target>(value); };

  const auto low = decodeTarget({{"subagent", helper}, {"model", "provider/model#low"}});
  REQUIRE(low.hasValue());
  REQUIRE(std::get<automation::SubagentTarget>(low.value()).model == "provider/model#low");

  const auto nested = decodeTarget({{"subagent", helper}, {"model", "openrouter/openai/gpt-5#high"}});
  REQUIRE(nested.hasValue());
  REQUIRE(std::get<automation::SubagentTarget>(nested.value()).model == "openrouter/openai/gpt-5#high");

  const auto bare = decodeTarget({{"subagent", helper}});
  REQUIRE(bare.hasValue());
  REQUIRE(std::get<automation::SubagentTarget>(bare.value()).model == std::nullopt);

  REQUIRE(encode(automation::Target{automation::SubagentTarget{.subagent = helper}}) ==
          Json{{"subagent", helper}});

  for (const char *model : {"", "model", "provider/", "/model", "provider/model#", "provider/model#x#y", "pro#vider/model"}) {
    REQUIRE_FALSE(decodeTarget({{"subagent", helper}, {"model", model}}).hasValue());
  }
  REQUIRE_FALSE(decodeTarget({{"session", "ses_other"}, {"model", "provider/model"}}).hasValue());
}

TEST_CASE("event triggers round-trip producer arguments and omit absent ones", "[automation]") {
  const automation::Event event{.server = "ci", .event = "build.changed"};
  REQUIRE(encode(automation::Trigger{event}) == Json{{"type", "event"}, {"server", "ci"}, {"event", "build.changed"}});

  const Json filtered = {{"type", "event"}, {"server", "ci"}, {"event", "build.changed"}, {"args", {{"build", 7}}}};
  const auto decoded = decode<automation::Trigger>(filtered);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == filtered);
}

TEST_CASE("code results independently keep JSON state, stop, or hand off one prompt", "[automation]") {
  const std::vector<Json> values = {
      nullptr,
      Json::object(),
      {{"state", nullptr}},
      {{"done", true}},
      {{"send", {{"prompt", "ready"}}}},
      {{"state", {{"nested", {1, "two"}}}},
       {"done", false},
       {"send", {{"prompt", "triage"}, {"to", {{"subagent", "reviewer"}, {"model", "provider/model#low"}}}}}},
  };
  for (const Json &value : values) {
    const auto decoded = automation::decodeCodeResult(value);
    REQUIRE(decoded.hasValue());
    if (value.is_null()) {
      REQUIRE_FALSE(decoded.value().has_value());
      continue;
    }
    REQUIRE(decoded.value().has_value());
    const automation::CodeResult &result = *decoded.value();
    Json rebuilt = Json::object();
    if (result.state) rebuilt["state"] = *result.state;
    if (result.done) rebuilt["done"] = *result.done;
    if (result.send) {
      Json send = {{"prompt", result.send->prompt}};
      if (result.send->to) {
        Json target = {{"subagent", result.send->to->subagent}};
        if (result.send->to->model) target["model"] = *result.send->to->model;
        send["to"] = target;
      }
      rebuilt["send"] = send;
    }
    REQUIRE(rebuilt == value);
  }
}

TEST_CASE("code results reject unsupported destinations and malformed sends instead of stripping keys", "[automation]") {
  const std::vector<Json> sends = {
      nullptr,
      Json::array(),
      {{{"prompt", "one"}}, {{"prompt", "two"}}},
      Json::object(),
      {{"prompt", ""}},
      {{"prompt", " \n "}},
      {{"prompt", "x"}, {"session", "ses_other"}},
      {{"prompt", "x"}, {"to", Json::object()}},
      {{"prompt", "x"}, {"to", {{"session", "ses_other"}}}},
      {{"prompt", "x"}, {"to", {{"subagent", "helper"}, {"session", "ses_other"}}}},
      {{"prompt", "x"}, {"to", {{"subagent", "helper"}, {"model", ""}}}},
      {{"prompt", "x"}, {"to", {{"subagent", ""}}}},
      {{"prompt", "x"}, {"to", {{"newSession", true}}}},
  };
  for (const Json &send : sends) {
    REQUIRE_FALSE(automation::decodeCodeResult({{"state", 1}, {"done", true}, {"send", send}}).hasValue());
  }
  REQUIRE_FALSE(automation::decodeCodeResult({{"done", "yes"}, {"send", {{"prompt", "x"}}}}).hasValue());
}

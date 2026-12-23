#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "ai/protocols/utils/tool_stream.hpp"
#include "ai/schema/events.hpp"
#include "schema/codec.hpp"

namespace {

namespace tool_stream = lazycode::ai::protocols::utils::tool_stream;
namespace ais = lazycode::ai::schema;
using lazycode::schema::Json;

const std::string ADAPTER = "test-route";

Json encoded(const ais::StreamEvent &event) {
  return lazycode::schema::Codec<ais::StreamEvent>::encode(event);
}

std::vector<Json> encoded(const std::vector<ais::StreamEvent> &events) {
  std::vector<Json> out;
  for (const auto &event : events) out.push_back(encoded(event));
  return out;
}

tool_stream::PendingTool pending(std::string id, std::string name, std::string input,
                                std::optional<bool> providerExecuted = std::nullopt) {
  tool_stream::PendingTool tool;
  tool.id = std::move(id);
  tool.name = std::move(name);
  tool.input = std::move(input);
  tool.providerExecuted = providerExecuted;
  return tool;
}

}  // namespace

TEST_CASE("starts from OpenAI-style deltas and finalizes parsed input", "[tool-stream]") {
  tool_stream::Delta firstDelta;
  firstDelta.id = "call_1";
  firstDelta.name = "lookup";
  firstDelta.text = "{\"query\"";
  auto first = tool_stream::appendOrStart<int>(ADAPTER, tool_stream::empty<int>(), 0, firstDelta, "missing tool");
  REQUIRE(first);

  tool_stream::Delta secondDelta;
  secondDelta.text = ":\"weather\"}";
  auto second =
      tool_stream::appendOrStart<int>(ADAPTER, first.value().tools, 0, secondDelta, "missing tool");
  REQUIRE(second);

  auto finished = tool_stream::finish(ADAPTER, second.value().tools, 0);
  REQUIRE(finished);

  REQUIRE(encoded(first.value().events) ==
          std::vector<Json>{
              Json{{"type", "tool-input-start"}, {"id", "call_1"}, {"name", "lookup"}},
              Json{{"type", "tool-input-delta"},
                   {"id", "call_1"},
                   {"name", "lookup"},
                   {"text", "{\"query\""},
                   {"input", Json::object()}},
          });
  REQUIRE(encoded(second.value().events) ==
          std::vector<Json>{Json{{"type", "tool-input-delta"},
                                 {"id", "call_1"},
                                 {"name", "lookup"},
                                 {"text", ":\"weather\"}"},
                                 {"input", Json{{"query", "weather"}}}}});
  REQUIRE(finished.value().tools.empty());
  REQUIRE(encoded(finished.value().events) ==
          std::vector<Json>{
              Json{{"type", "tool-input-end"}, {"id", "call_1"}, {"name", "lookup"}},
              Json{{"type", "tool-call"}, {"id", "call_1"}, {"name", "lookup"}, {"input", Json{{"query", "weather"}}}},
          });
}

TEST_CASE("exposes cumulative partial string values", "[tool-stream]") {
  tool_stream::Delta delta;
  delta.id = "call_1";
  delta.name = "lookup";
  delta.text = "{\"query\":\"wea";
  auto result = tool_stream::appendOrStart<int>(ADAPTER, tool_stream::empty<int>(), 0, delta, "missing tool");
  REQUIRE(result);
  REQUIRE(encoded(result.value().events.back()) ==
          Json{{"type", "tool-input-delta"},
               {"id", "call_1"},
               {"name", "lookup"},
               {"text", "{\"query\":\"wea"},
               {"input", Json{{"query", "wea"}}}});
}

TEST_CASE("defaults partial input to an empty object when the accumulated value cannot be parsed",
          "[tool-stream]") {
  tool_stream::Delta delta;
  delta.id = "call_1";
  delta.name = "lookup";
  delta.text = "x";
  auto result = tool_stream::appendOrStart<int>(ADAPTER, tool_stream::empty<int>(), 0, delta, "missing tool");
  REQUIRE(result);
  REQUIRE(encoded(result.value().events) ==
          std::vector<Json>{
              Json{{"type", "tool-input-start"}, {"id", "call_1"}, {"name", "lookup"}},
              Json{{"type", "tool-input-delta"},
                   {"id", "call_1"},
                   {"name", "lookup"},
                   {"text", "x"},
                   {"input", Json::object()}},
          });
}

TEST_CASE("keeps accumulated identity when later deltas contain empty strings", "[tool-stream]") {
  tool_stream::Delta firstDelta;
  firstDelta.id = "call_1";
  firstDelta.name = "lookup";
  firstDelta.text = "{\"query\"";
  auto first = tool_stream::appendOrStart<int>(ADAPTER, tool_stream::empty<int>(), 0, firstDelta, "missing tool");
  REQUIRE(first);

  tool_stream::Delta secondDelta;
  secondDelta.id = "";
  secondDelta.name = "";
  secondDelta.text = ":\"weather\"}";
  auto second =
      tool_stream::appendOrStart<int>(ADAPTER, first.value().tools, 0, secondDelta, "missing tool");
  REQUIRE(second);

  auto finished = tool_stream::finish(ADAPTER, second.value().tools, 0);
  REQUIRE(finished);
  REQUIRE(encoded(finished.value().events) ==
          std::vector<Json>{
              Json{{"type", "tool-input-end"}, {"id", "call_1"}, {"name", "lookup"}},
              Json{{"type", "tool-call"}, {"id", "call_1"}, {"name", "lookup"}, {"input", Json{{"query", "weather"}}}},
          });
}

TEST_CASE("fails appendExisting when the provider skipped the tool start", "[tool-stream]") {
  auto error = tool_stream::appendExisting<int>(ADAPTER, tool_stream::empty<int>(), 0, "{}", "missing tool");
  REQUIRE(!error.hasValue());
  REQUIRE(error.error().message() == "missing tool");
}

TEST_CASE("uses final input override without losing accumulated deltas", "[tool-stream]") {
  auto tools = tool_stream::start<std::string>(tool_stream::empty<std::string>(), "item_1",
                                              pending("call_1", "lookup", "{\"query\":\"partial\"}"));
  auto finished = tool_stream::finish(ADAPTER, tools, std::string("item_1"), std::string("{\"query\":\"final\"}"));
  REQUIRE(finished);
  REQUIRE(finished.value().tools.empty());
  REQUIRE(encoded(finished.value().events) ==
          std::vector<Json>{
              Json{{"type", "tool-input-end"}, {"id", "call_1"}, {"name", "lookup"}},
              Json{{"type", "tool-call"}, {"id", "call_1"}, {"name", "lookup"}, {"input", Json{{"query", "final"}}}},
          });
}

TEST_CASE("rejects incomplete final local input", "[tool-stream]") {
  auto tools = tool_stream::start<std::string>(tool_stream::empty<std::string>(), "item_1",
                                              pending("call_1", "lookup", "{\"query\":\"partial"));
  auto finished = tool_stream::finish(ADAPTER, tools, std::string("item_1"));
  REQUIRE(finished);
  REQUIRE(finished.value().tools.empty());
  REQUIRE(encoded(finished.value().events) ==
          std::vector<Json>{
              Json{{"type", "tool-input-end"}, {"id", "call_1"}, {"name", "lookup"}},
              Json{{"type", "tool-input-error"},
                   {"id", "call_1"},
                   {"name", "lookup"},
                   {"raw", "{\"query\":\"partial"}},
          });
}

TEST_CASE("rejects malformed string escapes in final local input", "[tool-stream]") {
  const std::string input = "{\"path\":\"A\\H\",\"text\":\"first\tsecond\"}";
  auto tools = tool_stream::start<std::string>(tool_stream::empty<std::string>(), "item_1",
                                              pending("call_1", "lookup", input));
  auto finished = tool_stream::finish(ADAPTER, tools, std::string("item_1"));
  REQUIRE(finished);
  REQUIRE(encoded(finished.value().events) ==
          std::vector<Json>{
              Json{{"type", "tool-input-end"}, {"id", "call_1"}, {"name", "lookup"}},
              Json{{"type", "tool-input-error"}, {"id", "call_1"}, {"name", "lookup"}, {"raw", input}},
          });
}

TEST_CASE("rejects invalid final local input instead of defaulting to an empty object", "[tool-stream]") {
  auto tools = tool_stream::start<std::string>(tool_stream::empty<std::string>(), "item_1",
                                              pending("call_1", "lookup", "invalid"));
  auto finished = tool_stream::finish(ADAPTER, tools, std::string("item_1"));
  REQUIRE(finished);
  REQUIRE(encoded(finished.value().events) ==
          std::vector<Json>{
              Json{{"type", "tool-input-end"}, {"id", "call_1"}, {"name", "lookup"}},
              Json{{"type", "tool-input-error"}, {"id", "call_1"}, {"name", "lookup"}, {"raw", "invalid"}},
          });
}

TEST_CASE("rejects incomplete input without dropping valid parallel tool calls", "[tool-stream]") {
  auto valid = tool_stream::start<int>(tool_stream::empty<int>(), 0,
                                       pending("call_valid", "lookup", "{\"query\":\"weather\"}"));
  auto tools = tool_stream::start<int>(valid, 1, pending("call_invalid", "lookup", "{\"query\":\"partial"));
  auto finished = tool_stream::finishAll(ADAPTER, tools);
  REQUIRE(finished);
  REQUIRE(finished.value().tools.empty());
  REQUIRE(encoded(finished.value().events) ==
          std::vector<Json>{
              Json{{"type", "tool-input-end"}, {"id", "call_valid"}, {"name", "lookup"}},
              Json{{"type", "tool-call"},
                   {"id", "call_valid"},
                   {"name", "lookup"},
                   {"input", Json{{"query", "weather"}}}},
              Json{{"type", "tool-input-end"}, {"id", "call_invalid"}, {"name", "lookup"}},
              Json{{"type", "tool-input-error"},
                   {"id", "call_invalid"},
                   {"name", "lookup"},
                   {"raw", "{\"query\":\"partial"}},
          });
}

TEST_CASE("keeps malformed provider-executed input terminal", "[tool-stream]") {
  auto tools = tool_stream::start<std::string>(
      tool_stream::empty<std::string>(), "item_1",
      pending("call_1", "web_search", "{\"query\":\"partial", true));
  auto result = tool_stream::finish(ADAPTER, tools, std::string("item_1"));
  REQUIRE(!result.hasValue());
}

TEST_CASE("preserves providerExecuted and clears all tools", "[tool-stream]") {
  auto first = tool_stream::start<int>(tool_stream::empty<int>(), 0, pending("call_1", "lookup", "{}"));
  auto tools = tool_stream::start<int>(first, 1, pending("call_2", "web_search", "{\"query\":\"docs\"}", true));
  auto finished = tool_stream::finishAll(ADAPTER, tools);
  REQUIRE(finished);
  REQUIRE(finished.value().tools.empty());
  REQUIRE(encoded(finished.value().events) ==
          std::vector<Json>{
              Json{{"type", "tool-input-end"}, {"id", "call_1"}, {"name", "lookup"}},
              Json{{"type", "tool-call"}, {"id", "call_1"}, {"name", "lookup"}, {"input", Json::object()}},
              Json{{"type", "tool-input-end"}, {"id", "call_2"}, {"name", "web_search"}},
              Json{{"type", "tool-call"},
                   {"id", "call_2"},
                   {"name", "web_search"},
                   {"input", Json{{"query", "docs"}}},
                   {"providerExecuted", true}},
          });
}

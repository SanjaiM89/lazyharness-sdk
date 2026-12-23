#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ai/api.hpp"
#include "ai/async_tools.hpp"
#include "ai/model.hpp"
#include "ai/route/request.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "request_eq.hpp"

using lazycode::test::sameRequest;

namespace {

namespace api = lazycode::ai::api;
namespace model = lazycode::ai::model;
namespace schema = lazycode::ai::schema;
namespace async_tools = lazycode::ai::async_tools;
namespace route = lazycode::ai::route;

using Json = lazycode::schema::Json;

model::Model languageModel(bool protocolAsync, std::optional<bool> modelAsync) {
  api::LanguageApi value;
  value.name = "responses";
  value.wire = std::make_shared<api::LanguageWire>();
  value.wire->protocol.asyncTools = protocolAsync;
  schema::Capabilities capabilities;
  if (modelAsync) capabilities.tools = schema::Capabilities::Tools{.async = modelAsync};
  model::Model out;
  out.kind = api::Kind::language;
  out.id = "gpt-6-luna";
  out.provider = "openai";
  out.language = model::LanguageFields{.api = value, .capabilities = capabilities};
  return out;
}

schema::ToolDefinition definition(const std::string &name, std::optional<bool> async = std::nullopt) {
  schema::ToolDefinition out;
  out.name = name;
  out.description = name;
  out.inputSchema = Json::parse(R"({"type": "object"})");
  out.async = async;
  return out;
}

schema::ToolResultPart result(const std::string &id, const std::string &name, const Json &value,
                              bool running = false) {
  schema::ToolResultPart out;
  out.id = id;
  out.name = name;
  out.result = schema::defaultToolResultValue(value);
  out.running = running;
  return out;
}

route::Request makeRequest(const model::Model &value, std::vector<schema::ToolEntry> tools,
                           std::vector<schema::Message> messages) {
  route::Request out;
  out.model = value;
  out.tools = std::move(tools);
  out.messages = std::move(messages);
  return out;
}

std::vector<schema::Message> weatherMessages() {
  schema::ToolCallPart call{.id = "call_ed2f", .name = "get_weather", .input = Json{{"city", "Paris"}}};
  const Json final_value = Json::parse(R"({"city": "Paris", "temperature_c": 22})");
  return {schema::user("Check the weather for Paris. Meanwhile, list three essentials for any city trip."),
          schema::makeAssistant(Json::array({lazycode::schema::encode(call)})),
          schema::makeTool({result("call_ed2f", "get_weather", Json("Started."), true)}),
          schema::user("Also, what should I wear?"),
          schema::assistant("Layers. The weather lookup is still running."),
          schema::makeTool({result("call_ed2f", "get_weather", final_value)})};
}

}  // namespace

TEST_CASE("folds async calls into ordinary ones on models without async tools", "[async-tools]") {
  const auto request = makeRequest(languageModel(true, false), {definition("get_weather", true)}, weatherMessages());
  const auto applied = async_tools::applyAsyncTools(request);

  REQUIRE(!std::get<schema::ToolDefinition>(applied.tools[0]).async.has_value());
  REQUIRE(applied.messages.size() == 5);
  const auto &tool = std::get<schema::ToolMessage>(applied.messages[2]);
  REQUIRE(tool.content.size() == 1);
  REQUIRE(tool.content[0].result == schema::defaultToolResultValue(Json{{"city", "Paris"}, {"temperature_c", 22}}));
  REQUIRE(!tool.content[0].running);
}

TEST_CASE("folds async tools on Anthropic Messages, even for a model that claims them", "[async-tools]") {
  schema::ToolCallPart run_call{.id = "toolu_01", .name = "run_tests", .input = Json::object()};
  schema::ToolCallPart wait_call{.id = "toolu_02", .name = "wait", .input = Json::object()};
  const std::vector<schema::Message> messages = {
      schema::user("Run the tests and tell me what failed."),
      schema::makeAssistant(Json::array({lazycode::schema::encode(run_call)})),
      schema::makeTool({result("toolu_01", "run_tests", Json("Started job 12. The tests are still running."), true)}),
      schema::makeAssistant(Json::array(
          {lazycode::schema::encode(schema::TextPart{
               .text = "The test run has started as job 12 and is still going. I'll wait for it to finish."}),
           lazycode::schema::encode(wait_call)})),
      schema::makeTool({result("toolu_02", "wait", Json("A result arrived."))}),
      schema::makeTool({result("toolu_01", "run_tests", Json("Job 12: 227 passed, 1 failed: test_login"))}),
  };
  const auto request = makeRequest(languageModel(false, true), {definition("run_tests", true)}, messages);
  const auto applied = async_tools::applyAsyncTools(request);

  REQUIRE(applied.messages.size() == 5);
  REQUIRE(std::get<schema::ToolMessage>(applied.messages[2]).content[0].result ==
          schema::defaultToolResultValue(Json("Job 12: 227 passed, 1 failed: test_login")));
  REQUIRE(std::get<schema::ToolMessage>(applied.messages[4]).content[0].result ==
          schema::defaultToolResultValue(Json("A result arrived.")));
}

TEST_CASE("joins the assistant messages a folded late result separated", "[async-tools]") {
  schema::ToolCallPart call{.id = "toolu_01", .name = "get_weather", .input = Json{{"city", "Paris"}}};
  const std::vector<schema::Message> messages = {
      schema::user("Check the weather for Paris."),
      schema::makeAssistant(Json::array({lazycode::schema::encode(call)})),
      schema::makeTool({result("toolu_01", "get_weather", Json("Started."), true)}),
      schema::assistant("Passport, charger, comfortable shoes."),
      schema::makeTool({result("toolu_01", "get_weather", Json("22°C and clear"))}),
      schema::assistant("Paris is 22°C and clear."),
  };
  const auto request = makeRequest(languageModel(false, false), {definition("get_weather", true)}, messages);
  const auto applied = async_tools::applyAsyncTools(request);

  REQUIRE(applied.messages.size() == 4);
  REQUIRE(schema::role(applied.messages[3]) == "assistant");
  const auto &assistant = std::get<schema::AssistantMessage>(applied.messages[3]);
  REQUIRE(assistant.content.size() == 2);
  REQUIRE(std::get<schema::TextPart>(assistant.content[0]).text == "Passport, charger, comfortable shoes.");
  REQUIRE(std::get<schema::TextPart>(assistant.content[1]).text == "Paris is 22°C and clear.");
}

TEST_CASE("keeps the request when the route sends async tools", "[async-tools]") {
  const auto request = makeRequest(languageModel(true, true), {definition("get_weather", true)}, weatherMessages());
  REQUIRE(async_tools::asyncToolsEnabled(request));
  REQUIRE(sameRequest(async_tools::applyAsyncTools(request), request));
}

TEST_CASE("ordinary tools in markers lose their async flag", "[async-tools]") {
  schema::SystemMessage marker;
  marker.tools = schema::ToolChanges{{definition("late", true)}, {}};
  auto request = makeRequest(languageModel(false, false), {}, {schema::user("Go."), marker});
  const auto applied = async_tools::applyAsyncTools(request);
  const auto &system = std::get<schema::SystemMessage>(applied.messages[1]);
  REQUIRE(system.tools.has_value());
  REQUIRE(!std::get<schema::ToolDefinition>(system.tools->add[0]).async.has_value());
}

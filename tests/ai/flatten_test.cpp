#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/protocols/shared.hpp"

namespace {

namespace ais = lazycode::ai::schema;
using Json = lazycode::schema::Json;
using lazycode::ai::protocols::shared::flattenRequest;

struct FakeModel {};

ais::ToolDefinition definition(std::string name) {
  ais::ToolDefinition tool;
  tool.name = std::move(name);
  return tool;
}

ais::ToolEntry namespaceEntry(std::string name, std::vector<ais::ToolEntry> tools) {
  auto toolNamespace = std::make_shared<ais::ToolNamespace>();
  toolNamespace->name = std::move(name);
  toolNamespace->tools = std::move(tools);
  return ais::ToolEntry{std::move(toolNamespace)};
}

ais::ToolCallPart call(std::string name, std::optional<std::string> nameSpace = std::nullopt) {
  ais::ToolCallPart part;
  part.id = "call_1";
  part.name = std::move(name);
  part.nameSpace = std::move(nameSpace);
  part.input = Json::object();
  return part;
}

ais::ToolResultPart result(std::string name, std::optional<std::string> nameSpace = std::nullopt) {
  ais::ToolResultPart part;
  part.id = "call_1";
  part.name = std::move(name);
  part.nameSpace = std::move(nameSpace);
  part.result = ais::ToolResultText{Json("done")};
  return part;
}

ais::Message assistantMessage(std::vector<ais::AssistantPart> parts) {
  ais::AssistantMessage message;
  message.content = std::move(parts);
  return message;
}

ais::Message toolMessage(std::vector<ais::ToolResultPart> parts) {
  ais::ToolMessage message;
  message.content = std::move(parts);
  return message;
}

ais::Message systemUpdate(std::vector<ais::ToolEntry> add) {
  ais::SystemMessage message;
  message.tools = ais::ToolChanges{std::move(add), {}};
  return message;
}

ais::LLMRequest<FakeModel> request() { return ais::LLMRequest<FakeModel>{}; }

}  // namespace

TEST_CASE("flattens namespace tool names in declarations, calls and results", "[flatten]") {
  auto input = request();
  input.tools = {namespaceEntry("crm", {definition("lookup")})};
  input.messages = {assistantMessage({call("lookup", "crm")}), toolMessage({result("lookup", "crm")})};

  const auto flat = flattenRequest(input);
  REQUIRE(flat.tools.size() == 1);
  REQUIRE(std::get<ais::ToolDefinition>(flat.tools[0]).name == "crm_lookup");
  const auto &assistant = std::get<ais::AssistantMessage>(flat.messages[0]);
  const auto &callPart = std::get<ais::ToolCallPart>(assistant.content[0]);
  REQUIRE(callPart.name == "crm_lookup");
  REQUIRE(!callPart.nameSpace.has_value());
  const auto &tool = std::get<ais::ToolMessage>(flat.messages[1]);
  REQUIRE(tool.content[0].name == "crm_lookup");
}

TEST_CASE("renames undeclared tool names to provider-safe characters", "[flatten]") {
  auto input = request();
  input.tools = {definition("weird.name")};
  input.messages = {assistantMessage({call("a.b.c"), call("weird.name")})};

  const auto flat = flattenRequest(input);
  const auto &assistant = std::get<ais::AssistantMessage>(flat.messages[0]);
  REQUIRE(std::get<ais::ToolCallPart>(assistant.content[0]).name == "a_b_c");
  // A declared name is kept as is.
  REQUIRE(std::get<ais::ToolCallPart>(assistant.content[1]).name == "weird.name");
}

TEST_CASE("flattens a forced choice only when it names a namespaced tool", "[flatten]") {
  auto input = request();
  input.tools = {namespaceEntry("crm", {definition("lookup")}), definition("plain")};

  input.toolChoice = ais::ToolChoice{.type = "tool", .name = "crm.lookup"};
  REQUIRE(flattenRequest(input).toolChoice->name == "crm_lookup");

  input.toolChoice = ais::ToolChoice{.type = "tool", .name = "plain"};
  REQUIRE(flattenRequest(input).toolChoice->name == "plain");

  input.toolChoice = ais::ToolChoice{.type = "tool", .name = "missing.path"};
  REQUIRE(flattenRequest(input).toolChoice->name == "missing.path");

  input.toolChoice = ais::ToolChoice{.type = "auto"};
  REQUIRE(flattenRequest(input).toolChoice->type == "auto");
}

TEST_CASE("flattens a forced choice for a namespace a tool update adds", "[flatten]") {
  auto input = request();
  input.messages = {systemUpdate({namespaceEntry("crm", {definition("lookup")})})};
  input.toolChoice = ais::ToolChoice{.type = "tool", .name = "crm.lookup"};
  REQUIRE(flattenRequest(input).toolChoice->name == "crm_lookup");
}

TEST_CASE("names tools a redefined namespace leaves out as removals", "[flatten]") {
  auto input = request();
  input.tools = {namespaceEntry("crm", {definition("lookup"), definition("search")})};
  input.messages = {systemUpdate({namespaceEntry("crm", {definition("lookup")})})};

  const auto flat = flattenRequest(input);
  const auto &system = std::get<ais::SystemMessage>(flat.messages[0]);
  REQUIRE(system.tools.has_value());
  REQUIRE(system.tools->add.size() == 1);
  REQUIRE(std::get<ais::ToolDefinition>(system.tools->add[0]).name == "crm_lookup");
  REQUIRE(system.tools->remove == std::vector<std::string>{"crm_search"});
}

TEST_CASE("leaves requests without namespaces unchanged", "[flatten]") {
  auto input = request();
  input.tools = {definition("lookup")};
  input.messages = {assistantMessage({call("lookup")}), ais::user("hi")};
  input.toolChoice = ais::ToolChoice{.type = "tool", .name = "lookup"};

  const auto flat = flattenRequest(input);
  REQUIRE(flat.tools.size() == input.tools.size());
  REQUIRE(std::get<ais::ToolDefinition>(flat.tools[0]).name == "lookup");
  REQUIRE(flat.toolChoice == input.toolChoice);
  REQUIRE(lazycode::schema::encode(flat.messages) == lazycode::schema::encode(input.messages));
}

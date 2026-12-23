#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <vector>

#include "ai/tool_updates.hpp"

using namespace lazycode::ai;
using lazycode::schema::Json;

namespace {

schema::ToolDefinition leaf(const std::string &name) {
  schema::ToolDefinition definition;
  definition.name = name;
  definition.description = name;
  return definition;
}

struct Request {
  std::vector<schema::Message> messages;
  std::vector<schema::ToolEntry> tools;
};

std::vector<std::string> names(const std::vector<schema::ToolEntry> &tools) {
  return toolNames(tools);
}

}  // namespace

TEST_CASE("foldTools replaces in place and appends new names", "[tool-updates]") {
  struct Item {
    std::string name;
    int value = 0;
    bool operator==(const Item &) const = default;
  };

  const auto folded = foldTools<Item>({{"a", 1}, {"b", 2}}, {{"b", 20}, {"c", 3}}, {"a"});
  REQUIRE(folded == std::vector<Item>{{"b", 20}, {"c", 3}});
}

TEST_CASE("flattenTools joins namespace paths with underscores", "[tool-updates]") {
  auto ns = std::make_shared<schema::ToolNamespace>();
  ns->name = "crm";
  ns->tools.push_back(schema::ToolEntry(leaf("lookup")));

  std::vector<schema::ToolEntry> tools = {schema::ToolEntry(ns), schema::ToolEntry(leaf("standalone"))};
  REQUIRE(names(tools) == std::vector<std::string>{"crm_lookup", "standalone"});

  // A redefinition keeps the first position and the last value.
  ns->tools.push_back(schema::ToolEntry(leaf("lookup")));
  const auto flat = flattenTools(tools);
  REQUIRE(flat.size() == 2);
  REQUIRE(flat[0].name == "crm_lookup");
}

TEST_CASE("withdrawnTools includes tools a redefined namespace drops", "[tool-updates]") {
  auto before = std::make_shared<schema::ToolNamespace>();
  before->name = "crm";
  before->tools.push_back(schema::ToolEntry(leaf("lookup")));
  before->tools.push_back(schema::ToolEntry(leaf("create")));

  auto after = std::make_shared<schema::ToolNamespace>();
  after->name = "crm";
  after->tools.push_back(schema::ToolEntry(leaf("lookup")));

  REQUIRE(withdrawnTools({schema::ToolEntry(before)}, {schema::ToolEntry(after)}) ==
          std::vector<std::string>{"crm_create"});
}

TEST_CASE("planToolUpdates folds markers a route cannot send in place", "[tool-updates]") {
  Request request;
  request.tools = {schema::ToolEntry(leaf("one"))};
  schema::SystemMessage first;
  first.tools = schema::ToolChanges{{schema::ToolEntry(leaf("two"))}, {}};
  request.messages.push_back(first);
  request.messages.push_back(schema::makeUser("hi"));
  schema::SystemMessage second;
  second.tools = schema::ToolChanges{{schema::ToolEntry(leaf("three"))}, {}};
  request.messages.push_back(second);

  const Request folded = planToolUpdates(request, {});
  REQUIRE(names(folded.tools) == std::vector<std::string>{"one", "two", "three"});
  // Both markers folded: empty system markers disappear, the user message stays.
  REQUIRE(folded.messages.size() == 1);
}

TEST_CASE("planToolUpdates keeps markers the model and protocol support", "[tool-updates]") {
  Request request;
  request.tools = {schema::ToolEntry(leaf("one"))};
  schema::SystemMessage first;
  first.tools = schema::ToolChanges{{schema::ToolEntry(leaf("two"))}, {}};
  request.messages.push_back(first);
  request.messages.push_back(schema::makeUser("hi"));
  schema::SystemMessage second;
  second.tools = schema::ToolChanges{{schema::ToolEntry(leaf("three"))}, {}};
  request.messages.push_back(second);

  const Request planned = planToolUpdates(request, {"add"});
  // The first marker is folded (it is before the first turn), the second is
  // sent in place.
  REQUIRE(names(planned.tools) == std::vector<std::string>{"one", "two"});
  REQUIRE(planned.messages.size() == 2);
  const auto &kept = std::get<schema::SystemMessage>(planned.messages[1]);
  REQUIRE(kept.tools.has_value());
  REQUIRE(kept.tools->add.size() == 1);
}

TEST_CASE("mapToolUpdates rewrites added tools", "[tool-updates]") {
  Request request;
  schema::SystemMessage marker;
  marker.tools = schema::ToolChanges{{schema::ToolEntry(leaf("one"))}, {}};
  request.messages.push_back(marker);

  const Request mapped = mapToolUpdates(request, [](const std::vector<schema::ToolEntry> &tools) {
    std::vector<schema::ToolEntry> out;
    for (const auto &tool : tools) {
      auto definition = std::get<schema::ToolDefinition>(tool);
      definition.name = "mapped_" + definition.name;
      out.push_back(definition);
    }
    return out;
  });
  REQUIRE(std::get<schema::SystemMessage>(mapped.messages[0]).tools->add.size() == 1);
  REQUIRE(std::get<schema::ToolDefinition>(std::get<schema::SystemMessage>(mapped.messages[0]).tools->add[0]).name ==
          "mapped_one");
}

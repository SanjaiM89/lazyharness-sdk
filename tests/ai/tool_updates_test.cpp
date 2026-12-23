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

  bool operator==(const Request &) const = default;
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

namespace {

schema::ToolDefinition leaf(const std::string &name, const std::string &description) {
  auto out = leaf(name);
  out.description = description;
  return out;
}

schema::ToolEntry namespaceEntry(const std::string &name, std::vector<schema::ToolEntry> tools) {
  auto space = std::make_shared<schema::ToolNamespace>();
  space->name = name;
  space->tools = std::move(tools);
  return space;
}

Request requestWith(std::vector<schema::ToolEntry> tools, std::vector<schema::Message> messages) {
  Request out;
  out.tools = std::move(tools);
  out.messages = std::move(messages);
  return out;
}

ToolUpdateEncoding allEncoding() {
  ToolUpdateEncoding encoding;
  encoding.kinds = {"add", "remove", "replace"};
  return encoding;
}

// The `anthropic("claude-opus-5", list)` helper: the model's updates are
// `list`, and its protocol encoding takes every kind.
Request plan(const std::vector<ToolUpdate> &supported, const std::vector<schema::Message> &messages) {
  return planToolUpdates(requestWith({leaf("read"), leaf("edit")}, messages), supported, allEncoding());
}

struct Marker {
  std::vector<std::string> add;
  std::vector<std::string> remove;

  bool operator==(const Marker &) const = default;
};

std::vector<Marker> markers(const Request &request) {
  std::vector<Marker> out;
  for (const auto &message : request.messages) {
    const auto *system = std::get_if<schema::SystemMessage>(&message);
    if (!system || !system->tools) continue;
    Marker marker;
    for (const auto &tool : system->tools->add) marker.add.push_back(nameOf(tool));
    marker.remove = system->tools->remove;
    out.push_back(std::move(marker));
  }
  return out;
}

Marker changes(std::vector<schema::ToolDefinition> add, std::vector<std::string> remove = {}) {
  Marker out;
  for (auto &tool : add) out.add.push_back(tool.name);
  out.remove = std::move(remove);
  return out;
}

}  // namespace

TEST_CASE("folds every marker in history order on a route without in-place changes", "[tool-updates]") {
  auto request = requestWith({leaf("read"), leaf("edit"), leaf("lookup")},
                             {schema::user("One."), schema::tools({{leaf("write"), leaf("edit", "edit v2")}, {}}),
                              schema::user("Two."), schema::tools({{}, {"lookup", "read"}}),
                              schema::makeSystem("Tools changed.", std::nullopt,
                                                 schema::ToolChanges{{leaf("read", "read v2")}, {}})});

  const Request result = planToolUpdates(request, {});
  REQUIRE(names(result.tools) == std::vector<std::string>{"edit", "write", "read"});
  REQUIRE(std::get<schema::ToolDefinition>(result.tools[0]).description == "edit v2");
  REQUIRE(std::get<schema::ToolDefinition>(result.tools[2]).description == "read v2");
  REQUIRE(result.messages == std::vector<schema::Message>{schema::user("One."), schema::user("Two."),
                                                          schema::makeSystem("Tools changed.")});
}

TEST_CASE("keeps the request identity without markers", "[tool-updates]") {
  const auto plain = requestWith({leaf("read")}, {schema::user("hi")});
  REQUIRE(planToolUpdates(plain, {"add", "remove", "replace"}) == plain);
}

TEST_CASE("with updates, folds up to the last marker the model can't take in place", "[tool-updates]") {
  const std::vector<schema::Message> history = {
      schema::user("One."),   schema::tools({{leaf("jira")}, {}}),
      schema::user("Two."),   schema::tools({{}, {"edit"}}),
      schema::user("Three."), schema::tools({{leaf("write")}, {}}),
      schema::user("Four."),  schema::tools({{leaf("read", "read v2")}, {}}),
  };
  const std::vector<ToolUpdate> all = {"add", "remove", "replace"};
  struct Case {
    std::vector<ToolUpdate> supported;
    std::vector<std::string> tools;
    std::vector<Marker> kept;
  };
  const std::vector<Case> cases = {
      {{}, {"read", "jira", "write"}, {}},
      {{}, {"read", "jira", "write"}, {}},
      {{"add"}, {"read", "jira", "write"}, {}},
      {{"add", "remove"}, {"read", "jira", "write"}, {}},
      {{"add", "replace"}, {"read", "jira"}, {changes({leaf("write")}), changes({leaf("read", "read v2")})}},
      {{"remove", "replace"}, {"read", "jira", "write"}, {changes({leaf("read", "read v2")})}},
      {all, {"read", "edit"},
       {changes({leaf("jira")}), changes({}, {"edit"}), changes({leaf("write")}),
        changes({leaf("read", "read v2")})}},
  };
  for (const auto &test : cases) {
    const Request result = plan(test.supported, history);
    REQUIRE(names(result.tools) == test.tools);
    REQUIRE(markers(result) == test.kept);
  }
}

TEST_CASE("keeps additions after the last removal in place when only additions are supported",
          "[tool-updates]") {
  const std::vector<schema::Message> history = {
      schema::user("One."),   schema::tools({{leaf("jira")}, {}}),
      schema::user("Two."),   schema::tools({{}, {"edit"}}),
      schema::user("Three."), schema::tools({{leaf("write")}, {}}),
  };
  const Request result = plan({"add"}, history);
  REQUIRE(names(result.tools) == std::vector<std::string>{"read", "jira"});
  REQUIRE(markers(result) == std::vector<Marker>{changes({leaf("write")})});
}

TEST_CASE("counts adding a tool removed earlier as a replacement", "[tool-updates]") {
  const Request result = plan({"add", "remove"}, {schema::user("One."), schema::tools({{}, {"edit"}}),
                                                 schema::user("Two."), schema::tools({{leaf("edit")}, {}})});
  REQUIRE(names(result.tools) == std::vector<std::string>{"read", "edit"});
  REQUIRE(markers(result).empty());
}

TEST_CASE("treats removing and adding the same name in one marker as a replacement", "[tool-updates]") {
  const auto v2 = leaf("edit", "edit v2");
  const std::vector<schema::Message> messages = {schema::user("One."), schema::tools({{v2}, {"edit"}})};
  REQUIRE(markers(plan({"replace"}, messages)) == std::vector<Marker>{changes({v2})});
  REQUIRE(markers(plan({"remove"}, messages)).empty());
}

TEST_CASE("drops removals of unknown names and markers that change nothing", "[tool-updates]") {
  const Request result =
      plan({"add", "remove", "replace"},
           {schema::user("One."), schema::tools({{}, {"ghost", "edit"}}), schema::tools({{}, {"ghost"}}),
            schema::tools({{}, {}})});
  REQUIRE(names(result.tools) == std::vector<std::string>{"read", "edit"});
  REQUIRE(result.messages.size() == 2);
  REQUIRE(schema::role(result.messages[0]) == "user");
  REQUIRE(schema::role(result.messages[1]) == "system");
  REQUIRE(markers(result) == std::vector<Marker>{changes({}, {"edit"})});
}

TEST_CASE("folds markers before the conversation starts into the leading declaration", "[tool-updates]") {
  const Request result =
      plan({"add", "remove", "replace"},
           {schema::tools({{leaf("jira")}, {"read"}}), schema::user("One.")});
  REQUIRE(names(result.tools) == std::vector<std::string>{"edit", "jira"});
  REQUIRE(result.messages == std::vector<schema::Message>{schema::user("One.")});
}

TEST_CASE("counts redefining a namespace without some of its tools as a removal", "[tool-updates]") {
  const auto request = [](const std::vector<ToolUpdate> &supported) {
    return planToolUpdates(
        requestWith({namespaceEntry("jira", {leaf("read"), leaf("edit")})},
                    {schema::user("One."), schema::tools({{namespaceEntry("jira", {leaf("read")})}, {}})}),
        supported, allEncoding());
  };
  REQUIRE(markers(request({"add", "replace"})).empty());
  REQUIRE(markers(request({"add", "remove", "replace"})).size() == 1);
}

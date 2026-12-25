#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "../support/instructions_harness.hpp"
#include "schema/mcp_instructions.hpp"

namespace {

using lazycode::schema::mcp_instructions::Catalog;
using lazycode::schema::mcp_instructions::CatalogItem;
using lazycode::schema::mcp_instructions::ServerInstructions;
using lazycode::schema::mcp_instructions::Snapshot;
using lazycode::schema::mcp_instructions::Tool;
using lazycode::test::instructions::Generation;
using lazycode::test::instructions::readInitial;
using lazycode::test::instructions::readUpdate;

ServerInstructions instructions(const std::string &server, const std::string &text) {
  return ServerInstructions{server, text};
}

Tool tool(const std::string &server, const std::string &name = "search",
          std::optional<bool> codemode = std::nullopt) {
  return Tool{server, name, codemode};
}

CatalogItem namespaceItem(const std::string &name, std::vector<std::string> tools) {
  CatalogItem item;
  item.name = name;
  item.tool = false;
  for (std::string &toolName : tools) {
    CatalogItem child;
    child.name = std::move(toolName);
    child.tool = true;
    item.tools.push_back(std::move(child));
  }
  return item;
}

Snapshot snapshotWith(std::set<std::string> definitions, std::optional<Catalog> catalog = std::nullopt) {
  Snapshot snapshot;
  snapshot.definitions = std::move(definitions);
  snapshot.codeModeCatalog = std::move(catalog);
  return snapshot;
}

}  // namespace

TEST_CASE("renders instructions for servers with at least one reachable snapshot tool") {
  const std::vector<ServerInstructions> catalog = {
      instructions("beta", "Beta instructions"),
      instructions("unused", "No tools"),
      instructions("hidden", "Denied tool"),
      instructions("removed", "Removed by transform"),
      instructions("alpha", "Alpha line one\nAlpha line two"),
  };
  const std::vector<Tool> tools = {
      tool("alpha"), tool("alpha", "restricted"), tool("beta"), tool("hidden"), tool("removed"),
  };
  Catalog codeMode;
  codeMode.tools.push_back(namespaceItem("alpha", {"search", "restricted"}));
  codeMode.tools.push_back(namespaceItem("beta", {"search"}));
  const Snapshot snapshot = snapshotWith({"alpha_search", "alpha_restricted", "beta_search"}, codeMode);

  const Generation generation =
      readInitial(lazycode::schema::mcp_instructions::load(catalog, tools, snapshot));
  CHECK(generation.text ==
        "<mcp_instructions>\n"
        "  <server name=\"alpha\">\n"
        "    Use tools from this server through `execute` under `tools[\"alpha\"]`.\n"
        "    Alpha line one\n"
        "    Alpha line two\n"
        "  </server>\n"
        "  <server name=\"beta\">\n"
        "    Use tools from this server through `execute` under `tools[\"beta\"]`.\n"
        "    Beta instructions\n"
        "  </server>\n"
        "</mcp_instructions>");
}

TEST_CASE("lists Code Mode servers as direct tools when the snapshot has no Code Mode catalog") {
  const Generation generation = readInitial(lazycode::schema::mcp_instructions::load(
      {instructions("alpha", "Alpha instructions")}, {tool("alpha")}, snapshotWith({"alpha_search"})));
  CHECK(generation.text ==
        "<mcp_instructions>\n"
        "  <server name=\"alpha\">\n"
        "    Alpha instructions\n"
        "  </server>\n"
        "</mcp_instructions>");
}

TEST_CASE("keeps MCP instructions when Code Mode is disabled for the server and execute is denied") {
  const Generation generation = readInitial(lazycode::schema::mcp_instructions::load(
      {instructions("alpha", "Alpha instructions")}, {tool("alpha", "search", false)},
      snapshotWith({"alpha_search"})));
  CHECK(generation.text ==
        "<mcp_instructions>\n"
        "  <server name=\"alpha\">\n"
        "    Alpha instructions\n"
        "  </server>\n"
        "</mcp_instructions>");
}

TEST_CASE("replaces a server entry when Code Mode is disabled for it") {
  Catalog codeMode;
  codeMode.tools.push_back(namespaceItem("alpha", {"search"}));
  const Snapshot inCodeMode = snapshotWith({"alpha_search"}, codeMode);
  const std::vector<ServerInstructions> catalog = {instructions("alpha", "Alpha instructions")};
  const Generation initialized = readInitial(lazycode::schema::mcp_instructions::load(
      catalog, {tool("alpha")}, inCodeMode));

  const Generation changed = readUpdate(
      lazycode::schema::mcp_instructions::load(catalog, {tool("alpha", "search", false)},
                                               snapshotWith({"alpha_search"})),
      initialized);
  CHECK(changed.text ==
        "The following MCP server instructions have changed. Each entry replaces the previously listed server with "
        "the same name:\n"
        "  <server name=\"alpha\">\n"
        "    Alpha instructions\n"
        "  </server>");
}

TEST_CASE("renders additions, changes, and removal") {
  Catalog codeMode;
  codeMode.tools.push_back(namespaceItem("alpha", {"search"}));
  codeMode.tools.push_back(namespaceItem("beta", {"search"}));
  const Snapshot snapshot = snapshotWith({"alpha_search", "beta_search"}, codeMode);
  const std::vector<Tool> tools = {tool("alpha"), tool("beta")};
  const auto loadWith = [&](std::vector<ServerInstructions> catalog) {
    return lazycode::schema::mcp_instructions::load(catalog, tools, snapshot);
  };

  const Generation initialized = readInitial(loadWith({instructions("alpha", "Alpha instructions")}));

  const Generation added =
      readUpdate(loadWith({instructions("alpha", "Alpha instructions"), instructions("beta", "Beta instructions")}),
                 initialized);
  CHECK(added.text ==
        "New MCP server instructions are available in addition to those previously listed:\n"
        "  <server name=\"beta\">\n"
        "    Use tools from this server through `execute` under `tools[\"beta\"]`.\n"
        "    Beta instructions\n"
        "  </server>");

  const Generation changed =
      readUpdate(loadWith({instructions("alpha", "Updated alpha"), instructions("beta", "Beta instructions")}), added);
  CHECK(changed.text ==
        "The following MCP server instructions have changed. Each entry replaces the previously listed server with "
        "the same name:\n"
        "  <server name=\"alpha\">\n"
        "    Use tools from this server through `execute` under `tools[\"alpha\"]`.\n"
        "    Updated alpha\n"
        "  </server>");

  const Generation removed = readUpdate(loadWith({instructions("beta", "Beta instructions")}), changed);
  CHECK(removed.text == "Instructions for the following MCP servers are no longer available: alpha.");

  const Generation gone = readUpdate(loadWith({}), removed);
  CHECK(gone.text == "MCP server instructions are no longer available.");
}

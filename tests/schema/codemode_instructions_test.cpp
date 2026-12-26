#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../support/codemode_catalog_harness.hpp"
#include "../support/instructions_harness.hpp"
#include "schema/codemode_agents.hpp"
#include "schema/codemode_catalog.hpp"
#include "schema/codemode_instructions.hpp"

namespace {

using lazycode::schema::Json;
using lazycode::schema::codemode_agents::instructions;
using lazycode::schema::codemode_catalog::Entry;
using lazycode::schema::codemode_catalog::Inventory;
using lazycode::schema::codemode_catalog::Namespace;
using lazycode::schema::codemode_catalog::Tool;
using lazycode::schema::codemode_instructions::EMPTY_NOTICE;
using lazycode::schema::codemode_instructions::KEY;
using lazycode::schema::codemode_instructions::REMOVED_NOTICE;
using lazycode::test::codemode_catalog::namespaceEntry;
using lazycode::test::codemode_catalog::tool;
using lazycode::test::instructions::Generation;
using lazycode::test::instructions::readInitial;
using lazycode::test::instructions::readUpdate;

const std::string echoSignature = "tools.notes.echo({\n  text: string,\n}): Promise<string>";

Namespace notes(bool pinned = false) {
  Tool echo = tool("echo", "Echo text", pinned);
  echo.signature = echoSignature;
  return namespaceEntry("notes", {echo});
}

Namespace orders() {
  Tool lookup = tool("lookup", "Look up an order");
  lookup.signature = "tools.orders.lookup({\n  id: string,\n}): Promise<unknown>";
  return namespaceEntry("orders", {lookup});
}

using InstructionList = lazycode::util::instructions::List;

InstructionList instructionsFor(std::vector<Entry> tools) {
  return lazycode::schema::codemode_instructions::make(Inventory{std::move(tools)});
}

InstructionList missing() { return lazycode::schema::codemode_instructions::make(std::nullopt); }

Generation stateOf(const Generation &generation) {
  Generation result;
  result.values = generation.values;
  return result;
}

}  // namespace

TEST_CASE("instructs the model not to call execute while the catalog is empty", "[codemode-instructions]") {
  const Generation initialized = readInitial(instructionsFor({}));
  REQUIRE(initialized.text == EMPTY_NOTICE);

  // The empty notice never explained Code Mode, so the first tools restate the whole catalog.
  const Generation added = readUpdate(instructionsFor({notes()}), initialized);
  REQUIRE(added.text.find("Code Mode catalog updated. This catalog replaces the previous one:\n\n# Code Mode") !=
          std::string::npos);
  REQUIRE(added.text.find("\n- notes") != std::string::npos);

  const Generation removed = readUpdate(instructionsFor({}), stateOf(added));
  REQUIRE(removed.text ==
          "Code Mode catalog updated. This catalog replaces the previous one:\n\n" + std::string(EMPTY_NOTICE));
}

TEST_CASE("renders the initial catalog, block deltas, and removal", "[codemode-instructions]") {
  const Generation initialized = readInitial(instructionsFor({notes()}));
  REQUIRE(initialized.text.find("The tools and namespaces below, and `search`, cannot be called directly: they only "
                                "work as JavaScript inside `execute`.") != std::string::npos);
  REQUIRE(initialized.text.find("## Namespaces\n\nA namespace is not a tool.") != std::string::npos);
  REQUIRE(initialized.text.find(echoSignature) == std::string::npos);

  const Generation added = readUpdate(instructionsFor({notes(), orders()}), initialized);
  REQUIRE(added.text ==
          "Code Mode catalog updated.\n\nAdded or updated namespaces (replaces any earlier entry):\n- orders");

  const Generation removed = readUpdate(instructionsFor({notes()}), stateOf(added));
  REQUIRE(removed.text ==
          "Code Mode catalog updated.\n\nNamespaces no longer available (do not call): `orders`.");

  const Generation withdrawn = readUpdate(missing(), initialized);
  REQUIRE(withdrawn.text == REMOVED_NOTICE);
}

TEST_CASE("lists a tool once it is pinned and retracts it once it is not", "[codemode-instructions]") {
  const Generation initialized = readInitial(instructionsFor({notes()}));
  const Generation pinned = readUpdate(instructionsFor({notes(true)}), initialized);
  REQUIRE(pinned.text ==
          "Code Mode catalog updated.\n\n" +
              std::string("Added or updated tools (replaces any earlier signature):\n- ") + echoSignature +
              " // Echo text");
  const Generation unpinned = readUpdate(instructionsFor({notes()}), pinned);
  REQUIRE(unpinned.text ==
          "Code Mode catalog updated.\n\n" +
              std::string("Signatures removed (search before calling; the tool may be gone): tools.notes.echo."));
}

TEST_CASE("moves a session stored before blocks to the new layout with one small update", "[codemode-instructions]") {
  Generation legacy;
  legacy.values[std::string(KEY)] =
      Json{{"total", 2},
           {"namespaces", Json::array({
                              Json{{"name", "notes"}, {"tools", Json::array({"notes.echo"})}, {"entries", Json::array()}},
                              Json{{"name", "orders"},
                                   {"tools", Json::array({"orders.lookup"})},
                                   {"entries", Json::array()}},
                          })}};
  // The stored catalog already shows what a fresh one does, so nothing is said.
  REQUIRE(readUpdate(instructionsFor({notes(), orders()}), legacy).text == "");
  REQUIRE(readUpdate(instructionsFor({notes(true), orders()}), legacy).text ==
          "Code Mode catalog updated.\n\n" +
              std::string("Added or updated tools (replaces any earlier signature):\n- ") + echoSignature +
              " // Echo text");
}

TEST_CASE("says agent() is gone when the guide drops to llm() only", "[codemode-instructions]") {
  const Generation full = readInitial(instructions(true, true));
  const Generation dropped = readUpdate(instructions(true, false), full);
  REQUIRE(dropped.text.starts_with("agent() and agent.start() are no longer available in Code Mode scripts; llm() "
                                   "still is.\n\n## llm() in Code Mode"));

  // Coming back from no guide at all, there was no agent() to take away.
  const Generation removed = readUpdate(instructions(false, true), full);
  REQUIRE(readUpdate(instructions(true, false), removed).text.starts_with("## llm() in Code Mode"));
}

TEST_CASE("stores a canonical sorted snapshot so registration order does not churn history", "[codemode-instructions]") {
  // The snapshot is modelled as the inventory Tool.Service hands CodeModeInstructions; the live service wiring is
  // tracked separately in the ledger.
  const auto project = [](const std::vector<std::string> &names) {
    std::vector<Entry> tools;
    for (const std::string &name : names) {
      tools.push_back(tool(name, name == "alpha" ? "Alpha tool" : "Zeta tool"));
    }
    return instructionsFor({namespaceEntry("tools", std::move(tools), "Project utilities")});
  };

  const Generation initialized = readInitial(project({"zeta", "alpha"}));
  const Generation reordered = readUpdate(project({"alpha", "zeta"}), initialized);
  REQUIRE(initialized.text.find("- tools // Project utilities") != std::string::npos);
  REQUIRE_FALSE(reordered.changed);
  REQUIRE(reordered.text.empty());
}

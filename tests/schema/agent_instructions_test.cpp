#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "../support/instructions_harness.hpp"
#include "schema/agent.hpp"
#include "schema/agent_instructions.hpp"

namespace {

using lazycode::schema::agent::Info;
using lazycode::schema::agent::Instructions;
using lazycode::schema::agent_instructions::make;
using lazycode::schema::agent_instructions::selected;
using lazycode::schema::agent_instructions::Selected;
using lazycode::test::instructions::Generation;
using lazycode::test::instructions::readInitial;
using lazycode::test::instructions::readUpdate;

Info makeAgent(const std::string &id, const std::string &name) {
  Info info = lazycode::schema::agent::defaultInfo(id);
  info.name = name;
  return info;
}

std::string entered(const std::string &name, const std::string &instructions) {
  return "You are the " + name + " agent. Follow these instructions while you are the " + name +
         " agent:\n\n" + instructions;
}

std::string left(const std::string &name) {
  return "You are no longer the " + name +
         " agent. Stop following the instructions you were given as the " + name +
         " agent. Keep following anything the user asked for.";
}

std::string changed(const std::string &name, const std::string &instructions) {
  return "Your instructions as the " + name +
         " agent changed. These replace the previous ones:\n\n" + instructions;
}

}  // namespace

TEST_CASE("agent instructions render a string agent and its edits", "[agent-instructions]") {
  Info plan = makeAgent("plan", "Plan");
  plan.instructions = std::string("Plan rules");

  const std::optional<Selected> value = selected(plan);
  REQUIRE(value.has_value());
  REQUIRE(value->id == "plan");
  REQUIRE(value->active == entered("Plan", "Plan rules"));
  REQUIRE(value->inactive == left("Plan"));
  REQUIRE(value->changed == changed("Plan", "Plan rules"));

  const Generation initialized = readInitial(make(plan));
  REQUIRE(initialized.text == entered("Plan", "Plan rules"));

  plan.instructions = std::string("New plan rules");
  const Generation updated = readUpdate(make(plan), initialized);
  REQUIRE(updated.text == changed("Plan", "New plan rules"));
}

TEST_CASE("agent instructions switch between agents and withdraw on switch away", "[agent-instructions]") {
  Info plan = makeAgent("plan", "Plan");
  plan.instructions = std::string("Plan rules");
  Info orchestrator = makeAgent("orchestrator", "Orchestrator");
  orchestrator.instructions = std::string("Orchestrator rules");
  const Info build = makeAgent("build", "Build");

  const Generation initialized = readInitial(make(plan));

  const Generation switched = readUpdate(make(orchestrator), initialized);
  REQUIRE(switched.text ==
          left("Plan") + "\n\n" + entered("Orchestrator", "Orchestrator rules"));

  const Generation withdrew = readUpdate(make(build), initialized);
  REQUIRE(withdrew.text == left("Plan"));
  REQUIRE(withdrew.values.empty());
}

TEST_CASE("agent instructions stay silent when the selected agent loses its instructions", "[agent-instructions]") {
  Info plan = makeAgent("plan", "Plan");
  plan.instructions = std::string("Plan rules");
  const Generation initialized = readInitial(make(plan));

  Info noInstructions = plan;
  noInstructions.instructions = std::nullopt;
  REQUIRE_FALSE(selected(noInstructions).has_value());

  const Generation lost = readUpdate(make(noInstructions), initialized);
  REQUIRE(lost.changed);
  REQUIRE(lost.text.empty());
  REQUIRE(lost.values.empty());
  REQUIRE(readInitial(make(noInstructions)).text.empty());
}

TEST_CASE("agent instructions send structured selected and unselected text exactly", "[agent-instructions]") {
  Info plan = makeAgent("plan", "Plan");
  plan.instructions = Instructions{"Plan rules", "Left Plan mode"};

  const std::optional<Selected> value = selected(plan);
  REQUIRE(value.has_value());
  REQUIRE(value->active == "Plan rules");
  REQUIRE(value->inactive == "Left Plan mode");
  REQUIRE(value->changed == "Plan rules");

  const Generation initialized = readInitial(make(plan));
  REQUIRE(initialized.text == "Plan rules");

  Info editedInactive = plan;
  editedInactive.instructions = Instructions{"Plan rules", "You have left Plan mode"};
  const Generation quiet = readUpdate(make(editedInactive), initialized);
  REQUIRE(quiet.changed);
  REQUIRE(quiet.text.empty());

  const Info build = makeAgent("build", "Build");
  const Generation switched = readUpdate(make(build), quiet);
  REQUIRE(switched.text == "You have left Plan mode");

  Info editedActive = plan;
  editedActive.instructions = Instructions{"Updated rules", "Left Plan mode"};
  const Generation changedActive = readUpdate(make(editedActive), initialized);
  REQUIRE(changedActive.text == "Updated rules");
}

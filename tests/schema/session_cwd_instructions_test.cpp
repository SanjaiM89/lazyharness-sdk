#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "../support/instructions_harness.hpp"
#include "schema/session_cwd_instructions.hpp"

namespace {

using lazycode::schema::environment::Place;
using lazycode::schema::session_cwd::Resolved;
using namespace lazycode::schema::session_cwd_instructions;
namespace inst = lazycode::util::instructions;
using lazycode::test::instructions::Generation;
using lazycode::test::instructions::readInitial;
using lazycode::test::instructions::readUpdate;

Resolved cwd(const std::string &absolute, const std::string &environment) {
  return Resolved{absolute, Place::Environment{environment}};
}

Context localContext() {
  return Context{true, "local", "/work/project/sub", "/work/project"};
}

}  // namespace

TEST_CASE("SessionCwdInstructions renders files and builds the instruction source",
          "[session-cwd-instructions]") {
  CHECK(filenames(true) == std::vector<std::string>{"AGENTS.md", "CLAUDE.md"});
  CHECK(filenames(false) == std::vector<std::string>{"AGENTS.md"});

  const File agents{"/repo/AGENTS.md", "Use C++."};
  const File claude{"/repo/CLAUDE.md", "Legacy instructions."};
  CHECK(render(std::vector<File>{agents}) == "Instructions from: /repo/AGENTS.md\nUse C++.");
  CHECK(render(Value{agents}) == "Instructions from: /repo/AGENTS.md\nUse C++.");
  CHECK(render(Value{std::vector<File>{agents, claude}}) ==
        "Instructions from: /repo/AGENTS.md\nUse C++.\n\n"
        "Instructions from: /repo/CLAUDE.md\nLegacy instructions.");

  inst::ReadValue<Value> current = Value{agents};
  const inst::List source = makeSource([&current] { return current; });
  const Generation initialized = readInitial(source);
  CHECK(initialized.changed);
  CHECK(initialized.text == "Instructions from: /repo/AGENTS.md\nUse C++.");
  REQUIRE(initialized.values.contains("core/cwd-instructions"));

  const File edited{"/repo/AGENTS.md", "Use C++20."};
  current = Value{edited};
  const Generation updated = readUpdate(source, initialized);
  CHECK(updated.changed);
  CHECK(updated.text == "Instructions from: /repo/AGENTS.md\nUse C++20.");

  const Generation unchanged = readUpdate(source, updated);
  CHECK_FALSE(unchanged.changed);
  CHECK(unchanged.text.empty());

  current = inst::removed;
  const Generation removed = readUpdate(source, updated);
  CHECK(removed.changed);
  CHECK(removed.text == REMOVED_TEXT);
}

TEST_CASE("SessionCwdInstructions folds read and availability outcomes", "[session-cwd-instructions]") {
  const File agents{"/repo/AGENTS.md", "Root guidance"};
  const File project{"/repo/sub/AGENTS.md", "Project guidance"};

  const auto unavailableWithStored = readResult(true, true, {});
  REQUIRE(std::holds_alternative<inst::Unavailable>(unavailableWithStored));

  const auto unavailableKeepingRead = readResult(true, false, {agents, project});
  REQUIRE(std::holds_alternative<Value>(unavailableKeepingRead));
  const auto &kept = std::get<Value>(unavailableKeepingRead);
  REQUIRE(std::holds_alternative<std::vector<File>>(kept));
  CHECK(std::get<std::vector<File>>(kept) == std::vector<File>{agents, project});

  const auto empty = readResult(false, true, {});
  REQUIRE(std::holds_alternative<inst::Removed>(empty));

  const auto single = readResult(false, false, {agents});
  REQUIRE(std::holds_alternative<Value>(single));
  REQUIRE(std::holds_alternative<File>(std::get<Value>(single)));
  CHECK(std::get<File>(std::get<Value>(single)) == agents);

  const auto many = readResult(false, false, {agents, project});
  REQUIRE(std::holds_alternative<Value>(many));
  REQUIRE(std::holds_alternative<std::vector<File>>(std::get<Value>(many)));
  CHECK(std::get<std::vector<File>>(std::get<Value>(many)) == std::vector<File>{agents, project});

  REQUIRE(std::holds_alternative<inst::Unavailable>(nonReadyResult(true)));
  REQUIRE(std::holds_alternative<inst::Removed>(nonReadyResult(false)));
}

TEST_CASE("SessionCwdInstructions decides effective cwd, coverage and stop directory",
          "[session-cwd-instructions]") {
  const Context local = localContext();

  const Resolved stored = cwd("/opt/work", "machine");
  CHECK(effectiveCwd(stored, true, "/work/project/sub", "local") == stored);
  CHECK_FALSE(effectiveCwd(std::nullopt, true, "/work/project/sub", "local").has_value());
  const auto fallback = effectiveCwd(std::nullopt, false, "/work/project/sub", "machine");
  REQUIRE(fallback.has_value());
  CHECK(*fallback == cwd("/work/project/sub", "machine"));

  CHECK(coveredByDiscovery(local, cwd("/work/project/sub", "local")));
  CHECK(coveredByDiscovery(local, cwd("/work/project", "local")));
  CHECK_FALSE(coveredByDiscovery(local, cwd("/work/project/sub/pkg", "local")));
  CHECK_FALSE(coveredByDiscovery(local, cwd("/tmp/other", "local")));
  CHECK_FALSE(coveredByDiscovery(local, cwd("/work/project", "machine")));
  Context remoteLocation = local;
  remoteLocation.local = false;
  CHECK_FALSE(coveredByDiscovery(remoteLocation, cwd("/work/project/sub", "local")));

  CHECK(shouldSkip(std::nullopt, true, local, true));
  CHECK(shouldSkip(cwd("/work/project/sub/pkg", "local"), false, local, true));
  CHECK(shouldSkip(cwd("/work/project/sub/pkg", "local"), true, local, false));
  CHECK(shouldSkip(cwd("/work/project/sub", "local"), true, local, true));
  CHECK_FALSE(shouldSkip(cwd("/work/project/sub/pkg", "local"), true, local, true));

  CHECK(stopDirectory(local, cwd("/work/project/sub/pkg", "local")) == "/work/project/sub/pkg");

  const Context nonLocal{false, "machine", "/home/user", "/work/project"};
  CHECK(stopDirectory(nonLocal, cwd("/work/project/pkg", "machine")) == "/work/project");
  CHECK(stopDirectory(nonLocal, cwd("/work/project", "machine")) == "/work/project");
  CHECK(stopDirectory(nonLocal, cwd("/elsewhere/pkg", "machine")) == "/elsewhere/pkg");
  CHECK(stopDirectory(nonLocal, cwd("/work/project/pkg", "other")) == "/work/project/pkg");
}

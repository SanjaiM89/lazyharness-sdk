#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <optional>
#include <string>

#include "schema/agent.hpp"
#include "schema/permission_policy.hpp"
#include "schema/plugin_plan.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::plugin_plan;

namespace {

const std::string home = "/home/plan-test";
const std::string planDir = "/home/plan-test/.opencode/plan";

permission::Effect evaluate(const agent::Info &agent, const std::string &action, const std::string &resource) {
  const auto policy = permission_policy::fromRules({agent.permissions});
  return permission_policy::evaluate(policy, action, resource).effect;
}

tool::Error blockedError() {
  return tool::Error{
      .message = "Unable to modify file",
      .error = Json{{"_tag", "Permission.BlockedError"},
                    {"rules", Json::array()},
                    {"permission", "edit"},
                    {"resources", Json::array({"source.ts"})}},
      .metadata = std::nullopt,
  };
}

}  // namespace

TEST_CASE("gives the plan agent its own enter and leave texts without replacing its prompt", "[plugin-plan]") {
  agent::Info agent = agent::defaultInfo("plan");
  CHECK_FALSE(agent.system.has_value());
  applyAgent(agent, home);
  CHECK_FALSE(agent.system.has_value());
  REQUIRE(agent.instructions.has_value());
  const auto &value = std::get<agent::Instructions>(*agent.instructions);
  CHECK(value.selected.find("You are in Plan mode") != std::string::npos);
  CHECK(value.selected.find("Do not create or update plan files unless the user explicitly asks you to") !=
        std::string::npos);
  CHECK(value.selected.find(planDir) != std::string::npos);
  CHECK(value.selected.find("Do not modify any other files") != std::string::npos);
  CHECK(value.unselected.find("You are no longer the Plan agent, so you are NO LONGER in Plan mode") !=
        std::string::npos);
  CHECK(agent.name == "Plan");
  CHECK(agent.description ==
        std::optional<std::string>(
            "Read-only agent for exploring the codebase and planning work before implementation."));
}

TEST_CASE("does not create the Plan directory during activation", "[plugin-plan]") {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() / "lazycode-plan-plugin-does-not-exist";
  std::filesystem::remove_all(root);
  agent::Info agent = agent::defaultInfo("plan");
  applyAgent(agent, root.string());
  CHECK_FALSE(std::filesystem::exists(root));
  CHECK_FALSE(std::filesystem::exists(root / ".opencode"));
}

TEST_CASE("allows edits only inside the Plan directory", "[plugin-plan]") {
  agent::Info agent = agent::defaultInfo("plan");
  applyAgent(agent, home);
  CHECK(evaluate(agent, "edit", planDir + "/work.md") == permission::Effect::allow);
  CHECK(evaluate(agent, "edit", "/workspace/source.ts") == permission::Effect::deny);
  CHECK(evaluate(agent, "edit", "source.ts") == permission::Effect::deny);
}

TEST_CASE("allows external directories without asking", "[plugin-plan]") {
  agent::Info agent = agent::defaultInfo("plan");
  applyAgent(agent, home);
  CHECK(evaluate(agent, "external_directory", planDir + "/*") == permission::Effect::allow);
  CHECK(evaluate(agent, "external_directory", "/outside/*") == permission::Effect::allow);
  CHECK(evaluate(agent, "question", "anything") == permission::Effect::allow);
}

TEST_CASE("rewrites blocked mutation failures with the Plan directory", "[plugin-plan]") {
  for (const char *toolName : {"edit", "write", "patch"}) {
    auto error = blockedError();
    CHECK(rewriteBlockedError("plan", "error", toolName, error, home));
    CHECK(error.message.find("outside the Plan directory") != std::string::npos);
    CHECK(error.message.find(planDir) != std::string::npos);
    CHECK(error.message ==
          std::string("Cannot use ") + toolName + " to modify files outside the Plan directory: " + planDir);
    CHECK_FALSE(error.error.has_value());
    CHECK_FALSE(error.metadata.has_value());
  }
}

TEST_CASE("preserves mutation failures unrelated to permissions", "[plugin-plan]") {
  tool::Error plain{.message = "oldString was not found", .error = std::nullopt, .metadata = std::nullopt};
  const auto before = plain;
  CHECK_FALSE(rewriteBlockedError("plan", "error", "edit", plain, home));
  CHECK(plain == before);

  auto other = blockedError();
  const auto otherBefore = other;
  CHECK_FALSE(rewriteBlockedError("build", "error", "edit", other, home));
  CHECK(other == otherBefore);
  CHECK_FALSE(rewriteBlockedError("plan", "completed", "edit", other, home));
  CHECK(other == otherBefore);
  CHECK_FALSE(rewriteBlockedError("plan", "error", "read", other, home));
  CHECK(other == otherBefore);

  auto nonBlocked = blockedError();
  nonBlocked.error = Json{{"_tag", "Tool.Error"}};
  const auto nonBlockedBefore = nonBlocked;
  CHECK_FALSE(rewriteBlockedError("plan", "error", "write", nonBlocked, home));
  CHECK(nonBlocked == nonBlockedBefore);
}

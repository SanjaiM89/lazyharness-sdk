#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/session_skill.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::session_skill;

namespace {

skill::Info skillInfo(const std::string &id, const std::string &content = "") {
  return skill::Info{
      .id = id,
      .name = "Effect",
      .description = "Effect guidance",
      .autoinvoke = std::nullopt,
      .path = "/skills/effect.md",
      .content = content,
  };
}

}  // namespace

TEST_CASE("session skill awaits activation, resolves the service and returns instructions as content",
          "[session-skill]") {
  std::vector<std::string> order;
  std::vector<std::string> requested;
  const skill::Info stored = skillInfo("effect", "  Use Effect\n");

  SkillService skills{
      .get =
          [&](const std::string &id) -> std::optional<skill::Info> {
            order.push_back("get:" + id);
            requested.push_back(id);
            if (id == "effect") return stored;
            return std::nullopt;
          },
      .instructions =
          [&](const std::string &id) -> lazycode::Result<std::string, std::string> {
            order.push_back("instructions:" + id);
            return lazycode::Result<std::string, std::string>::ok("  Use Effect\nWith instructions");
          },
  };

  const auto result = get(
      "effect", [&] { order.push_back("awaitActivation"); },
      [&] {
        order.push_back("resolve");
        return skills;
      });
  REQUIRE(result.hasValue());
  CHECK(order == std::vector<std::string>{"awaitActivation", "resolve", "get:effect", "instructions:effect"});
  CHECK(result->id == "effect");
  CHECK(result->name == "Effect");
  CHECK(result->description == "Effect guidance");
  CHECK(result->path == "/skills/effect.md");
  // The returned skill spreads the stored info with the instructions as content.
  CHECK(result->content == "  Use Effect\nWith instructions");
  CHECK(stored.content == "  Use Effect\n");
}

TEST_CASE("session skill returns SkillNotFoundError for a missing skill and propagates load failures",
          "[session-skill]") {
  int instructionCalls = 0;
  SkillService missing{
      .get = [](const std::string &) -> std::optional<skill::Info> { return std::nullopt; },
      .instructions =
          [&](const std::string &) -> lazycode::Result<std::string, std::string> {
            ++instructionCalls;
            return lazycode::Result<std::string, std::string>::ok("unused");
          },
  };

  const auto notFound = get("missing", {}, [&] { return missing; });
  REQUIRE_FALSE(notFound.hasValue());
  const auto *error = std::get_if<session_errors::SkillNotFoundError>(&notFound.error());
  REQUIRE(error != nullptr);
  CHECK(error->skill == "missing");
  CHECK(instructionCalls == 0);

  SkillService failing{
      .get = [](const std::string &id) -> std::optional<skill::Info> { return skillInfo(id); },
      .instructions = [](const std::string &) -> lazycode::Result<std::string, std::string> {
        return lazycode::Result<std::string, std::string>::err("Failed to load SKILL.md of skill lazy: unavailable");
      },
  };
  const auto loadError = get("lazy", {}, [&] { return failing; });
  REQUIRE_FALSE(loadError.hasValue());
  const auto *failureMessage = std::get_if<std::string>(&loadError.error());
  REQUIRE(failureMessage != nullptr);
  CHECK(*failureMessage == "Failed to load SKILL.md of skill lazy: unavailable");
}

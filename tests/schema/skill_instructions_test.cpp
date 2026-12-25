#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <optional>
#include <string>
#include <vector>

#include "../support/instructions_harness.hpp"
#include "schema/permission.hpp"
#include "schema/permission_policy.hpp"
#include "schema/skill.hpp"
#include "schema/skill_instructions.hpp"

namespace {

using lazycode::schema::permission::Effect;
using lazycode::schema::permission::Rule;
using lazycode::schema::permission::Ruleset;
using lazycode::schema::permission_policy::Policy;
using lazycode::schema::skill::Info;
using lazycode::schema::skill_instructions::Service;
using lazycode::test::instructions::Generation;
using lazycode::test::instructions::readInitial;
using lazycode::test::instructions::readUpdate;

Info makeSkill(const std::string &id, const std::string &name, std::optional<std::string> description,
               std::optional<bool> autoinvoke = std::nullopt) {
  Info info;
  info.id = id;
  info.name = name;
  info.description = description;
  info.autoinvoke = autoinvoke;
  info.path = "/skills/" + id + "/SKILL.md";
  info.content = id + " guidance";
  return info;
}

Policy policyFrom(const std::vector<Ruleset> &rulesets) {
  return lazycode::schema::permission_policy::fromRules(rulesets);
}

}  // namespace

TEST_CASE("renders described agent skills and updates the complete available list") {
  const Info effect = makeSkill("effect", "Effect", std::string("Build applications with Effect"));
  const Info hidden = makeSkill("hidden", "Hidden", std::nullopt);
  const Info denied = makeSkill("denied", "Denied", std::string("Must not be advertised"));
  const Info manual = makeSkill("manual", "Manual", std::string("Load only when explicitly selected"), false);

  std::vector<Info> skills = {hidden, denied, manual, effect};
  const Service service{[&skills] { return skills; }};
  const Policy policy = policyFrom({Ruleset{Rule{"skill", "denied", Effect::deny}}});

  const Generation initialized = readInitial(service.load(policy));
  CHECK(initialized.text ==
        "Skills provide specialized instructions and workflows for specific tasks.\n"
        "Use the skill tool to load a skill when a task matches its description.\n"
        "The user may also invoke a skill directly. When that happens, its instructions appear in the conversation as a "
        "<skill_content> block, the same shape the skill tool returns. A skill that is already present this way does not "
        "need to be invoked again.\n"
        "<available_skills>\n"
        "  <skill>\n"
        "    <id>effect</id>\n"
        "    <name>Effect</name>\n"
        "    <description>Build applications with Effect</description>\n"
        "  </skill>\n"
        "</available_skills>");
  CHECK_THAT(initialized.text, !Catch::Matchers::ContainsSubstring("manual"));

  skills = {};
  const Generation removed = readUpdate(service.load(policy), initialized);
  CHECK(removed.text == "Skill guidance is no longer available. Do not use any previously listed skill.");
}

TEST_CASE("announces added and removed skills as deltas without restating the list") {
  const Info effect = makeSkill("effect", "Effect", std::string("Build applications with Effect"));
  const Info debugging = makeSkill("debugging", "Debugging", std::string("Diagnose hard bugs"));
  std::vector<Info> skills = {effect};
  const Service service{[&skills] { return skills; }};
  const Policy policy = policyFrom({});

  const Generation initialized = readInitial(service.load(policy));

  skills = {effect, debugging};
  const Generation added = readUpdate(service.load(policy), initialized);
  CHECK(added.text ==
        "New skills are available in addition to those previously listed:\n"
        "  <skill>\n"
        "    <id>debugging</id>\n"
        "    <name>Debugging</name>\n"
        "    <description>Diagnose hard bugs</description>\n"
        "  </skill>");

  skills = {debugging};
  const Generation removed = readUpdate(service.load(policy), added);
  CHECK(removed.text == "The following skill IDs are no longer available and must not be used: effect.");
}

TEST_CASE("renders only the changed skill when a description changes") {
  const Info effect = makeSkill("effect", "Effect", std::string("Build applications with Effect"));
  std::vector<Info> skills = {effect};
  const Service service{[&skills] { return skills; }};
  const Policy policy = policyFrom({});

  const Generation initialized = readInitial(service.load(policy));

  skills = {makeSkill("effect", "Effect", std::string("Build applications with Effect v4"))};
  const Generation changed = readUpdate(service.load(policy), initialized);
  CHECK(changed.text ==
        "The following skills have changed. Each entry replaces the previously listed skill with the same ID:\n"
        "  <skill>\n"
        "    <id>effect</id>\n"
        "    <name>Effect</name>\n"
        "    <description>Build applications with Effect v4</description>\n"
        "  </skill>");
}

TEST_CASE("omits instructions when the selected agent denies all skills") {
  const Info effect = makeSkill("effect", "Effect", std::string("Build applications with Effect"));
  const Service service{[&effect] { return std::vector<Info>{effect}; }};
  const Policy policy = policyFrom({Ruleset{Rule{"skill", "*", Effect::deny}}});
  CHECK(readInitial(service.load(policy)).text == "");
}

TEST_CASE("omits instructions when a resource-specific denial follows the global denial") {
  const Info effect = makeSkill("effect", "Effect", std::string("Build applications with Effect"));
  const Service service{[&effect] { return std::vector<Info>{effect}; }};
  const Policy policy = policyFrom({
      Ruleset{Rule{"skill", "*", Effect::deny}, Rule{"skill", "hidden", Effect::deny}},
  });
  CHECK(readInitial(service.load(policy)).text == "");
}

TEST_CASE("retains specifically allowed skills after a global denial") {
  const Info effect = makeSkill("effect", "Effect", std::string("Build applications with Effect"));
  const Service service{[&effect] { return std::vector<Info>{effect}; }};
  const Policy policy = policyFrom({
      Ruleset{Rule{"skill", "*", Effect::deny}, Rule{"skill", "effect", Effect::allow}},
  });
  REQUIRE_THAT(readInitial(service.load(policy)).text, Catch::Matchers::ContainsSubstring("<name>Effect</name>"));
}

TEST_CASE("omits instructions when a specifically allowed skill is denied again") {
  const Info effect = makeSkill("effect", "Effect", std::string("Build applications with Effect"));
  const Service service{[&effect] { return std::vector<Info>{effect}; }};
  const Policy policy = policyFrom({
      Ruleset{Rule{"skill", "*", Effect::deny}, Rule{"skill", "effect", Effect::allow},
              Rule{"skill", "effect", Effect::deny}},
  });
  CHECK(readInitial(service.load(policy)).text == "");
}

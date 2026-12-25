#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <variant>

#include "schema/skill_file.hpp"

using namespace lazycode::schema;

namespace sf = lazycode::schema::skill_file;

namespace {

const sf::Parsed &parsed(const sf::ParseResult &result) {
  REQUIRE(std::holds_alternative<sf::Parsed>(result));
  return std::get<sf::Parsed>(result);
}

sf::ParseResult parseFrontmatter(const std::string &frontmatter) {
  return sf::parse("/repo/skills", "/repo/skills/deploy/SKILL.md",
                   "---\n" + frontmatter + "\n---\n# deploy");
}

}  // namespace

TEST_CASE("reads disable-model-invocation as autoinvoke", "[skill-file]") {
  const auto trueValue = parsed(parseFrontmatter("disable-model-invocation: true"));
  REQUIRE(trueValue.skill.autoinvoke == std::optional<bool>(false));
  const auto yesValue = parsed(parseFrontmatter("disable-model-invocation: yes"));
  REQUIRE(yesValue.skill.autoinvoke == std::optional<bool>(false));
  const auto falseValue = parsed(parseFrontmatter("disable-model-invocation: false"));
  REQUIRE(falseValue.skill.autoinvoke == std::nullopt);
  const auto maybeValue = parsed(parseFrontmatter("disable-model-invocation: maybe"));
  REQUIRE(maybeValue.skill.autoinvoke == std::nullopt);
  const auto overridden = parsed(parseFrontmatter("disable-model-invocation: true\nmetadata:\n  opencode/autoinvoke: true"));
  REQUIRE(overridden.skill.autoinvoke == std::optional<bool>(true));
}

TEST_CASE("parses root and nested skill ids and metadata flags", "[skill-file]") {
  const std::string directory = "/repo/skills";
  const auto manual = sf::parse(directory, "/repo/skills/manual/SKILL.md",
                                "---\nname: Manual\ndescription: Manual only\nmetadata:\n  opencode/autoinvoke: false\n---\n# manual");
  const skill::Info expected{
      .id = "manual",
      .name = "Manual",
      .description = "Manual only",
      .autoinvoke = false,
      .path = "/repo/skills/manual/SKILL.md",
      .content = "# manual",
  };
  REQUIRE(std::holds_alternative<sf::Parsed>(manual));
  REQUIRE(std::get<sf::Parsed>(manual).skill == expected);

  const auto root = parsed(sf::parse(directory, "/repo/skills/foo.md", "# foo"));
  REQUIRE(root.skill.id == "foo");
  REQUIRE(root.skill.name == "foo");
  REQUIRE(root.skill.content == "# foo");

  const auto nested = parsed(sf::parse("/repo/skills/manual", "/repo/skills/manual/SKILL.md", "# manual"));
  REQUIRE(nested.skill.id == "manual");
  REQUIRE(nested.skill.name == "manual");
  REQUIRE(nested.skill.description == std::nullopt);

  const auto broken =
      sf::parse(directory, "/repo/skills/broken.md", "---\ndescription: foo: bar\nmetadata: [\n---\n# broken");
  REQUIRE(std::holds_alternative<sf::SkippedMarkdown>(broken));
}

TEST_CASE("skill file boolean metadata accepts strings, numbers and booleans", "[skill-file]") {
  const auto stringTrue = parsed(parseFrontmatter("metadata:\n  opencode/autoinvoke: On"));
  REQUIRE(stringTrue.skill.autoinvoke == std::optional<bool>(true));
  const auto stringFalse = parsed(parseFrontmatter("metadata:\n  opencode/autoinvoke: \" no \""));
  REQUIRE(stringFalse.skill.autoinvoke == std::optional<bool>(false));
  const auto numberOne = parsed(parseFrontmatter("metadata:\n  opencode/autoinvoke: 1"));
  REQUIRE(numberOne.skill.autoinvoke == std::optional<bool>(true));
  const auto numberZero = parsed(parseFrontmatter("metadata:\n  opencode/autoinvoke: 0"));
  REQUIRE(numberZero.skill.autoinvoke == std::optional<bool>(false));
  const auto numberOther = parsed(parseFrontmatter("metadata:\n  opencode/autoinvoke: 2"));
  REQUIRE(numberOther.skill.autoinvoke == std::nullopt);
  const auto unknown = parsed(parseFrontmatter("metadata:\n  opencode/autoinvoke: maybe"));
  REQUIRE(unknown.skill.autoinvoke == std::nullopt);
  const auto notRecord = parsed(parseFrontmatter("metadata: nope"));
  REQUIRE(notRecord.skill.autoinvoke == std::nullopt);

  const auto disableString = parsed(parseFrontmatter("disable-model-invocation: \"YES\""));
  REQUIRE(disableString.skill.autoinvoke == std::optional<bool>(false));
  const auto disableOne = parsed(parseFrontmatter("disable-model-invocation: 1"));
  REQUIRE(disableOne.skill.autoinvoke == std::optional<bool>(false));
  const auto disableZero = parsed(parseFrontmatter("disable-model-invocation: 0"));
  REQUIRE(disableZero.skill.autoinvoke == std::nullopt);
  const auto disableOther = parsed(parseFrontmatter("disable-model-invocation: 2"));
  REQUIRE(disableOther.skill.autoinvoke == std::nullopt);
}

TEST_CASE("skill file frontmatter type errors are skipped with an issue", "[skill-file]") {
  const auto badName = parseFrontmatter("name: 123");
  REQUIRE(std::holds_alternative<sf::SkippedFrontmatter>(badName));
  const auto &nameSkip = std::get<sf::SkippedFrontmatter>(badName);
  REQUIRE(nameSkip.issue.issues.size() == 1);
  REQUIRE(nameSkip.issue.issues[0].path == "name");

  const auto badDescription = parseFrontmatter("description: 123");
  REQUIRE(std::holds_alternative<sf::SkippedFrontmatter>(badDescription));
  const auto &descriptionSkip = std::get<sf::SkippedFrontmatter>(badDescription);
  REQUIRE(descriptionSkip.issue.issues.size() == 1);
  REQUIRE(descriptionSkip.issue.issues[0].path == "description");

  const auto both = parseFrontmatter("name: 123\ndescription: false");
  REQUIRE(std::holds_alternative<sf::SkippedFrontmatter>(both));
  REQUIRE(std::get<sf::SkippedFrontmatter>(both).issue.issues.size() == 2);

  const auto nullName = parseFrontmatter("name: null");
  REQUIRE(std::holds_alternative<sf::SkippedFrontmatter>(nullName));
}

TEST_CASE("skill file ids derive from flat files, nested directories and suffix handling", "[skill-file]") {
  const auto flat = parsed(sf::parse("/repo/skills", "/repo/skills/review.md", "# review"));
  REQUIRE(flat.skill.id == "review");
  REQUIRE(flat.skill.name == "review");

  const auto otherName = parsed(sf::parse("/repo/skills", "/repo/skills/sub/review.md", "# review"));
  REQUIRE(otherName.skill.id == "sub");

  const auto rootDirectory = parsed(sf::parse("/repo/skills", "/repo/skills/SKILL.md", "# root"));
  REQUIRE(rootDirectory.skill.id == "skills");

  const auto dotSuffix = parsed(sf::parse("/repo/skills", "/repo/skills/.md", "# dot"));
  REQUIRE(dotSuffix.skill.id == ".md");

  const auto unknownName = parsed(parseFrontmatter("description: Desc only"));
  REQUIRE(unknownName.skill.id == "deploy");
  REQUIRE(unknownName.skill.name == "deploy");
  REQUIRE(unknownName.skill.description == std::optional<std::string>("Desc only"));
  REQUIRE(unknownName.skill.autoinvoke == std::nullopt);
}

TEST_CASE("skill file parse uses the markdown body after frontmatter", "[skill-file]") {
  const auto result = sf::parse("/repo/skills", "/repo/skills/deploy/SKILL.md",
                                "---\nname: Deploy\n---\n\n# Deploy\n\nSteps.\n");
  const auto &skill = parsed(result).skill;
  REQUIRE(skill.content == "\n# Deploy\n\nSteps.\n");
  REQUIRE(skill.name == "Deploy");
  REQUIRE(skill.path == "/repo/skills/deploy/SKILL.md");
}

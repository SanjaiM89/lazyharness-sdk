#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <optional>
#include <string>
#include <vector>

#include "../support/instructions_harness.hpp"
#include "schema/reference.hpp"
#include "schema/reference_instructions.hpp"

namespace {

using lazycode::schema::reference::Info;
using lazycode::schema::reference::LocalSource;
using lazycode::schema::reference_instructions::Service;
using lazycode::test::instructions::Generation;
using lazycode::test::instructions::readInitial;
using lazycode::test::instructions::readUpdate;

Info makeReference(const std::string &name, std::optional<std::string> description) {
  Info info;
  info.name = name;
  info.path = "/" + name;
  info.description = description;
  info.source = LocalSource{"/" + name, description, std::nullopt};
  return info;
}

}  // namespace

TEST_CASE("lists available references in the instructions", "[reference-instructions]") {
  const Service service{[]{ return std::vector<Info>{makeReference("docs", std::string("Use for product documentation"))}; }};
  const Generation generation = readInitial(service.load());

  REQUIRE_THAT(generation.text, Catch::Matchers::ContainsSubstring("<available_references>"));
  REQUIRE_THAT(generation.text, Catch::Matchers::ContainsSubstring("<name>docs</name>"));
  REQUIRE_THAT(generation.text, Catch::Matchers::ContainsSubstring("<path>/docs</path>"));
  REQUIRE_THAT(generation.text,
               Catch::Matchers::ContainsSubstring("<description>Use for product documentation</description>"));
}

TEST_CASE("omits instructions when no references are available", "[reference-instructions]") {
  const Service service{[] { return std::vector<Info>{}; }};
  REQUIRE(readInitial(service.load()).text == "");
}

TEST_CASE("omits references without descriptions", "[reference-instructions]") {
  const Service service{[] { return std::vector<Info>{makeReference("docs", std::nullopt)}; }};
  REQUIRE(readInitial(service.load()).text == "");
}

TEST_CASE("announces added, changed, and removed references in one delta", "[reference-instructions]") {
  std::vector<Info> references = {
      makeReference("docs", std::string("Use for product documentation")),
      makeReference("legacy", std::string("Use for old code")),
  };
  const Service service{[&references] { return references; }};

  const Generation initialized = readInitial(service.load());
  references = {
      makeReference("docs", std::string("Use for API documentation")),
      makeReference("examples", std::string("Use for examples")),
  };
  const Generation updated = readUpdate(service.load(), initialized);

  const std::string expected =
      "New project references are available in addition to those previously listed:\n"
      "  <reference>\n"
      "    <name>examples</name>\n"
      "    <path>/examples</path>\n"
      "    <description>Use for examples</description>\n"
      "  </reference>\n"
      "The following project references have changed. Each entry replaces the previously listed reference with the same name:\n"
      "  <reference>\n"
      "    <name>docs</name>\n"
      "    <path>/docs</path>\n"
      "    <description>Use for API documentation</description>\n"
      "  </reference>\n"
      "The following project references are no longer available and must not be used: legacy.";
  REQUIRE(updated.changed);
  REQUIRE(updated.text == expected);
}

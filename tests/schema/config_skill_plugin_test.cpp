#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include "schema/config_skill_plugin.hpp"

using namespace lazycode::schema;

namespace {

namespace csp = lazycode::schema::config_skill_plugin;

config::Document documentSkills(const std::vector<std::string> &skills, std::optional<std::string> path = std::nullopt) {
  config::Document document;
  document.path = std::move(path);
  config::Info info;
  info.skills = skills;
  document.info = std::move(info);
  return document;
}

std::string skillFile(const std::string &name, const std::string &description) {
  return "---\nname: " + name + "\ndescription: " + description + "\n---\n# " + name;
}

}  // namespace

TEST_CASE("maps config entry types to skill directories", "[config-skill-plugin]") {
  const std::vector<config::Entry> entries{
      config::Directory{"/tmp/opencode"},
      documentSkills({"~/shared", "./relative"}),
  };
  const auto sources = csp::resolve(entries, "/tmp/home", "/tmp/project");
  REQUIRE(sources.size() == 4);
  CHECK(std::get<skill::DirectorySource>(sources[0]).path == "/tmp/opencode/skill");
  CHECK(std::get<skill::DirectorySource>(sources[1]).path == "/tmp/opencode/skills");
  CHECK(std::get<skill::DirectorySource>(sources[2]).path == "/tmp/home/shared");
  CHECK(std::get<skill::DirectorySource>(sources[3]).path == "/tmp/project/relative");

  const csp::CompatibilityRoots roots{{"/tmp/claude"}, {"/tmp/agents"}};
  const auto compatibility = csp::compatibilityDirectories(roots);
  REQUIRE(compatibility.size() == 2);
  CHECK(compatibility[0] == "/tmp/claude/skills");
  CHECK(compatibility[1] == "/tmp/agents/skills");
}

TEST_CASE("resolves URL, relative, absolute and duplicate skill sources", "[config-skill-plugin]") {
  const std::vector<config::Entry> entries{
      documentSkills({"https://example.test/skills/", "http://example.test/other",
                      "file:///tmp/ignored", "/abs/skills", "./relative", "relative", "~/shared"}),
      documentSkills({"https://example.test/skills/", "./relative"}),
  };
  const auto sources = csp::resolve(entries, "/home/user", "/project");
  REQUIRE(sources.size() == 6);
  CHECK(std::get<skill::UrlSource>(sources[0]).url == "https://example.test/skills/");
  CHECK(std::get<skill::UrlSource>(sources[1]).url == "http://example.test/other");
  CHECK(std::get<skill::DirectorySource>(sources[2]).path == "/project/file:/tmp/ignored");
  CHECK(std::get<skill::DirectorySource>(sources[3]).path == "/abs/skills");
  CHECK(std::get<skill::DirectorySource>(sources[4]).path == "/project/relative");
  CHECK(std::get<skill::DirectorySource>(sources[5]).path == "/home/user/shared");
}

TEST_CASE("loads directory and individual downloaded skill roots with later-source precedence",
          "[config-skill-plugin]") {
  const auto sources = csp::resolve({documentSkills({"https://example.test/skills/"})}, "/home", "/project");
  REQUIRE(sources.size() == 1);

  std::vector<std::string> pulls;
  const csp::Pull pull = [&](const std::string &url) -> std::optional<std::vector<std::string>> {
    pulls.push_back(url);
    return std::vector<std::string>{"/tmp/second/deploy", "/tmp/second/review"};
  };
  const csp::Scan scan = [](const std::string &directory) {
    return std::vector<std::string>{directory + "/SKILL.md"};
  };
  const csp::ReadFile readFile = [](const std::string &filepath) -> std::optional<std::string> {
    if (filepath.find("deploy") != std::string::npos) return skillFile("deploy", "Deploy");
    if (filepath.find("review") != std::string::npos) return skillFile("review", "Second");
    return std::nullopt;
  };

  const csp::LoadResult loaded = csp::loadAll(sources, pull, scan, readFile);
  CHECK(loaded.complete);
  REQUIRE(loaded.skills.size() == 2);
  CHECK(loaded.skills[0].id == "deploy");
  CHECK(loaded.skills[0].description == std::optional<std::string>("Deploy"));
  CHECK(loaded.skills[1].id == "review");
  CHECK(loaded.skills[1].description == std::optional<std::string>("Second"));
  CHECK(pulls == std::vector<std::string>{"https://example.test/skills/"});

  const auto directorySources = csp::resolve({documentSkills({"/tmp/first", "https://example.test/skills/"})},
                                             "/home", "/project");
  const csp::Scan directoryScan = [](const std::string &directory) {
    if (directory == "/tmp/first") return std::vector<std::string>{"/tmp/first/review/SKILL.md"};
    return std::vector<std::string>{"/tmp/second/deploy/SKILL.md", "/tmp/second/review/SKILL.md"};
  };
  const csp::ReadFile directoryRead = [](const std::string &filepath) -> std::optional<std::string> {
    if (filepath.find("/first/") != std::string::npos) return skillFile("review", "First");
    if (filepath.find("deploy") != std::string::npos) return skillFile("deploy", "Deploy");
    return skillFile("review", "Second");
  };
  const csp::LoadResult merged = csp::loadAll(directorySources, pull, directoryScan, directoryRead);
  REQUIRE(merged.skills.size() == 2);
  CHECK(merged.skills[0].id == "review");
  CHECK(merged.skills[0].description == std::optional<std::string>("Second"));
  CHECK(merged.skills[1].id == "deploy");
}

TEST_CASE("keeps directory skills when a URL source fails", "[config-skill-plugin]") {
  const auto sources = csp::resolve({documentSkills({"/tmp/review", "https://unreachable.example.test/skills/"})},
                                    "/home", "/project");
  REQUIRE(sources.size() == 2);
  const csp::Pull failing = [](const std::string &) -> std::optional<std::vector<std::string>> {
    throw std::runtime_error("failed to pull");
  };
  const csp::Scan scan = [](const std::string &directory) {
    return std::vector<std::string>{directory + "/SKILL.md"};
  };
  const csp::ReadFile readFile = [](const std::string &) -> std::optional<std::string> {
    return skillFile("review", "Available");
  };

  const csp::LoadResult loaded = csp::loadAll(sources, failing, scan, readFile);
  CHECK_FALSE(loaded.complete);
  REQUIRE(loaded.skills.size() == 1);
  CHECK(loaded.skills[0].description == std::optional<std::string>("Available"));

  const csp::Pull empty = [](const std::string &) -> std::optional<std::vector<std::string>> {
    return std::vector<std::string>{};
  };
  const csp::LoadResult emptyPull = csp::load(sources[1], empty, scan, readFile);
  CHECK_FALSE(emptyPull.complete);
  CHECK(emptyPull.skills.empty());
}

TEST_CASE("skips empty, unreadable and malformed skill files", "[config-skill-plugin]") {
  const skill::Source source = skill::DirectorySource{"/skills"};
  const csp::Scan scan = [](const std::string &) {
    return std::vector<std::string>{"/skills/empty/SKILL.md", "/skills/missing/SKILL.md",
                                    "/skills/broken/SKILL.md", "/skills/good/SKILL.md"};
  };
  const csp::ReadFile readFile = [](const std::string &filepath) -> std::optional<std::string> {
    if (filepath.find("/empty/") != std::string::npos) return std::string();
    if (filepath.find("/missing/") != std::string::npos) return std::nullopt;
    if (filepath.find("/broken/") != std::string::npos) {
      return std::string("---\ndescription: foo: bar\nmetadata: [\n---\n# broken");
    }
    return skillFile("good", "Good");
  };

  const csp::LoadResult loaded = csp::load(source, {}, scan, readFile);
  CHECK(loaded.complete);
  REQUIRE(loaded.skills.size() == 1);
  CHECK(loaded.skills[0].id == "good");
  CHECK(loaded.skills[0].path == "/skills/good/SKILL.md");
}

TEST_CASE("finds the first missing source directory and compatibility changes", "[config-skill-plugin]") {
  const std::set<std::string> existing{"/tmp/project", "/tmp/project/existing"};
  const csp::DirectoryCheck isDir = [&](const std::string &path) { return existing.contains(path); };
  CHECK(csp::firstMissing("/tmp/project/generated/skills", isDir) ==
        std::optional<std::string>("/tmp/project/generated"));
  CHECK(csp::firstMissing("/tmp/project/existing/skills", isDir) ==
        std::optional<std::string>("/tmp/project/existing/skills"));
  CHECK_FALSE(csp::firstMissing("/", isDir).has_value());

  const csp::CompatibilityRoots roots{{"/tmp/claude"}, {"/tmp/agents"}};
  CHECK(csp::isCompatibilitySource(roots, "/tmp/claude/skills/a/SKILL.md"));
  CHECK(csp::isCompatibilitySource(roots, "/tmp/agents/skills/a/SKILL.md"));
  CHECK(csp::isCompatibilitySource(roots, "/other/.claude"));
  CHECK(csp::isCompatibilitySource(roots, "/other/.agents"));
  CHECK_FALSE(csp::isCompatibilitySource(roots, "/tmp/project/skills/a/SKILL.md"));
}

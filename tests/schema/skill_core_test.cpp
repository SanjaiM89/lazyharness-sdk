#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "schema/skill_core.hpp"
#include "schema/skill_discovery.hpp"

using namespace lazycode::schema;

namespace {

skill::Info skillInfo(const std::string &id, const std::string &path, const std::string &content = "# skill") {
  return skill::Info{id, id, std::nullopt, std::nullopt, path, content};
}

}  // namespace

TEST_CASE("parses skill:// paths into an ID, a file and the canonical URI", "[skill-core]") {
  const auto address = skill_core::parseAddress("skill://docs:pdf/references/FORMS.md");
  REQUIRE(address.has_value());
  CHECK(address->id == "docs:pdf");
  REQUIRE(address->file.has_value());
  CHECK(*address->file == "references/FORMS.md");
  CHECK(address->uri == "skill://docs:pdf/references/FORMS.md");
  CHECK(skill_core::parseAddress("skill://docs:pdf/references/")->uri == "skill://docs:pdf/references");
  CHECK(skill_core::parseAddress("skill://docs:pdf/")->uri == "skill://docs:pdf");
  const auto folder = skill_core::parseAddress("skill://docs:pdf");
  REQUIRE(folder.has_value());
  CHECK_FALSE(folder->file.has_value());
  CHECK(folder->uri == "skill://docs:pdf");
}

TEST_CASE("refuses anything that isn't a safe skill:// path", "[skill-core]") {
  for (const std::string value : {
           "/skills/pdf/SKILL.md",
           "skill://",
           "skill://../x",
           "skill://pdf/../secret",
           "skill://pdf/a\\b",
       }) {
    CHECK_FALSE(skill_core::parseAddress(value).has_value());
  }
}

TEST_CASE("accepts paths inside a skill's folder and nothing else", "[skill-core]") {
  REQUIRE(skill_core::parseFilePath("references/FORMS.md") == std::optional<std::string>("references/FORMS.md"));
  for (const std::string value : {
           "",
           ".",
           "../secret",
           "a/../../b",
           "%2e%2e/x",
           "a#b",
           "a?b",
           "/etc/passwd",
           "C:\\x",
           "https://x/y",
           "a\\b",
       }) {
    CHECK_FALSE(skill_core::parseFilePath(value).has_value());
  }
}

TEST_CASE("skill URI, location and safe discovery helpers", "[skill-core]") {
  CHECK(skill_core::uri("docs:pdf") == "skill://docs:pdf");
  CHECK(skill_core::uri("docs:pdf", "references/FORMS.md") == "skill://docs:pdf/references/FORMS.md");
  CHECK(skill_core::uri("docs:pdf", "") == "skill://docs:pdf");
  CHECK(skill_core::isUri("skill://docs"));
  CHECK_FALSE(skill_core::isUri("docs"));

  CHECK(skill_discovery::isSafeSegment("docs:pdf"));
  CHECK_FALSE(skill_discovery::isSafeSegment("."));
  CHECK_FALSE(skill_discovery::isSafeSegment(".."));
  CHECK_FALSE(skill_discovery::isSafeSegment("a/b"));
  CHECK_FALSE(skill_discovery::isSafeSegment("a\\b"));
  CHECK(skill_discovery::isSafeRelativePath("references/FORMS.md"));
  CHECK(skill_discovery::isSafeRelativePath("references/with%20space.md"));
  CHECK_FALSE(skill_discovery::isSafeRelativePath("references/%2e%2e/secret"));
  CHECK_FALSE(skill_discovery::isSafeRelativePath("references//FORMS.md"));

  const auto disk = skill_core::locate(skillInfo("pdf", "/skills/pdf/SKILL.md"));
  REQUIRE(std::holds_alternative<skill_core::DiskLocation>(disk));
  CHECK(std::get<skill_core::DiskLocation>(disk).directory == "/skills/pdf");
  const auto virtualLocation = skill_core::locate(skillInfo("pdf", "skill://pdf"));
  CHECK(std::holds_alternative<skill_core::VirtualLocation>(virtualLocation));
}

TEST_CASE("skill model output uses disk and virtual base directories", "[skill-core]") {
  const auto disk = skillInfo("pdf", "/skills/pdf/SKILL.md", "  # PDF \n");
  const std::string diskOutput = skill_core::toModelOutput(disk, {"/skills/pdf/scripts/a.sh"});
  CHECK(diskOutput ==
        "<skill_content name=\"pdf\">\n"
        "# Skill: pdf\n\n"
        "# PDF\n\n"
        "Base directory for this skill: /skills/pdf\n"
        "Relative paths in this skill (e.g., scripts/, reference/) are relative to this base directory.\n"
        "Note: file list is sampled.\n\n"
        "<skill_files>\n"
        "<file>/skills/pdf/scripts/a.sh</file>\n"
        "</skill_files>\n"
        "</skill_content>");

  const auto remote = skillInfo("docs", "skill://docs", "# docs");
  const std::string remoteOutput = skill_core::toModelOutput(remote, {"skill://docs/references/a.md"});
  CHECK(remoteOutput.find("Base directory for this skill: skill://docs\n") != std::string::npos);
  CHECK(remoteOutput.find("<file>skill://docs/references/a.md</file>") != std::string::npos);
}

TEST_CASE("prepare lists sorted virtual and disk skill files and limits to ten", "[skill-core]") {
  const auto remote = skillInfo("docs", "skill://docs", "# docs");
  const auto virtualPrepared =
      skill_core::prepare(remote, std::vector<std::string>{"references/b.md", "SKILL.md", "a.md"});
  CHECK(virtualPrepared.directory == "skill://docs");
  CHECK(virtualPrepared.output.find("<file>skill://docs/a.md</file>\n"
                                    "<file>skill://docs/references/b.md</file>") != std::string::npos);
  CHECK(virtualPrepared.output.find("SKILL.md") == std::string::npos);

  std::vector<std::string> diskFiles;
  diskFiles.push_back("/skills/pdf/scripts/b.sh");
  diskFiles.push_back("/skills/pdf/SKILL.md");
  for (int index = 0; index < 12; ++index) {
    diskFiles.push_back("/skills/pdf/f" + std::to_string(index) + ".md");
  }
  std::string scannedDirectory;
  std::string scannedPattern;
  const skill_core::Scan scan = [&](const std::string &directory, const std::string &pattern) {
    scannedDirectory = directory;
    scannedPattern = pattern;
    return diskFiles;
  };
  const auto disk = skillInfo("pdf", "/skills/pdf/SKILL.md", "# pdf");
  const auto diskPrepared = skill_core::prepare(disk, std::nullopt, scan);
  CHECK(scannedDirectory == "/skills/pdf");
  CHECK(scannedPattern == "**/*");
  CHECK(diskPrepared.directory == "/skills/pdf");
  CHECK(diskPrepared.output.find("<file>/skills/pdf/SKILL.md</file>") == std::string::npos);
  CHECK(diskPrepared.output.find("<file>/skills/pdf/f0.md</file>") != std::string::npos);
  CHECK(diskPrepared.output.find("<file>/skills/pdf/f10.md</file>") != std::string::npos);
  CHECK(diskPrepared.output.find("<file>/skills/pdf/f7.md</file>") != std::string::npos);
  CHECK(diskPrepared.output.find("<file>/skills/pdf/f8.md</file>") == std::string::npos);
  CHECK(diskPrepared.output.find("<file>/skills/pdf/f9.md</file>") == std::string::npos);
  CHECK(diskPrepared.output.find("<file>/skills/pdf/scripts/b.sh</file>") == std::string::npos);

  bool called = false;
  const skill_core::Scan fail = [&](const std::string &, const std::string &) {
    called = true;
    return std::vector<std::string>{};
  };
  const auto other = skillInfo("pdf", "/skills/pdf/README.md", "# pdf");
  const auto otherPrepared = skill_core::prepare(other, std::nullopt, fail);
  CHECK_FALSE(called);
  CHECK(otherPrepared.output.find("<skill_files>\n</skill_files>") != std::string::npos);
}

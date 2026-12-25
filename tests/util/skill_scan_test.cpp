#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "util/fs_util.hpp"
#include "util/skill_scan.hpp"

namespace fs = std::filesystem;
using namespace lazycode::util;

namespace {

struct TempDir {
  fs::path path;

  TempDir() {
    std::string pattern = (fs::temp_directory_path() / "lazycode-skill-scan-XXXXXX").string();
    std::vector<char> buffer(pattern.begin(), pattern.end());
    buffer.push_back('\0');
    const char *created = ::mkdtemp(buffer.data());
    REQUIRE(created != nullptr);
    path = created;
  }
  TempDir(const TempDir &) = delete;
  TempDir &operator=(const TempDir &) = delete;
  ~TempDir() {
    std::error_code error;
    fs::remove_all(path, error);
  }
};

void touch(const fs::path &file, const std::string &content = "x") {
  fs::create_directories(file.parent_path());
  std::ofstream output(file, std::ios::binary | std::ios::trunc);
  output << content;
}

}  // namespace

TEST_CASE("SkillScan lists skill files and root markdown files", "[skill-scan]") {
  TempDir tmp;
  const fs::path root = tmp.path / "root";
  touch(root / "top.md");
  touch(root / "notes.txt");
  touch(root / "alpha" / "SKILL.md");
  touch(root / "alpha" / "other.md");
  touch(root / "beta" / "nested" / "SKILL.md");
  touch(root / "beta" / "readme.md");

  const auto found = skill_scan::scan(root.string());
  REQUIRE(found == std::vector<std::string>{root.string() + "/alpha/SKILL.md", root.string() + "/beta/nested/SKILL.md",
                                            root.string() + "/top.md"});
  for (const std::string &path : found) REQUIRE(fs::path(path).is_absolute());
}

TEST_CASE("SkillScan skips hidden and ignored directories", "[skill-scan]") {
  TempDir tmp;
  const fs::path root = tmp.path / "root";
  touch(root / ".hidden" / "SKILL.md");
  touch(root / ".git" / "SKILL.md");
  touch(root / "node_modules" / "pkg" / "SKILL.md");
  touch(root / "__pycache__" / "SKILL.md");
  touch(root / "good" / "SKILL.md");

  REQUIRE(skill_scan::scan(root.string()) == std::vector<std::string>{root.string() + "/good/SKILL.md"});
  REQUIRE(skill_scan::ignore().size() == 8);
  REQUIRE(skill_scan::ignore()[5] == "**/{node_modules,.git,.venv,venv,__pycache__}/**");
  REQUIRE(skill_scan::ignore()[6] == "**/.*");
  REQUIRE(skill_scan::ignore()[7] == "**/.*/**");
}

TEST_CASE("SkillScan follows symbolic links to files and directories", "[skill-scan]") {
  TempDir tmp;
  const fs::path root = tmp.path / "root";
  const fs::path outside = tmp.path / "outside";
  touch(outside / "SKILL.md");
  fs::create_directories(root);
  fs::create_directory_symlink(outside, root / "linked");
  fs::create_symlink(tmp.path / "missing", root / "broken");
  touch(outside / "real.md");
  fs::create_symlink(outside / "real.md", root / "root-link.md");

  const auto found = skill_scan::scan(root.string());
  REQUIRE(found == std::vector<std::string>{root.string() + "/linked/SKILL.md", root.string() + "/root-link.md"});
}

TEST_CASE("SkillScan stops descending after MAX_DEPTH", "[skill-scan]") {
  TempDir tmp;
  const fs::path root = tmp.path / "root";
  const fs::path deep = root / "a" / "b" / "c" / "d" / "e" / "f";
  touch(deep / "SKILL.md");
  const fs::path deeper = deep / "g";
  touch(deeper / "SKILL.md");
  REQUIRE(skill_scan::MAX_DEPTH == 6);

  const auto found = skill_scan::scan(root.string());
  REQUIRE(found == std::vector<std::string>{(deep / "SKILL.md").string()});
}

TEST_CASE("SkillScan treats unreadable directories as empty and unknown stats as unusable", "[skill-scan]") {
  fs_util::Hooks hooks;
  hooks.readDirectoryEntries = [](const std::string &path) -> std::vector<fs_util::DirectoryEntry> {
    if (path == "/root") {
      return {
          fs_util::DirectoryEntry{.name = "SKILL.md", .type = fs_util::DirectoryEntry::Type::SymbolicLink},
          fs_util::DirectoryEntry{.name = "denied", .type = fs_util::DirectoryEntry::Type::Directory},
          fs_util::DirectoryEntry{.name = "docs", .type = fs_util::DirectoryEntry::Type::SymbolicLink},
      };
    }
    if (path == "/root/denied") throw fs_util::PlatformError("PermissionDenied", "EACCES", "readDirectoryEntries", path);
    if (path == "/root/docs") {
      return {fs_util::DirectoryEntry{.name = "guide.md", .type = fs_util::DirectoryEntry::Type::File}};
    }
    return {};
  };
  hooks.stat = [](const std::string &path) -> fs_util::DirectoryEntry::Type {
    if (path == "/root/SKILL.md") return fs_util::DirectoryEntry::Type::File;
    if (path == "/root/docs") return fs_util::DirectoryEntry::Type::Directory;
    throw fs_util::PlatformError("NotFound", "ENOENT", "stat", path);
  };
  const fs_util::Service fs(hooks);
  REQUIRE(skill_scan::scan("/root", fs) == std::vector<std::string>{"/root/SKILL.md"});
}

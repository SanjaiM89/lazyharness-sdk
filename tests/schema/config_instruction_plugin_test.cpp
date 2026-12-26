#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "schema/config_instruction_plugin.hpp"

using namespace lazycode::schema;

namespace {

namespace cip = lazycode::schema::config_instruction_plugin;
namespace fs_util = lazycode::util::fs_util;

using Type = fs_util::DirectoryEntry::Type;

config::Document documentInstructions(std::optional<std::vector<std::string>> instructions,
                                      std::optional<std::string> path = std::nullopt) {
  config::Document document;
  document.path = std::move(path);
  config::Info info;
  info.instructions = std::move(instructions);
  document.info = std::move(info);
  return document;
}

}  // namespace

TEST_CASE("detects HTTP(S) instruction URLs and missing or denied errors", "[config-instruction-plugin]") {
  CHECK(cip::isUrl("https://example.test/AGENTS.md"));
  CHECK(cip::isUrl("http://example.test/notes.md"));
  CHECK(cip::isUrl("HTTPS://example.test/AGENTS.md"));
  CHECK_FALSE(cip::isUrl("file:///tmp/AGENTS.md"));
  CHECK_FALSE(cip::isUrl("ftp://example.test/AGENTS.md"));
  CHECK_FALSE(cip::isUrl("/project/AGENTS.md"));
  CHECK_FALSE(cip::isUrl("./AGENTS.md"));
  CHECK_FALSE(cip::isUrl("not a url"));

  CHECK(cip::isMissingOrDenied(fs_util::PlatformError("NotFound", "ENOENT", "stat", "/x")));
  CHECK(cip::isMissingOrDenied(fs_util::PlatformError("PermissionDenied", "EACCES", "stat", "/x")));
  CHECK(cip::isMissingOrDenied(fs_util::PlatformError("Unknown", "EPERM", "stat", "/x")));
  CHECK(cip::isMissingOrDenied(fs_util::PlatformError("Unknown", "ENOTDIR", "stat", "/x")));
  CHECK(cip::isMissingOrDenied(fs_util::PlatformError("Unknown", "EISDIR", "stat", "/x")));
  CHECK_FALSE(cip::isMissingOrDenied(fs_util::PlatformError("Unknown", "EIO", "stat", "/x")));
  CHECK_FALSE(cip::isMissingOrDenied(fs_util::PlatformError("Unknown", "EACCES", "stat", "/x")));
}

TEST_CASE("reads host instruction files with size bounds and error classification",
          "[config-instruction-plugin]") {
  const cip::Stat fileStat = [](const std::string &) {
    return cip::HostFileStat{Type::File, 5};
  };
  const cip::ReadBytes fiveBytes = [](const std::string &, uint64_t maxBytes) {
    CHECK(maxBytes == cip::MAX_BYTES + 1);
    return std::vector<unsigned char>{'h', 'e', 'l', 'l', 'o'};
  };

  const auto loaded = cip::readHostFile("/instructions/AGENTS.md", fileStat, fiveBytes);
  REQUIRE(std::holds_alternative<session_cwd_instructions::File>(loaded));
  const auto &file = std::get<session_cwd_instructions::File>(loaded);
  CHECK(file.path == "/instructions/AGENTS.md");
  CHECK(file.content == "hello");

  const auto missingStat = [](const std::string &) -> cip::HostFileStat {
    throw fs_util::PlatformError("NotFound", "ENOENT", "stat", "/missing");
  };
  CHECK(std::holds_alternative<cip::HostFileMissing>(cip::readHostFile("/missing", missingStat, fiveBytes)));

  const auto deniedStat = [](const std::string &) -> cip::HostFileStat {
    throw fs_util::PlatformError("PermissionDenied", "EACCES", "stat", "/denied");
  };
  CHECK(std::holds_alternative<cip::HostFileMissing>(cip::readHostFile("/denied", deniedStat, fiveBytes)));

  const auto notDirStat = [](const std::string &) -> cip::HostFileStat {
    throw fs_util::PlatformError("Unknown", "ENOTDIR", "stat", "/file/parent");
  };
  CHECK(std::holds_alternative<cip::HostFileMissing>(
      cip::readHostFile("/file/parent", notDirStat, fiveBytes)));

  const auto dirStat = [](const std::string &) -> cip::HostFileStat {
    throw fs_util::PlatformError("Unknown", "EISDIR", "stat", "/dir");
  };
  CHECK(std::holds_alternative<cip::HostFileMissing>(cip::readHostFile("/dir", dirStat, fiveBytes)));

  const auto brokenStat = [](const std::string &) -> cip::HostFileStat {
    throw fs_util::PlatformError("Unknown", "EIO", "stat", "/broken");
  };
  CHECK(std::holds_alternative<lazycode::util::instructions::Unavailable>(
      cip::readHostFile("/broken", brokenStat, fiveBytes)));

  bool readCalled = false;
  const cip::ReadBytes countingRead = [&](const std::string &, uint64_t) {
    readCalled = true;
    return std::vector<unsigned char>{};
  };
  const cip::Stat directoryStat = [](const std::string &) {
    return cip::HostFileStat{Type::Directory, 4096};
  };
  CHECK(std::holds_alternative<cip::HostFileMissing>(
      cip::readHostFile("/directory", directoryStat, countingRead)));
  const cip::Stat oversizedStat = [](const std::string &) {
    return cip::HostFileStat{Type::File, cip::MAX_BYTES + 1};
  };
  CHECK(std::holds_alternative<cip::HostFileMissing>(
      cip::readHostFile("/oversized", oversizedStat, countingRead)));
  CHECK_FALSE(readCalled);

  const auto missingRead = [](const std::string &, uint64_t) -> std::vector<unsigned char> {
    throw fs_util::PlatformError("NotFound", "ENOENT", "read", "/gone");
  };
  CHECK(std::holds_alternative<cip::HostFileMissing>(
      cip::readHostFile("/gone", fileStat, missingRead)));
  const auto deniedRead = [](const std::string &, uint64_t) -> std::vector<unsigned char> {
    throw fs_util::PlatformError("PermissionDenied", "EACCES", "read", "/denied");
  };
  CHECK(std::holds_alternative<cip::HostFileMissing>(
      cip::readHostFile("/denied", fileStat, deniedRead)));
  const auto brokenRead = [](const std::string &, uint64_t) -> std::vector<unsigned char> {
    throw fs_util::PlatformError("Unknown", "EIO", "read", "/broken");
  };
  CHECK(std::holds_alternative<lazycode::util::instructions::Unavailable>(
      cip::readHostFile("/broken", fileStat, brokenRead)));

  const cip::Stat exactStat = [](const std::string &) {
    return cip::HostFileStat{Type::File, cip::MAX_BYTES};
  };
  const cip::ReadBytes exactRead = [](const std::string &, uint64_t) {
    return std::vector<unsigned char>(cip::MAX_BYTES, static_cast<unsigned char>('x'));
  };
  const auto exact = cip::readHostFile("/exact", exactStat, exactRead);
  REQUIRE(std::holds_alternative<session_cwd_instructions::File>(exact));
  CHECK(std::get<session_cwd_instructions::File>(exact).content.size() == cip::MAX_BYTES);

  const cip::ReadBytes tooMany = [](const std::string &, uint64_t) {
    return std::vector<unsigned char>(cip::MAX_BYTES + 1, static_cast<unsigned char>('x'));
  };
  CHECK(std::holds_alternative<cip::HostFileMissing>(
      cip::readHostFile("/just-over", exactStat, tooMany)));

  const cip::Stat emptyStat = [](const std::string &) {
    return cip::HostFileStat{Type::File, 0};
  };
  const cip::ReadBytes emptyRead = [](const std::string &, uint64_t) {
    return std::vector<unsigned char>{};
  };
  const auto empty = cip::readHostFile("/empty", emptyStat, emptyRead);
  REQUIRE(std::holds_alternative<session_cwd_instructions::File>(empty));
  CHECK(std::get<session_cwd_instructions::File>(empty).content.empty());
}

TEST_CASE("matches configured instruction patterns", "[config-instruction-plugin]") {
  struct ScanCall {
    std::string pattern;
    std::optional<std::string> cwd;
  };
  struct GlobCall {
    std::string pattern;
    std::string start;
    std::string stop;
  };

  std::vector<ScanCall> scans;
  std::vector<GlobCall> globs;
  const cip::MatchScan scan = [&](const std::string &pattern, const std::optional<std::string> &cwd) {
    scans.push_back(ScanCall{pattern, cwd});
    return std::vector<std::string>{"/found/" + pattern};
  };
  const cip::MatchGlobUp globUp = [&](const std::string &pattern, const std::string &start,
                                      const std::string &stop) {
    globs.push_back(GlobCall{pattern, start, stop});
    return std::vector<std::string>{"/globbed/" + pattern};
  };
  const cip::IsDir isDir = [](const std::string &path) {
    return path == "/home/user" || path == "/project/docs";
  };
  const cip::MatchContext base{"/home/user", false, "/project/sub", "/project", true, "/home/user/.config/opencode"};

  const auto tildeLiteral = cip::match("~/AGENTS.md", base, isDir, scan, globUp);
  REQUIRE(scans.size() == 1);
  CHECK(scans[0].pattern == "AGENTS.md");
  CHECK(scans[0].cwd == std::optional<std::string>{"/home/user"});
  CHECK(tildeLiteral == std::vector<std::string>{"/found/AGENTS.md"});

  scans.clear();
  const auto tildeGlob = cip::match("~/notes/**/*.md", base, isDir, scan, globUp);
  REQUIRE(scans.size() == 1);
  CHECK(scans[0].pattern == "/home/user/notes/**/*.md");
  CHECK_FALSE(scans[0].cwd.has_value());
  CHECK(tildeGlob == std::vector<std::string>{"/found//home/user/notes/**/*.md"});

  scans.clear();
  const auto absoluteLiteral = cip::match("/project/docs/*.md", base, isDir, scan, globUp);
  REQUIRE(scans.size() == 1);
  CHECK(scans[0].pattern == "*.md");
  CHECK(scans[0].cwd == std::optional<std::string>{"/project/docs"});
  CHECK(absoluteLiteral == std::vector<std::string>{"/found/*.md"});

  scans.clear();
  const auto absoluteGlob = cip::match("/project/missing/**/*.md", base, isDir, scan, globUp);
  REQUIRE(scans.size() == 1);
  CHECK(scans[0].pattern == "/project/missing/**/*.md");
  CHECK_FALSE(scans[0].cwd.has_value());
  CHECK(absoluteGlob == std::vector<std::string>{"/found//project/missing/**/*.md"});

  cip::MatchContext project = base;
  project.project = true;
  const auto upward = cip::match("docs/*.md", project, isDir, scan, globUp);
  REQUIRE(globs.size() == 1);
  CHECK(globs[0].pattern == "docs/*.md");
  CHECK(globs[0].start == "/project/sub");
  CHECK(globs[0].stop == "/project");
  CHECK(upward == std::vector<std::string>{"/globbed/docs/*.md"});

  cip::MatchContext global = base;
  global.discoveryGlobal = true;
  scans.clear();
  const auto globalMatch = cip::match("docs/*.md", global, isDir, scan, globUp);
  REQUIRE(scans.size() == 1);
  CHECK(scans[0].pattern == "docs/*.md");
  CHECK(scans[0].cwd == std::optional<std::string>{"/home/user/.config/opencode"});
  CHECK(globalMatch == std::vector<std::string>{"/found/docs/*.md"});

  cip::MatchContext disabled = base;
  disabled.discoveryGlobal = false;
  scans.clear();
  const auto none = cip::match("docs/*.md", disabled, isDir, scan, globUp);
  CHECK(none.empty());
  CHECK(scans.empty());

  const cip::MatchScan failingScan = [](const std::string &,
                                        const std::optional<std::string> &) -> std::vector<std::string> {
    throw std::runtime_error("scan failed");
  };
  CHECK(cip::match("docs/*.md", global, isDir, failingScan, globUp).empty());
  CHECK(cip::match("/project/docs/*.md", base, isDir, failingScan, globUp).empty());
}

TEST_CASE("collects unique configured instruction sources across documents", "[config-instruction-plugin]") {
  std::vector<config::Entry> entries;
  entries.push_back(config::Directory{"/tmp/ignored"});
  entries.push_back(documentInstructions(std::vector<std::string>{"a.md", "b.md", "a.md"},
                                         "/project/opencode.jsonc"));
  entries.push_back(documentInstructions(std::nullopt));
  entries.push_back(documentInstructions(std::vector<std::string>{"b.md", "https://example.test/c.md"}));
  entries.push_back(documentInstructions(std::vector<std::string>{}));

  const auto sources = cip::instructionSources(entries);
  CHECK(sources == std::vector<std::string>{"a.md", "b.md", "https://example.test/c.md"});
  CHECK(cip::instructionSources({}).empty());
}

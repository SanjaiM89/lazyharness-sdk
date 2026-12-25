#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "util/fs_util.hpp"

using namespace lazycode::util;
using lazycode::schema::Json;
namespace fs = std::filesystem;

namespace {

std::string readFile(const fs::path &path) {
  std::ifstream input(path);
  std::stringstream buffer;
  buffer << input.rdbuf();
  return buffer.str();
}

}  // namespace

TEST_CASE("FSUtil queries paths", "[fs-util]") {
  const fs::path root = fs::temp_directory_path() / ("lazycode-fsutil-test-" + std::to_string(::getpid()));
  std::error_code ignored;
  fs::remove_all(root, ignored);
  fs::create_directories(root / "sub");
  { std::ofstream(root / "a.txt") << "hello"; }

  REQUIRE(fs_util::isDir(root.string()));
  REQUIRE(fs_util::isFile((root / "a.txt").string()));
  REQUIRE_FALSE(fs_util::isFile(root.string()));
  REQUIRE_FALSE(fs_util::isDir((root / "a.txt").string()));
  REQUIRE(fs_util::existsSafe((root / "a.txt").string()));
  REQUIRE_FALSE(fs_util::existsSafe((root / "missing").string()));
  REQUIRE_FALSE(fs_util::isDir((root / "missing").string()));

  REQUIRE(fs_util::readFileStringSafe((root / "a.txt").string()) == std::optional<std::string>("hello"));
  REQUIRE_FALSE(fs_util::readFileStringSafe((root / "missing").string()).has_value());

  fs_util::writeJson((root / "data.json").string(), Json{{"a", 1}});
  REQUIRE(readFile(root / "data.json") == "{\n  \"a\": 1\n}");
  REQUIRE(fs_util::readJson((root / "data.json").string()) == Json({{"a", 1}}));
  { std::ofstream(root / "bad.json") << "not json"; }
  REQUIRE_THROWS_AS(fs_util::readJson((root / "bad.json").string()), fs_util::FileSystemError);

  fs_util::writeWithDirs((root / "deep" / "nested" / "b.txt").string(), "nested");
  REQUIRE(readFile(root / "deep" / "nested" / "b.txt") == "nested");

  fs_util::ensureDir((root / "made").string());
  REQUIRE(fs_util::isDir((root / "made").string()));

  fs::remove_all(root, ignored);
}

TEST_CASE("FSUtil up and globUp walk parents", "[fs-util]") {
  const fs::path root = fs::temp_directory_path() / ("lazycode-fsutil-up-" + std::to_string(::getpid()));
  std::error_code ignored;
  fs::remove_all(root, ignored);
  fs::create_directories(root / "pkg" / "src");
  { std::ofstream(root / "pkg" / "marker.txt") << "x"; }
  { std::ofstream(root / "pkg" / "src" / "code.ts") << "x"; }
  { std::ofstream(root / "top.ts") << "x"; }

  const auto found = fs_util::findUp("marker.txt", (root / "pkg" / "src").string());
  REQUIRE(found == std::vector<std::string>{(root / "pkg" / "marker.txt").string()});

  const auto first =
      fs_util::up({.targets = {"code.ts"}, .start = (root / "pkg" / "src").string(), .mode = fs_util::UpMode::first});
  REQUIRE(first == std::vector<std::string>{(root / "pkg" / "src" / "code.ts").string()});

  const auto globbed = fs_util::globUp("**/*.ts", (root / "pkg" / "src").string(), root.string());
  REQUIRE(std::find(globbed.begin(), globbed.end(), (root / "pkg" / "src" / "code.ts").string()) != globbed.end());
  REQUIRE(std::find(globbed.begin(), globbed.end(), (root / "top.ts").string()) != globbed.end());

  REQUIRE(fs_util::contains(root.string(), (root / "pkg").string()));
  REQUIRE(fs_util::contains(root.string(), root.string()));
  REQUIRE_FALSE(fs_util::contains((root / "pkg").string(), root.string()));
  REQUIRE(fs_util::overlaps(root.string(), (root / "pkg" / "src").string()));
  REQUIRE_FALSE(fs_util::overlaps((root / "pkg").string(), (root / "top.ts").string()));

  fs::remove_all(root, ignored);
}

TEST_CASE("FSUtil mime types and ignored directories", "[fs-util]") {
  REQUIRE(fs_util::mimeType("a.ts") == "video/mp2t");
  REQUIRE(fs_util::mimeType("a/b.png") == "image/png");
  REQUIRE(fs_util::mimeType("data.json") == "application/json");
  REQUIRE(fs_util::mimeType("no-extension") == "application/octet-stream");
  REQUIRE(fs_util::ignoredDirectories() == std::vector<std::string>{"node_modules", ".git", ".venv", "venv", "__pycache__"});
  REQUIRE(fs_util::ignoreGlobs().back() == "**/{node_modules,.git,.venv,venv,__pycache__}/**");
}

TEST_CASE("treats EACCES as an unresolvable, unreadable path", "[fs-util]") {
  fs_util::Service fs(fs_util::Hooks{
      .realPath = [](const std::string &path) -> std::string {
        throw fs_util::PlatformError("PermissionDenied", "EACCES", "realPath", path);
      },
      .readFileString = [](const std::string &path) -> std::string {
        throw fs_util::PlatformError("PermissionDenied", "EACCES", "readFile", path);
      },
  });
  REQUIRE(fs.resolve("/denied/.agents") == fs::path("/denied/.agents").lexically_normal().string());
  REQUIRE_FALSE(fs.readFileStringSafe("/denied/AGENTS.md").has_value());
}

TEST_CASE("treats EPERM as an unresolvable, unreadable path", "[fs-util]") {
  fs_util::Service fs(fs_util::Hooks{
      .realPath = [](const std::string &path) -> std::string {
        throw fs_util::PlatformError("Unknown", "EPERM", "realPath", path);
      },
      .readFileString = [](const std::string &path) -> std::string {
        throw fs_util::PlatformError("Unknown", "EPERM", "readFile", path);
      },
  });
  REQUIRE(fs.resolve("/denied/.agents") == fs::path("/denied/.agents").lexically_normal().string());
  REQUIRE_FALSE(fs.readFileStringSafe("/denied/AGENTS.md").has_value());
}

TEST_CASE("keeps other realPath failures fatal", "[fs-util]") {
  fs_util::Service fs(fs_util::Hooks{
      .realPath = [](const std::string &path) -> std::string {
        throw fs_util::PlatformError("Unknown", "EIO", "realPath", path);
      },
      .readFileString = [](const std::string &path) -> std::string {
        throw fs_util::PlatformError("Unknown", "EIO", "readFile", path);
      },
  });
  REQUIRE_THROWS(fs.resolve("/broken"));
}

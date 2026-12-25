#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "util/fs_util.hpp"

using namespace lazycode::util;
using lazycode::schema::Json;
namespace fs = std::filesystem;

namespace {

class TempDir {
 public:
  TempDir() {
    static std::atomic<unsigned long> counter{0};
    path_ = fs::temp_directory_path() /
            ("lazycode-filesystem-test-" + std::to_string(::getpid()) + "-" + std::to_string(counter.fetch_add(1)));
    std::error_code ignored;
    fs::remove_all(path_, ignored);
    fs::create_directories(path_);
    root_ = path_.string();
  }

  ~TempDir() {
    std::error_code ignored;
    fs::remove_all(path_, ignored);
  }

  TempDir(const TempDir &) = delete;
  TempDir &operator=(const TempDir &) = delete;

  [[nodiscard]] const std::string &str() const { return root_; }
  [[nodiscard]] fs::path join(const std::string &relative) const { return path_ / relative; }
  [[nodiscard]] std::string file(const std::string &relative) const { return (path_ / relative).string(); }

 private:
  fs::path path_;
  std::string root_;
};

std::vector<uint8_t> readBytes(const std::string &path) {
  std::ifstream input(path, std::ios::binary);
  return std::vector<uint8_t>(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

}  // namespace

TEST_CASE("returns true for directories") {
  const TempDir tmp;
  REQUIRE(fs_util::isDir(tmp.str()));
}

TEST_CASE("returns false for files") {
  const TempDir tmp;
  const std::string file = tmp.file("test.txt");
  fs_util::writeWithDirs(file, "hello");
  REQUIRE_FALSE(fs_util::isDir(file));
}

TEST_CASE("returns false for non-existent paths") {
  const TempDir tmp;
  REQUIRE_FALSE(fs_util::isDir(tmp.file("nonexistent-" + std::to_string(::getpid()))));
}

TEST_CASE("returns true for files") {
  const TempDir tmp;
  const std::string file = tmp.file("test.txt");
  fs_util::writeWithDirs(file, "hello");
  REQUIRE(fs_util::isFile(file));
}

TEST_CASE("returns false for directories") {
  const TempDir tmp;
  REQUIRE_FALSE(fs_util::isFile(tmp.str()));
}

TEST_CASE("returns file contents when file exists") {
  const TempDir tmp;
  const std::string file = tmp.file("exists.txt");
  fs_util::writeWithDirs(file, "hello");
  const std::optional<std::string> result = fs_util::readFileStringSafe(file);
  REQUIRE(result == std::optional<std::string>("hello"));
}

TEST_CASE("returns undefined for missing file (NotFound)") {
  const TempDir tmp;
  const std::optional<std::string> result = fs_util::readFileStringSafe(tmp.file("does-not-exist.txt"));
  REQUIRE_FALSE(result.has_value());
}

TEST_CASE("round-trips JSON data") {
  const TempDir tmp;
  const std::string file = tmp.file("data.json");
  const Json data = {{"name", "test"}, {"count", 42}, {"nested", {{"ok", true}}}};
  fs_util::writeJson(file, data);
  REQUIRE(fs_util::readJson(file) == data);
}

TEST_CASE("fails invalid JSON through the error channel") {
  const TempDir tmp;
  const std::string file = tmp.file("broken.json");
  fs_util::writeWithDirs(file, "{");
  bool caught = false;
  try {
    (void)fs_util::readJson(file);
  } catch (const fs_util::FileSystemError &error) {
    caught = true;
    REQUIRE(error.method() == "readJson");
    REQUIRE(std::string(error.what()).starts_with("Filesystem operation failed: readJson"));
  }
  REQUIRE(caught);
}

TEST_CASE("creates nested directories") {
  const TempDir tmp;
  const std::string nested = tmp.file("a/b/c");
  fs_util::ensureDir(nested);
  REQUIRE(fs_util::isDir(nested));
}

TEST_CASE("is idempotent") {
  const TempDir tmp;
  const std::string dir = tmp.file("existing");
  fs::create_directory(dir);
  fs_util::ensureDir(dir);
  REQUIRE(fs_util::isDir(dir));
}

TEST_CASE("creates parent directories if missing") {
  const TempDir tmp;
  const std::string file = tmp.file("deep/nested/file.txt");
  fs_util::writeWithDirs(file, "hello");
  REQUIRE(fs_util::readFileStringSafe(file) == std::optional<std::string>("hello"));
}

TEST_CASE("writes directly when parent exists") {
  const TempDir tmp;
  const std::string file = tmp.file("direct.txt");
  fs_util::writeWithDirs(file, "world");
  REQUIRE(fs_util::readFileStringSafe(file) == std::optional<std::string>("world"));
}

TEST_CASE("writes Uint8Array content") {
  const TempDir tmp;
  const std::string file = tmp.file("binary.bin");
  const std::vector<uint8_t> content = {0x00, 0x01, 0x02, 0x03};
  fs_util::writeWithDirs(file, content);
  REQUIRE(readBytes(file) == content);
}

TEST_CASE("finds target in start directory") {
  const TempDir tmp;
  const std::string target = tmp.file("target.txt");
  fs_util::writeWithDirs(target, "found");
  const std::vector<std::string> result = fs_util::findUp("target.txt", tmp.str());
  REQUIRE(result == std::vector<std::string>{target});
}

TEST_CASE("finds target in parent directories") {
  const TempDir tmp;
  const std::string marker = tmp.file("marker");
  fs_util::writeWithDirs(marker, "root");
  const std::string child = tmp.file("a/b");
  fs_util::ensureDir(child);
  const std::vector<std::string> result = fs_util::findUp("marker", child, tmp.str());
  REQUIRE(result == std::vector<std::string>{marker});
}

TEST_CASE("returns empty array when not found") {
  const TempDir tmp;
  const std::vector<std::string> result = fs_util::findUp("nonexistent", tmp.str(), tmp.str());
  REQUIRE(result.empty());
}

TEST_CASE("finds multiple targets walking up") {
  const TempDir tmp;
  fs_util::writeWithDirs(tmp.file("a.txt"), "a");
  fs_util::writeWithDirs(tmp.file("b.txt"), "b");
  const std::string child = tmp.file("sub");
  fs_util::ensureDir(child);
  fs_util::writeWithDirs(tmp.file("sub/a.txt"), "a-child");

  const std::vector<std::string> result =
      fs_util::up({.targets = {"a.txt", "b.txt"}, .start = child, .stop = tmp.str()});

  REQUIRE(std::find(result.begin(), result.end(), tmp.file("sub/a.txt")) != result.end());
  REQUIRE(std::find(result.begin(), result.end(), tmp.file("a.txt")) != result.end());
  REQUIRE(std::find(result.begin(), result.end(), tmp.file("b.txt")) != result.end());
}

TEST_CASE("stops at the first match when requested") {
  const TempDir tmp;
  fs_util::writeWithDirs(tmp.file("marker"), "root");
  const std::string child = tmp.file("sub");
  fs_util::ensureDir(child);
  fs_util::writeWithDirs(tmp.file("sub/marker"), "child");

  std::vector<std::string> checked;
  const fs_util::Service search(fs_util::Hooks{
      .exists =
          [&checked](const std::string &target) {
            checked.push_back(target);
            return fs_util::existsSafe(target);
          },
  });

  const std::vector<std::string> result =
      search.up({.targets = {"marker", "other"}, .start = child, .mode = fs_util::UpMode::first});
  REQUIRE(result == std::vector<std::string>{tmp.file("sub/marker")});
  REQUIRE(checked == std::vector<std::string>{tmp.file("sub/marker")});
}

TEST_CASE("finds files matching pattern") {
  const TempDir tmp;
  fs_util::writeWithDirs(tmp.file("a.ts"), "a");
  fs_util::writeWithDirs(tmp.file("b.ts"), "b");
  fs_util::writeWithDirs(tmp.file("c.json"), "c");

  std::vector<std::string> result = fs_util::scan("*.ts", {.cwd = tmp.str()});
  std::sort(result.begin(), result.end());
  REQUIRE(result == std::vector<std::string>{"a.ts", "b.ts"});
}

TEST_CASE("supports absolute paths") {
  const TempDir tmp;
  const std::string file = tmp.file("file.txt");
  fs_util::writeWithDirs(file, "hello");

  const std::vector<std::string> result = fs_util::scan("*.txt", {.cwd = tmp.str(), .absolute = true});
  REQUIRE(result == std::vector<std::string>{file});
}

TEST_CASE("matches patterns") {
  REQUIRE(fs_util::globMatch("*.ts", "foo.ts"));
  REQUIRE_FALSE(fs_util::globMatch("*.ts", "foo.json"));
  REQUIRE(fs_util::globMatch("src/**", "src/a/b.ts"));
}

TEST_CASE("finds files walking up directories") {
  const TempDir tmp;
  fs_util::writeWithDirs(tmp.file("root.md"), "root");
  const std::string child = tmp.file("a/b");
  fs_util::ensureDir(child);
  fs_util::writeWithDirs(tmp.file("a/b/leaf.md"), "leaf");

  const std::vector<std::string> result = fs_util::globUp("*.md", child, tmp.str());
  REQUIRE(std::find(result.begin(), result.end(), tmp.file("a/b/leaf.md")) != result.end());
  REQUIRE(std::find(result.begin(), result.end(), tmp.file("root.md")) != result.end());
}

TEST_CASE("mimeType returns correct types") {
  REQUIRE(fs_util::mimeType("file.json") == "application/json");
  REQUIRE(fs_util::mimeType("image.png") == "image/png");
  REQUIRE(fs_util::mimeType("unknown.qzx") == "application/octet-stream");
}

TEST_CASE("contains checks path containment") {
  REQUIRE(fs_util::contains("/a/b", "/a/b/c"));
  REQUIRE(fs_util::contains("/a/b", "/a/b"));
  REQUIRE_FALSE(fs_util::contains("/a/b", "/a/c"));
  REQUIRE_FALSE(fs_util::contains("/a/b", "/a/bad"));
}

TEST_CASE("overlaps detects overlapping paths") {
  REQUIRE(fs_util::overlaps("/a/b", "/a/b/c"));
  REQUIRE(fs_util::overlaps("/a/b/c", "/a/b"));
  REQUIRE_FALSE(fs_util::overlaps("/a", "/b"));
  REQUIRE_FALSE(fs_util::overlaps("/a/b", "/a/bad"));
}

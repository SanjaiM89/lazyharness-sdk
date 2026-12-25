#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "schema/worktree_directory.hpp"

using namespace lazycode::schema;
namespace util = lazycode::util;
namespace fs = std::filesystem;

TEST_CASE("worktree canonical returns the resolved directory") {
  const fs::path root = fs::temp_directory_path() / ("lazycode-worktree-dir-" + std::to_string(::getpid()));
  std::error_code ignored;
  fs::remove_all(root, ignored);
  fs::create_directories(root / "repo");
  const fs::path canonicalRoot = fs::canonical(root);

  const util::fs_util::Service service;
  const auto result = worktree_directory::canonical(service, (root / "repo").string());
  REQUIRE(result.hasValue());
  CHECK(result.value() == (canonicalRoot / "repo").string());

  // A trailing segment such as "." resolves through the same canonical path.
  const auto dotted = worktree_directory::canonical(service, (root / "repo" / ".").string());
  REQUIRE(dotted.hasValue());
  CHECK(dotted.value() == (canonicalRoot / "repo").string());

  fs::remove_all(root, ignored);
}

TEST_CASE("worktree canonical rejects files and missing directories with the input path") {
  const util::fs_util::Service service;
  const fs::path file = fs::temp_directory_path() / ("lazycode-worktree-file-" + std::to_string(::getpid()));
  { std::ofstream(file) << "x"; }

  const auto notDirectory = worktree_directory::canonical(service, file.string());
  REQUIRE_FALSE(notDirectory.hasValue());
  CHECK(notDirectory.error().directory == file.string());

  const fs::path missing = fs::temp_directory_path() / "lazycode-worktree-missing-dir";
  const auto absent = worktree_directory::canonical(service, missing.string());
  REQUIRE_FALSE(absent.hasValue());
  CHECK(absent.error().directory == missing.string());

  std::error_code ignored;
  fs::remove(file, ignored);
}

TEST_CASE("worktree canonical uses the injected filesystem service") {
  bool checked = false;
  const util::fs_util::Service service(util::fs_util::Hooks{
      .realPath = [](const std::string &path) { return path == "/virtual" ? "/resolved" : path; },
      .readFileString = {},
      .isDir =
          [&](const std::string &path) {
        checked = true;
        return path == "/resolved";
      },
  });

  const auto ok = worktree_directory::canonical(service, "/virtual");
  REQUIRE(ok.hasValue());
  CHECK(ok.value() == "/resolved");
  CHECK(checked);

  checked = false;
  const util::fs_util::Service rejecting(util::fs_util::Hooks{
      .isDir = [&](const std::string &) {
        checked = true;
        return false;
      },
  });
  const auto error = worktree_directory::canonical(rejecting, "/virtual");
  REQUIRE_FALSE(error.hasValue());
  CHECK(error.error().directory == "/virtual");
  CHECK(checked);
}

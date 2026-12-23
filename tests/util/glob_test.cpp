#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <vector>

#include "util/glob.hpp"

using namespace lazycode::util;

TEST_CASE("a compiled matcher agrees with match", "[glob]") {
  const std::vector<std::string> paths = {"a.ts", "src/b.ts", ".hidden/c.ts", "src/.d.ts", "e.js", "#notes", "src/nested/f.tsx"};
  for (const char *pattern : {"**/*.ts", "*.{ts,js}", "src/**", ".*/*", "#notes", "**/*.ts?(x)", "!(*.ts)"}) {
    for (const std::optional<bool> dot : std::vector<std::optional<bool>>{std::nullopt, true, false}) {
      const auto matches = glob::matcher(pattern, dot);
      std::vector<bool> viaMatcher;
      std::vector<bool> viaMatch;
      for (const std::string &path : paths) {
        viaMatcher.push_back(matches(path));
        viaMatch.push_back(glob::match(pattern, path, dot));
      }
      REQUIRE(viaMatcher == viaMatch);
    }
  }
}

TEST_CASE("glob match follows minimatch semantics", "[glob]") {
  REQUIRE(glob::match("**/*.ts", "a.ts"));
  REQUIRE(glob::match("**/*.ts", "src/b.ts"));
  REQUIRE(glob::match("**/*.ts", "src/nested/f.ts"));
  REQUIRE_FALSE(glob::match("**/*.ts", "src/b.js"));
  REQUIRE(glob::match("*.{ts,js}", "a.ts"));
  REQUIRE(glob::match("*.{ts,js}", "e.js"));
  REQUIRE_FALSE(glob::match("*.{ts,js}", "src/a.ts"));
  REQUIRE(glob::match("**/{node_modules,.git}/**", "a/node_modules/b/c.js"));
  REQUIRE(glob::match("**/{node_modules,.git}/**", "node_modules/b.js"));
  REQUIRE(glob::match("src/**", "src/a/b/c"));
  REQUIRE(glob::match("#notes", "#notes"));
  REQUIRE(glob::match("**/*.ts?(x)", "src/nested/f.tsx"));
  REQUIRE(glob::match("**/*.ts?(x)", "src/f.ts"));
  REQUIRE(glob::match("!(*.ts)", "e.js"));
  REQUIRE_FALSE(glob::match("!(*.ts)", "a.ts"));
  REQUIRE(glob::match("src/*.@(ts|js)", "src/a.js"));
  REQUIRE(glob::match("?.txt", "a.txt"));
  REQUIRE_FALSE(glob::match("?.txt", "ab.txt"));
  REQUIRE(glob::match("[a-c].txt", "b.txt"));
  REQUIRE_FALSE(glob::match("[!a-c].txt", "b.txt"));
}

TEST_CASE("glob dot option gates leading dot segments", "[glob]") {
  REQUIRE(glob::match("**/*.ts", ".hidden/c.ts"));
  REQUIRE_FALSE(glob::match("**/*.ts", ".hidden/c.ts", false));
  REQUIRE(glob::match("**/*.ts", "src/.d.ts"));
  REQUIRE_FALSE(glob::match("**/*.ts", "src/.d.ts", false));
  REQUIRE(glob::match(".*/*", ".hidden/c.ts", false));
  REQUIRE(glob::match("*", ".hidden", true));
  REQUIRE_FALSE(glob::match("*", ".hidden", false));
}

TEST_CASE("glob scan walks the filesystem", "[glob]") {
  namespace fs = std::filesystem;
  const fs::path root = fs::temp_directory_path() / ("lazycode-glob-test-" + std::to_string(::getpid()));
  std::error_code ignored;
  fs::remove_all(root, ignored);
  fs::create_directories(root / "src" / "nested");
  fs::create_directories(root / "node_modules" / "pkg");
  const auto touch = [&root](const std::string &relative) {
    std::ofstream(root / relative) << "x";
  };
  touch("src/a.ts");
  touch("src/nested/b.ts");
  touch("src/c.js");
  touch("node_modules/pkg/index.js");
  touch(".hidden.ts");

  const auto found = glob::scan("**/*.ts", {.cwd = root.string()});
  REQUIRE(found == std::vector<std::string>{"src/a.ts", "src/nested/b.ts"});

  const auto withDot = glob::scan("**/*.ts", {.cwd = root.string(), .dot = true});
  REQUIRE(withDot == std::vector<std::string>{".hidden.ts", "src/a.ts", "src/nested/b.ts"});

  const auto ignoredResult =
      glob::scan("**/*.js", {.cwd = root.string(), .ignore = std::vector<std::string>{"**/node_modules/**"}});
  REQUIRE(ignoredResult == std::vector<std::string>{"src/c.js"});

  const auto absolute = glob::scan("src/*.ts", {.cwd = root.string(), .absolute = true});
  REQUIRE(absolute == std::vector<std::string>{(root / "src/a.ts").string()});

  fs::remove_all(root, ignored);
}

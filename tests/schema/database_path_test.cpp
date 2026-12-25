#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <stdexcept>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/database_path.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::database_path;

TEST_CASE("DatabasePath normalizes and classifies stored absolute paths", "[database-path]") {
  CHECK(storagePath("C:\\Users\\a", false) == "C:\\Users\\a");
  CHECK(storagePath("C:\\Users\\a", true) == "C:/Users/a");

  CHECK(isWindowsStoragePath("C:/Users/a"));
  CHECK(isWindowsStoragePath("d:/"));
  CHECK(isWindowsStoragePath("//server/share"));
  CHECK_FALSE(isWindowsStoragePath("C:\\Users\\a"));
  CHECK_FALSE(isWindowsStoragePath("/home/a"));

  CHECK(storedAbsolutePath("/home/a"));
  CHECK(*storedAbsolutePath("/home/a") == "/home/a");
  CHECK(*storedAbsolutePath("C:\\Users\\a", true) == "C:/Users/a");
  CHECK(*storedAbsolutePath("C:/Users/a") == "C:/Users/a");
  CHECK(*storedAbsolutePath("//server/share") == "//server/share");
  CHECK_FALSE(storedAbsolutePath("relative/path"));
  CHECK_FALSE(storedAbsolutePath(""));
  CHECK_FALSE(storedAbsolutePath("1:/bad"));

  CHECK(absolute("/home/a") == "/home/a");
  CHECK(absolute("C:\\Users\\a", true) == "C:/Users/a");
  CHECK_THROWS_WITH(absolute("relative/path"), "Path is not absolute: relative/path");
}

TEST_CASE("DatabasePath converts stored paths to the platform form", "[database-path]") {
  CHECK(toPlatform("C:/Users/a", false) == "C:/Users/a");
  CHECK(toPlatform("C:/Users/a", true) == "C:\\Users\\a");
  CHECK(toPlatform("//server/share", true) == "\\\\server\\share");
  CHECK(toPlatform("C:\\Users\\a", true) == "C:\\Users\\a");
  CHECK(toPlatform("/home/a", true) == "/home/a");

  CHECK(pathToDriver("a\\b", false) == "a\\b");
  CHECK(pathToDriver("a\\b", true) == "a/b");
  CHECK(pathToDriver("a/b", true) == "a/b");
  CHECK(pathFromDriver("a\\b", true) == "a/b");
  CHECK(pathFromDriver("a/b", false) == "a/b");
}

TEST_CASE("DatabasePath column codecs validate, preserve empty directories and encode arrays", "[database-path]") {
  CHECK(absoluteToDriver("C:\\work", true) == "C:/work");
  CHECK(absoluteFromDriver("C:/work", true) == "C:\\work");
  CHECK(absoluteFromDriver("C:/work", false) == "C:/work");
  CHECK_THROWS_AS(absoluteToDriver("relative"), std::runtime_error);

  CHECK(directoryToDriver("", true).empty());
  CHECK(directoryFromDriver("", true).empty());
  CHECK(directoryToDriver("C:\\work\\", true) == "C:/work/");
  CHECK(directoryFromDriver("C:/work/", true) == "C:\\work\\");

  CHECK(absoluteArrayToDriver({"/a", "C:\\b"}, true) == "[\"/a\",\"C:/b\"]");
  CHECK(absoluteArrayToDriver({}) == "[]");
  CHECK(absoluteArrayFromDriver("[\"/a\",\"C:/b\"]", true) == std::vector<std::string>{"/a", "C:\\b"});
  CHECK(absoluteArrayFromDriver("[]") == std::vector<std::string>{});

  CHECK_THROWS_AS(absoluteArrayFromDriver("not json"), DecodeFailure);
  CHECK_THROWS_AS(absoluteArrayFromDriver("{}"), DecodeFailure);
  CHECK_THROWS_AS(absoluteArrayFromDriver("[\"relative\"]"), std::runtime_error);

  try {
    (void)absoluteArrayFromDriver("[\"/a\",1]");
    FAIL("expected a decode failure");
  } catch (const DecodeFailure &failure) {
    CHECK(failure.error.message() == "1: expected string, got number");
  }
}

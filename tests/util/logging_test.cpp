#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "util/global.hpp"
#include "util/logging.hpp"

namespace {

namespace fs = std::filesystem;

std::string readAll(const fs::path &path) {
  std::ifstream input(path);
  std::stringstream buffer;
  buffer << input.rdbuf();
  return buffer.str();
}

std::string numberedLines(int count) {
  std::string text;
  for (int index = 0; index < count; ++index) {
    char line[16];
    std::snprintf(line, sizeof line, "line%05d\n", index);
    text += line;
  }
  return text;
}

}  // namespace

TEST_CASE("names log files per channel", "[logging]") {
  REQUIRE(lazycode::util::logging::file(true, "local").ends_with("opencode-local.log"));
  REQUIRE(lazycode::util::logging::file(true, "my channel/x").ends_with("opencode-my-channel-x.log"));
  REQUIRE(lazycode::util::logging::file(false, "ignored").ends_with("opencode.log"));
}

TEST_CASE("formats structured records", "[logging]") {
  lazycode::util::logging::Record record;
  record.timestamp = "2026-01-01T00:00:00.000Z";
  record.level = "INFO";
  record.message = lazycode::schema::Json{{"a", 1}, {"b", "x y"}};
  record.cause = "boom";
  record.spans = lazycode::schema::Json{{"span", "s"}};
  record.annotations = lazycode::schema::Json{{"note", "n"}};

  REQUIRE(lazycode::util::logging::format(record, "abcd1234") ==
          R"(timestamp=2026-01-01T00:00:00.000Z level=INFO run=abcd1234 a=1 b="x y" cause=boom span=s note=n)");
}

TEST_CASE("formats plain messages and nested fields", "[logging]") {
  lazycode::util::logging::Record record;
  record.timestamp = "2026-01-01T00:00:00.000Z";
  record.message = "hello world";
  record.spans = lazycode::schema::Json{{"outer", lazycode::schema::Json{{"inner", 2}}}};

  REQUIRE(lazycode::util::logging::format(record, "r") ==
          R"(timestamp=2026-01-01T00:00:00.000Z level=INFO run=r message="hello world" outer.inner=2)");
}

TEST_CASE("trims the log to a line boundary", "[logging]") {
  const fs::path path = fs::temp_directory_path() / ("lazycode-logging-trim-" + std::to_string(::getpid()) + ".log");
  std::error_code ignored;
  fs::remove_all(path, ignored);
  const std::string original = numberedLines(200);
  { std::ofstream(path) << original; }

  // 2000 bytes, keep 405: the cut lands inside line 159, so line 160 survives.
  lazycode::util::logging::trim(path.string(), 1000, 405);
  const std::string trimmed = readAll(path);
  REQUIRE(trimmed.size() == 400);
  REQUIRE(trimmed.starts_with("line00160\n"));
  REQUIRE(trimmed.ends_with("line00199\n"));

  // Under the cap, nothing is touched.
  lazycode::util::logging::trim(path.string(), 1000, 405);
  REQUIRE(readAll(path) == trimmed);

  fs::remove_all(path, ignored);
}

TEST_CASE("minimum log level reads the environment", "[logging]") {
  const char *previous = std::getenv("OPENCODE_LOG_LEVEL");
  const std::string saved = previous ? previous : "";

  ::setenv("OPENCODE_LOG_LEVEL", "debug", 1);
  REQUIRE(lazycode::util::logging::minimumLogLevel() == "DEBUG");
  ::setenv("OPENCODE_LOG_LEVEL", "nonsense", 1);
  REQUIRE(lazycode::util::logging::minimumLogLevel() == "INFO");
  ::unsetenv("OPENCODE_LOG_LEVEL");
  REQUIRE(lazycode::util::logging::minimumLogLevel() == "INFO");

  if (!saved.empty()) ::setenv("OPENCODE_LOG_LEVEL", saved.c_str(), 1);
}

TEST_CASE("uses a local-specific log file for local installs", "[logging]") {
  const auto expected = std::filesystem::path(lazycode::util::globalPaths().log) / "opencode-local.log";
  REQUIRE(lazycode::util::logging::file(true, "local") == expected.string());
}

TEST_CASE("keeps non-local installs on the default log file", "[logging]") {
  const auto expected = std::filesystem::path(lazycode::util::globalPaths().log) / "opencode.log";
  REQUIRE(lazycode::util::logging::file(false, "next") == expected.string());
}

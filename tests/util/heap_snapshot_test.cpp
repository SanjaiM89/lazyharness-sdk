#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <unistd.h>

#include "util/heap_snapshot.hpp"

using namespace lazycode::util;

TEST_CASE("heap snapshot writes an owner-only file and reports memory", "[heap-snapshot]") {
  const std::filesystem::path directory =
      std::filesystem::temp_directory_path() / ("lazycode-heap-test-" + std::to_string(::getpid()));
  std::error_code ignored;
  std::filesystem::remove_all(directory, ignored);

  const auto result = heap_snapshot::write(directory.string());
  REQUIRE(result.pid == ::getpid());
  REQUIRE(result.memory.rss > 0);
  REQUIRE(result.path.starts_with(directory.string()));
  REQUIRE(result.path.find("heap-" + std::to_string(::getpid()) + "-") != std::string::npos);
  REQUIRE(result.path.ends_with(".heapsnapshot"));

  const auto permissions = std::filesystem::status(result.path).permissions();
  REQUIRE(permissions == (std::filesystem::perms::owner_read | std::filesystem::perms::owner_write));

  std::ifstream input(result.path);
  std::stringstream buffer;
  buffer << input.rdbuf();
  REQUIRE_FALSE(buffer.str().empty());

  std::filesystem::remove_all(directory, ignored);
}

#include <catch2/catch_test_macros.hpp>

#include <stdexcept>

#include "schema/codec.hpp"
#include "schema/pty.hpp"

namespace {

using lazycode::schema::Json;
using lazycode::schema::decodeSync;

Json sample(int64_t pid) {
  return Json{{"id", "pty_01J5Y5H0AH4Q4NXJ6P4C3P5V2K"}, {"title", "demo"}, {"command", "cmd.exe"},
              {"args", Json::array()}, {"cwd", "C:\\"}, {"status", "running"}, {"pid", pid}};
}

}  // namespace

TEST_CASE("accepts pid 0 (Windows ConPTY assigns the pid asynchronously)", "[pty-info-schema]") {
  REQUIRE(decodeSync<lazycode::schema::pty::Info>(sample(0)).pid == 0);
}

TEST_CASE("rejects a negative pid", "[pty-info-schema]") {
  REQUIRE_THROWS_AS(decodeSync<lazycode::schema::pty::Info>(sample(-1)), std::exception);
}

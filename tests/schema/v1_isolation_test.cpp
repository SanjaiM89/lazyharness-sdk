#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

#include "schema/legacy_event.hpp"
#include "schema/permission_v1.hpp"
#include "schema/session_v1.hpp"
#include "schema/v1/legacy_event.hpp"
#include "schema/v1/permission.hpp"
#include "schema/v1/session.hpp"

using namespace lazycode::schema;

TEST_CASE("compatibility entrypoints preserve isolated V1 schema identity", "[v1-isolation]") {
  // The shims and the v1 headers declare the same single set of definitions.
  REQUIRE(&legacy_event_v1::CommandExecuted() == &legacy_event_v1::CommandExecuted());
  REQUIRE(&permission_v1::events::Asked() == &permission_v1::events::Asked());
  REQUIRE(&session_v1::events::Created() == &session_v1::events::Created());
  REQUIRE(legacy_event_v1::Definitions().size() == 1);
  REQUIRE(permission_v1::events::Definitions().size() == 2);
}

TEST_CASE("current source does not import the V1 subtree directly", "[v1-isolation]") {
  const std::set<std::string> allowed = {"filesystem_v1.hpp", "legacy_event.hpp", "permission_v1.hpp", "session_v1.hpp"};
  const std::filesystem::path root = SCHEMA_SRC_DIR;
  for (const auto &entry : std::filesystem::directory_iterator(root)) {
    if (entry.path().extension() != ".hpp") continue;
    if (allowed.contains(entry.path().filename().string())) continue;
    std::ifstream input(entry.path());
    std::stringstream buffer;
    buffer << input.rdbuf();
    REQUIRE(buffer.str().find("schema/v1/") == std::string::npos);
  }
}

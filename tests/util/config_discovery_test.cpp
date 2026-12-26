#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "util/config_discovery.hpp"

using namespace lazycode::util::config_discovery;

TEST_CASE("resolves the system configuration directory per platform", "[config-discovery]") {
  REQUIRE(systemDirectory("darwin") == "/Library/Application Support/opencode");
  REQUIRE(systemDirectory("linux") == "/etc/opencode");
  REQUIRE(systemDirectory() == "/etc/opencode");
}

TEST_CASE("resolves the Windows system directory from the Windows directory, never the environment",
          "[config-discovery]") {
  REQUIRE(systemDirectory("win32", "E:\\WINDOWS") == "E:\\ProgramData\\opencode");
  REQUIRE(systemDirectory("win32", "C:\\Windows") == "C:\\ProgramData\\opencode");
  REQUIRE(systemDirectory("win32", "\\\\server\\share\\Windows") == "\\\\server\\share\\ProgramData\\opencode");
}

TEST_CASE("checks per-user managed preferences only for a name that is one path segment", "[config-discovery]") {
  const std::string machine = "/Library/Managed Preferences/ai.opencode.managed.plist";
  REQUIRE(preferencePaths("alex") ==
          std::vector<std::string>{"/Library/Managed Preferences/alex/ai.opencode.managed.plist", machine});
  for (const std::string &user :
       std::vector<std::string>{"", ".", "..", "../../tmp/evil", "a/b", std::string("a\0b", 3)}) {
    REQUIRE(preferencePaths(user) == std::vector<std::string>{machine});
  }
}

TEST_CASE("strips MDM payload metadata from managed preferences", "[config-discovery]") {
  const std::string stripped = stripPreferenceMetadata(
      nlohmann::json{{"PayloadDisplayName", "OpenCode"},
                     {"PayloadIdentifier", "ai.opencode.managed"},
                     {"PayloadType", "ai.opencode.managed"},
                     {"PayloadUUID", "00000000-0000-0000-0000-000000000000"},
                     {"PayloadVersion", 1},
                     {"_manualProfile", true},
                     {"share", "disabled"}}
          .dump());
  REQUIRE(nlohmann::json::parse(stripped) == nlohmann::json{{"share", "disabled"}});

  // Non-object preferences come back untouched; malformed JSON throws.
  const std::string untouched = R"([1, {"PayloadType": "kept"}])";
  REQUIRE(stripPreferenceMetadata(untouched) == untouched);
  REQUIRE_THROWS(stripPreferenceMetadata("{"));
}

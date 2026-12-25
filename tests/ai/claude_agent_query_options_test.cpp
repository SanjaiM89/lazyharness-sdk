#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <string>

#include "ai/claude_agent/claude/query_options.hpp"
#include "schema/codec.hpp"

using namespace lazycode::ai::claude_agent::claude;
using lazycode::schema::Json;

namespace {

std::string expectedHome() {
  const char *home = std::getenv("HOME");
  return home == nullptr ? std::string() : std::string(home);
}

}  // namespace

TEST_CASE("configDir takes one folder or a list, expanding ~, and the login check uses the first",
          "[claude-agent-query-options]") {
  const auto home = (std::filesystem::path(expectedHome()) / ".claude-1").lexically_normal().string();
  REQUIRE(query_options::configDirs(Json("~/.claude-1")) == std::vector<std::string>{home});
  const auto listed = query_options::configDirs(Json::array({"~/.claude-1", "/tmp/claude-2"}));
  REQUIRE((listed == std::vector<std::string>{home, (std::filesystem::path("/tmp/claude-2")).lexically_normal().string()}));
  REQUIRE(query_options::configDirs(std::nullopt).empty());

  query_options::Connection connection;
  connection.settings =
      Json{{"configDir", Json::array({"~/.claude-1", "/tmp/claude-2"})}};
  const auto env = query_options::connectionEnv(connection);
  REQUIRE(env == std::map<std::string, std::string>{{"CLAUDE_CONFIG_DIR", home}});
}

TEST_CASE("connection environment mirrors Claude connection settings", "[claude-agent-query-options]") {
  query_options::Connection connection;
  connection.settings = Json{{"baseURL", "https://haiku-gateway.example"},
                             {"apiKey", "config-key"},
                             {"authToken", "config-token"},
                             {"headerTimeout", 1200},
                             {"chunkTimeout", 30000},
                             {"configDir", "~/.claude-work"}};
  connection.headers = std::map<std::string, std::string>{{"X-Team", "core"}, {"X-Model", "haiku"}};
  connection.body = Json{{"metadata", Json{{"user_id", "dan"}}}};
  const auto env = query_options::connectionEnv(connection, std::string("/home/tester"));
  REQUIRE((env == std::map<std::string, std::string>{
                      {"ANTHROPIC_AUTH_TOKEN", "config-token"},
                      {"ANTHROPIC_BASE_URL", "https://haiku-gateway.example"},
                      {"ANTHROPIC_API_KEY", "config-key"},
                      {"ANTHROPIC_CUSTOM_HEADERS", "X-Model: haiku\nX-Team: core"},
                      {"API_TIMEOUT_MS", "1200"},
                      {"CLAUDE_CONFIG_DIR", "/home/tester/.claude-work"},
                      {"CLAUDE_CODE_EXTRA_BODY", R"({"metadata":{"user_id":"dan"}})"},
                      {"CLAUDE_STREAM_IDLE_TIMEOUT_MS", "30000"},
                  }));

  // Empty body and non-string or non-numeric settings are ignored.
  query_options::Connection sparse;
  sparse.settings = Json{{"baseURL", 42}, {"authToken", true}, {"headerTimeout", "slow"}, {"configDir", 7}};
  sparse.headers = std::map<std::string, std::string>{};
  sparse.body = Json::object();
  REQUIRE(query_options::connectionEnv(sparse, std::string("/home/tester")).empty());

  // Config lists skip non-string entries and preserve duplicates.
  REQUIRE((query_options::configDirs(Json::array({"/a", 1, nullptr, "~/b"}), std::string("/home/x")) ==
           std::vector<std::string>{"/a", "/home/x/b"}));
  REQUIRE(query_options::configDirs(Json("/tmp/../tmp/folder")) == std::vector<std::string>{"/tmp/folder"});
  REQUIRE(query_options::configDirs(Json("/tmp/folder/")) == std::vector<std::string>{"/tmp/folder"});
  REQUIRE(query_options::configDirs(Json("~/"), std::string("/home/x/")) == std::vector<std::string>{"/home/x"});
  REQUIRE(query_options::configDirs(Json(1)).empty());
}

TEST_CASE("the default Claude folder is dropped unless the environment already sets it",
          "[claude-agent-query-options]") {
  const std::string home = "/home/tester";
  const std::map<std::string, std::string> connection = {{"CLAUDE_CONFIG_DIR", "/home/tester/.claude"},
                                                         {"ANTHROPIC_BASE_URL", "https://example.test"}};
  const query_options::EnvLookup unset = [](const std::string &) { return std::nullopt; };
  const auto dropped = query_options::withoutDefaultFolder(connection, unset, home);
  REQUIRE((dropped == std::map<std::string, std::string>{{"ANTHROPIC_BASE_URL", "https://example.test"}}));

  const query_options::EnvLookup set = [](const std::string &name) -> std::optional<std::string> {
    if (name == "CLAUDE_CONFIG_DIR") return std::string("/already/set");
    return std::nullopt;
  };
  REQUIRE(query_options::withoutDefaultFolder(connection, set, home) == connection);

  const std::map<std::string, std::string> custom = {{"CLAUDE_CONFIG_DIR", "/home/tester/.claude-work"}};
  REQUIRE(query_options::withoutDefaultFolder(custom, unset, home) == custom);

  const std::map<std::string, std::string> absent = {{"ANTHROPIC_API_KEY", "key"}};
  REQUIRE(query_options::withoutDefaultFolder(absent, unset, home) == absent);
}

TEST_CASE("isolation environment disables Claude Code defaults", "[claude-agent-query-options]") {
  const auto &env = query_options::isolationEnv();
  REQUIRE(env.at("CLAUDE_CODE_ENTRYPOINT") == std::optional<std::string>("opencode"));
  REQUIRE(env.at("CLAUDE_CODE_POLISHED_DEWDROP") == std::optional<std::string>("drop"));
  REQUIRE(env.at("CLAUDE_CODE_DISABLE_CLAUDE_MDS") == std::optional<std::string>("1"));
  REQUIRE(env.at("CLAUDE_CODE_DISABLE_AUTO_MEMORY") == std::optional<std::string>("1"));
  REQUIRE(env.at("DISABLE_AUTO_COMPACT") == std::optional<std::string>("1"));
  REQUIRE(env.at("CLAUDE_CODE_ENABLE_AWAY_SUMMARY") == std::optional<std::string>("0"));
  REQUIRE(env.at("ENABLE_TOOL_SEARCH") == std::optional<std::string>("false"));
  REQUIRE(env.at("CLAUDE_CODE_DISABLE_ADVISOR_TOOL") == std::optional<std::string>("1"));
  REQUIRE(env.at("CLAUDE_CODE_DISABLE_NONSTREAMING_FALLBACK") == std::optional<std::string>("1"));
  REQUIRE(env.at("CLAUDE_CODE_DISABLE_REFUSAL_FALLBACK") == std::optional<std::string>("1"));
  REQUIRE(env.at("MAX_MCP_OUTPUT_TOKENS") == std::optional<std::string>("200000"));
  REQUIRE(env.at("CLAUDE_CODE_DISABLE_ARTIFACT") == std::optional<std::string>("1"));
  for (const char *unset : {"CLAUDE_CODE_AUTO_COMPACT_WINDOW", "CLAUDE_CODE_SIMPLE", "CLAUDE_CODE_EFFORT_LEVEL",
                            "MCP_TOOL_TIMEOUT"}) {
    REQUIRE(env.at(unset) == std::nullopt);
  }
  REQUIRE(env.size() == 16);
}

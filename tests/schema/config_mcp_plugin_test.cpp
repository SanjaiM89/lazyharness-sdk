#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/config_mcp_plugin.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::config_mcp_plugin;

namespace {

config::Entry entry(const Json &value) {
  const auto decoded = decode<config::Entry>(value);
  REQUIRE(decoded.hasValue());
  return decoded.value();
}

config::Entry directory(const std::string &path) { return entry({{"type", "directory"}, {"path", path}}); }

config::Entry document(const Json &info) { return entry({{"type", "document"}, {"info", info}}); }

Json remote(const std::string &url, const Json &timeout = nullptr) {
  Json out = {{"type", "remote"}, {"url", url}};
  if (!timeout.is_null()) out["timeout"] = timeout;
  return out;
}

Json local(const std::vector<std::string> &command, const Json &timeout = nullptr) {
  Json out = {{"type", "local"}, {"command", command}};
  if (!timeout.is_null()) out["timeout"] = timeout;
  return out;
}

}  // namespace

TEST_CASE("MCP config resolve merges global timeouts and merges them into each server",
          "[config-mcp-plugin]") {
  const std::vector<config::Entry> entries = {
      directory("/project"),
      document({{"mcp",
                 {{"timeout", {{"startup", 1000}, {"catalog", 2000}}},
                  {"servers", {{"docs", remote("https://docs.example/mcp")},
                               {"local", local({"mcp-server"})}}}}}}),
      document(Json::object()),
      document({{"mcp",
                 {{"timeout", {{"catalog", 3000}, {"execution", 4000}}},
                  {"servers",
                   {{"docs", remote("https://docs.example/mcp", {{"execution", 9000}})},
                    {"local", local({"mcp-server", "--stdio"}, {{"startup", 500}})}}}}}}),
  };

  const auto servers = resolveServers(entries);
  REQUIRE(servers.size() == 2);

  const auto &docs = std::get<mcp::RemoteConfig>(servers.at("docs"));
  CHECK(docs.url == "https://docs.example/mcp");
  REQUIRE(docs.timeout.has_value());
  CHECK(docs.timeout->startup == std::optional<int64_t>(1000));
  CHECK(docs.timeout->catalog == std::optional<int64_t>(3000));
  CHECK(docs.timeout->execution == std::optional<int64_t>(9000));

  const auto &localServer = std::get<mcp::LocalConfig>(servers.at("local"));
  CHECK(localServer.command == std::vector<std::string>{"mcp-server", "--stdio"});
  REQUIRE(localServer.timeout.has_value());
  CHECK(localServer.timeout->startup == std::optional<int64_t>(500));
  CHECK(localServer.timeout->catalog == std::optional<int64_t>(3000));
  CHECK(localServer.timeout->execution == std::optional<int64_t>(4000));
}

TEST_CASE("MCP config resolve replaces same-named servers with the last document and fills empty timeouts",
          "[config-mcp-plugin]") {
  const std::vector<config::Entry> entries = {
      document({{"mcp", {{"servers", {{"docs", remote("https://first.example/mcp", {{"startup", 1}})}}}}}}),
      document({{"mcp", {{"servers", {{"docs", remote("https://second.example/mcp")}}}}}}),
  };

  const auto servers = resolveServers(entries);
  REQUIRE(servers.size() == 1);
  const auto &docs = std::get<mcp::RemoteConfig>(servers.at("docs"));
  CHECK(docs.url == "https://second.example/mcp");
  REQUIRE(docs.timeout.has_value());
  CHECK_FALSE(docs.timeout->startup.has_value());
  CHECK_FALSE(docs.timeout->catalog.has_value());
  CHECK_FALSE(docs.timeout->execution.has_value());

  CHECK(resolveServers({}).empty());
  CHECK(resolveServers({directory("/project"), document(Json::object())}).empty());
}

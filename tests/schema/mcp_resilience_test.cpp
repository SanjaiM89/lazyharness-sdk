#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "schema/mcp_resilience.hpp"
#include "util/canonical_json.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::mcp_resilience;

TEST_CASE("caps reconnect backoff at ten seconds without limiting attempts", "[mcp-resilience]") {
  static const double delays[] = {1'000, 2'000, 4'000, 8'000, 10'000, 10'000, 10'000, 10'000};
  std::optional<Retry> retry;
  for (int index = 0; index < 8; ++index) {
    const double now = index * 100'000;
    const Retry current = nextRetry(retry, now);
    CHECK(current.retryAt - now == delays[index]);
    retry = current;
  }
  CHECK(retry->failures == 8);
}

TEST_CASE("bounds cold-start retries to six growing delays", "[mcp-resilience]") {
  std::vector<double> delays;
  auto retry = nextColdStartRetry(std::nullopt, 0);
  while (retry) {
    delays.push_back(retry->retryAt);
    retry = nextColdStartRetry(retry, 0);
  }
  CHECK(delays == std::vector<double>{2'000, 8'000, 32'000, 128'000, 512'000, 2'048'000});
}

TEST_CASE("saved MCP key hashes only listing-relevant fields", "[mcp-resilience]") {
  mcp::RemoteConfig remote;
  remote.url = "https://example.test/mcp";
  remote.headers = std::map<std::string, std::string>{{"Authorization", "Bearer x"}};
  remote.codemode = false;
  remote.timeout = mcp::TimeoutConfig{};
  remote.protocol = mcp::Protocol::auto_;
  remote.disabled = true;
  remote.pool = true;
  remote.identity = "ident_1";

  SavedKeyInput input;
  input.workspaceID = "ws_1";
  input.config = remote;
  input.credential = "cred_1";
  CHECK(savedKey(input) ==
        "mcp/tools/2285b0dbcb98dd5f8bc5a85654e317f3e74470669fd25c4a1a546d2abd677cf8");  // placeholder

  mcp::LocalConfig local;
  local.command = {"fake-mcp"};
  local.environment = std::map<std::string, std::string>{{"TOKEN", "x"}};
  local.timeout = mcp::TimeoutConfig{};
  local.protocol = mcp::Protocol::legacy;
  local.disabled = true;
  local.pool = true;
  local.cwd = "/configured/ignored";
  SavedKeyInput localInput;
  localInput.workspaceID = "ws_1";
  localInput.config = local;
  localInput.cwd = "/work";
  CHECK(savedKey(localInput) ==
        "mcp/tools/8f720210270651af704788c6cdf2c7c160a08901b9a8466708d3debc31ab719b");  // placeholder
}

TEST_CASE("saved MCP key changes with config content", "[mcp-resilience]") {
  mcp::LocalConfig local;
  local.command = {"fake-mcp"};
  SavedKeyInput base;
  base.config = local;
  const std::string initial = savedKey(base);

  auto variant = [&](auto mutate) {
    SavedKeyInput next = base;
    mutate(next);
    return savedKey(next);
  };
  CHECK(variant([](SavedKeyInput &i) { i.workspaceID = "ws"; }) != initial);
  CHECK(variant([](SavedKeyInput &i) { i.cwd = "/work"; }) != initial);
  CHECK(variant([](SavedKeyInput &i) { i.credential = "cred"; }) == initial);
  CHECK(variant([](SavedKeyInput &i) { std::get<mcp::LocalConfig>(i.config).environment =
                                           std::map<std::string, std::string>{{"A", "1"}}; }) != initial);
  CHECK(variant([](SavedKeyInput &i) { std::get<mcp::LocalConfig>(i.config).command = {"other"}; }) != initial);
  // Empty and absent environment maps are equivalent.
  CHECK(variant([](SavedKeyInput &i) { std::get<mcp::LocalConfig>(i.config).environment =
                                           std::map<std::string, std::string>{}; }) == initial);
  // Transport and enablement settings are ignored.
  CHECK(variant([](SavedKeyInput &i) {
    auto &localConfig = std::get<mcp::LocalConfig>(i.config);
    localConfig.timeout = mcp::TimeoutConfig{};
    localConfig.protocol = mcp::Protocol::legacy;
    localConfig.disabled = true;
    localConfig.pool = true;
    localConfig.codemode = false;
  }) == initial);

  mcp::RemoteConfig remote;
  remote.url = "https://example.test/mcp";
  SavedKeyInput remoteInput;
  remoteInput.config = remote;
  const std::string remoteKey = savedKey(remoteInput);
  CHECK(remoteKey != initial);
  auto remoteVariant = [&](auto mutate) {
    SavedKeyInput next = remoteInput;
    mutate(next);
    return savedKey(next);
  };
  CHECK(remoteVariant([](SavedKeyInput &i) { std::get<mcp::RemoteConfig>(i.config).codemode = false; }) != remoteKey);
  CHECK(remoteVariant([](SavedKeyInput &i) { i.credential = "cred"; }) != remoteKey);
  CHECK(remoteVariant([](SavedKeyInput &i) { std::get<mcp::RemoteConfig>(i.config).identity = "id"; }) == remoteKey);
  CHECK(remoteVariant([](SavedKeyInput &i) {
    auto &config = std::get<mcp::RemoteConfig>(i.config);
    config.oauth = mcp::OAuth(mcp::OAuthConfig{});
    config.disabled = true;
    config.pool = true;
    config.protocol = mcp::Protocol::legacy;
  }) == remoteKey);
}

TEST_CASE("saved MCP tools decode and encode round trip", "[mcp-resilience]") {
  const Json input = Json::parse(R"({
    "updated": 1234.5,
    "instructions": "saved",
    "skills": [{"name": "skill-a"}],
    "tools": [
      {
        "name": "echo",
        "title": "Echo",
        "description": "Echo text",
        "inputSchema": {"type": "object", "properties": {"text": {"type": "string"}}, "required": ["text"], "additionalProperties": false},
        "outputSchema": {"type": "object"},
        "annotations": {"readOnlyHint": true},
        "execution": {"taskSupport": "optional"},
        "_meta": {"ui": {"resourceUri": "ui://echo"}},
        "extra": "ignored"
      },
      {"name": "plain", "inputSchema": {"type": "object"}}
    ]
  })");
  const auto decoded = decodeSaved(input);
  REQUIRE(decoded.has_value());
  CHECK(decoded->updated == 1234.5);
  CHECK(decoded->instructions == std::optional<std::string>("saved"));
  CHECK(decoded->skills.size() == 1);
  REQUIRE(decoded->tools.size() == 2);
  CHECK(decoded->tools[0].name == "echo");
  CHECK(decoded->tools[0].title == std::optional<std::string>("Echo"));
  CHECK(decoded->tools[0].inputSchema.at("additionalProperties") == false);
  CHECK_FALSE(decoded->tools[1].title.has_value());

  const Json encoded = encodeSaved(*decoded);
  CHECK(encoded.at("updated") == 1234.5);
  CHECK(encoded.at("skills") == input.at("skills"));
  CHECK(encoded.at("tools").size() == 2);
  CHECK(encoded.at("tools")[0].at("_meta") == input.at("tools")[0].at("_meta"));
  CHECK_FALSE(encoded.at("tools")[0].contains("extra"));
  const auto redecoded = decodeSaved(encoded);
  REQUIRE(redecoded.has_value());
  CHECK(*redecoded == *decoded);
}

TEST_CASE("saved MCP tools default skills and reject malformed payloads", "[mcp-resilience]") {
  const auto minimal = decodeSaved(Json::parse(R"({"updated": 1, "tools": []})"));
  REQUIRE(minimal.has_value());
  CHECK(minimal->skills.empty());
  CHECK(minimal->instructions == std::nullopt);

  for (const char *bad : {
           R"(null)",
           R"([])",
           R"({"tools": []})",
           R"({"updated": "1", "tools": []})",
           R"({"updated": 1})",
           R"({"updated": 1, "tools": {}, "skills": []})",
           R"({"updated": 1, "tools": [], "instructions": 5})",
           R"({"updated": 1, "tools": [], "skills": {}})",
           R"({"updated": 1, "tools": [{"inputSchema": {"type": "object"}}]})",
           R"({"updated": 1, "tools": [{"name": "x"}]})",
           R"({"updated": 1, "tools": [{"name": "x", "inputSchema": {"type": "array"}}]})",
           R"({"updated": 1, "tools": [{"name": "x", "inputSchema": {"type": "object", "properties": []}}]})",
           R"({"updated": 1, "tools": [{"name": "x", "inputSchema": {"type": "object", "required": [1]}}]})",
           R"({"updated": 1, "tools": [{"name": 1, "inputSchema": {"type": "object"}}]})",
           R"({"updated": 1, "tools": [{"name": "x", "inputSchema": {"type": "object"}, "annotations": []}]})",
       }) {
    CHECK_FALSE(decodeSaved(Json::parse(bad)).has_value());
  }
}

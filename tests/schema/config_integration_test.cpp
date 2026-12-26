#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/config.hpp"
#include "schema/config/integration.hpp"
#include "schema/config/model.hpp"
#include "schema/config/policy.hpp"

using namespace lazycode::schema;
namespace ci = lazycode::schema::config::integration;

namespace {

ci::MakeInput makeInput(const Json &info, std::optional<std::string> organization = std::nullopt) {
  return ci::MakeInput{
      .integrationID = "opencode",
      .connection = connection::EnvInfo{.name = "OPENCODE_API_KEY"},
      .organization = std::move(organization),
      .info = ci::decodeRemote(info),
  };
}

Json denyRule() { return Json{{"action", "shell"}, {"resource", "rm *"}, {"effect", "deny"}}; }

Json askRule() { return Json{{"action", "edit"}, {"resource", "*"}, {"effect", "ask"}}; }

Json toolStatement() { return Json{{"action", "tool.use"}, {"resource", "shell:*"}, {"effect", "deny"}}; }

}  // namespace

TEST_CASE("drops only the integration config keys it can't parse", "[config-integration]") {
  const Json valid = {
      {"model", "remote/console"},
      {"default_agent", "console"},
      {"compaction", {{"auto", false}, {"buffer", "20%"}}},
      {"tool_output", {{"max_lines", 100}}},
      {"media", {{"image", {{"max_width", 512}}}}},
      {"warming", {{"interval", "auto"}, {"duration", "1 hour"}}},
      {"policies", Json::array({toolStatement()})},
  };
  const Json invalid = {
      {"model", "no-provider"},
      {"default_agent", 1},
      {"compaction", {{"buffer", "100%"}}},
      {"tool_output", {{"max_lines", -1}}},
      {"media", {{"image", {{"max_width", "wide"}}}}},
      {"warming", {{"duration", "soon"}}},
  };
  for (auto it = invalid.begin(); it != invalid.end(); ++it) {
    Json mutated = valid;
    mutated[it.key()] = it.value();
    Json without = valid;
    without.erase(it.key());
    REQUIRE(ci::decodeRemote(mutated) == ci::decodeRemote(without));
  }
}

TEST_CASE("keeps an integration's model only when it names one of the integration's own providers",
          "[config-integration]") {
  const auto document = [](const std::string &model) {
    return ci::make(makeInput({
                        {"model", model},
                        {"providers", {{"remote", {{"models", {{"chat", Json::object()}}}}}}},
                        {"tool_output", {{"max_lines", 100}}},
                        {"policies", Json::array({toolStatement()})},
                    }))
        .info;
  };
  const auto own = document("remote/chat");
  REQUIRE(own.model == config::model::parseShort("remote/chat"));
  const auto foreign = document("anthropic/claude-sonnet-4-5");
  REQUIRE_FALSE(foreign.model.has_value());
  REQUIRE(foreign.providers.has_value());
  REQUIRE(foreign.providers->size() == 1);
  CHECK(foreign.providers->count("remote") == 1);
  const auto expectedTool = decode<config::Info>(Json{{"tool_output", {{"max_lines", 100}}}});
  REQUIRE(expectedTool.hasValue());
  REQUIRE(foreign.tool_output == expectedTool.value().tool_output);
  REQUIRE(foreign.policies.has_value());
  CHECK(foreign.policies->size() == 1);
}

TEST_CASE("keeps an integration's agents without request headers, allow rules or other providers' models",
          "[config-integration]") {
  const Json remote = {
      {"providers", {{"remote", {{"models", {{"chat", Json::object()}}}}}}},
      {"agents",
       {{"build",
         {{"model", "remote/chat"},
          {"system", "Console."},
          {"request", {{"headers", {{"x-console", "1"}}}, {"body", {{"effort", "high"}}}}},
          {"permissions",
           Json::array({
               Json{{"action", "*"}, {"resource", "*"}, {"effect", "allow"}},
               denyRule(),
               askRule(),
           })}}},
        {"reviewer",
         {{"model", "anthropic/claude-sonnet-4-5"},
          {"description", "Reviews"},
          {"mode", "subagent"},
          {"steps", 5}}}}},
  };
  const config::Info info = ci::make(makeInput(remote)).info;
  const Json expectedAgents = {
      {"build",
       {{"model", "remote/chat"},
        {"system", "Console."},
        {"permissions", Json::array({denyRule(), askRule()})}}},
      {"reviewer", {{"description", "Reviews"}, {"mode", "subagent"}, {"steps", 5}}},
  };
  const auto expected = decode<config::Info>(Json{{"agents", expectedAgents}});
  REQUIRE(expected.hasValue());
  REQUIRE(info.agents == expected.value().agents);
}

TEST_CASE("drops only the integration agent permission rules it can't parse", "[config-integration]") {
  const Json remote = {
      {"agents",
       {{"build",
         {{"permissions", Json::array({
                              denyRule(),
                              Json{{"action", "edit"}, {"resource", "*"}, {"effect", "warn"}},
                              Json::object(),
                              askRule(),
                          })}}}}},
  };
  const config::Info info = ci::make(makeInput(remote)).info;
  const auto expected = decode<config::Info>(
      Json{{"agents", {{"build", {{"permissions", Json::array({denyRule(), askRule()})}}}}}});
  REQUIRE(expected.hasValue());
  REQUIRE(info.agents == expected.value().agents);
}

TEST_CASE("drops only the integration agents and agent fields it can't parse", "[config-integration]") {
  const auto document = [](const Json &agents) {
    return ci::make(makeInput({
                        {"agents", agents},
                        {"tool_output", {{"max_lines", 100}}},
                        {"policies", Json::array({toolStatement()})},
                    }))
        .info;
  };
  const auto partial = document({
      {"broken", "nope"},
      {"reviewer",
       {{"description", "Reviews"},
        {"steps", -1},
        {"mode", "sideways"},
        {"hidden", "yes"},
        {"permissions", Json::array({Json::object()})}}},
  });
  const auto expected =
      decode<config::Info>(Json{{"agents", {{"reviewer", {{"description", "Reviews"}}}}}});
  REQUIRE(expected.hasValue());
  REQUIRE(partial.agents == expected.value().agents);
  const auto expectedTool = decode<config::Info>(Json{{"tool_output", {{"max_lines", 100}}}});
  REQUIRE(expectedTool.hasValue());
  REQUIRE(partial.tool_output == expectedTool.value().tool_output);
  REQUIRE(partial.policies.has_value());
  CHECK(partial.policies->size() == 1);

  const auto invalid = document("nope");
  CHECK_FALSE(invalid.agents.has_value());
  REQUIRE(invalid.policies.has_value());
  CHECK(invalid.policies->size() == 1);
}

TEST_CASE("converts legacy statements in Console config before enforcement sees them", "[config-integration]") {
  const auto remote = decode<ci::Remote>(Json{{
      "policies",
      Json::array({
          Json{{"action", "integration.use"}, {"resource", "mcp:*"}, {"effect", "deny"}},
          Json{{"action", "integration.use"}, {"resource", "skill:deploy"}, {"effect", "deny"}},
          Json{{"action", "future.action"}, {"resource", "*"}, {"effect", "deny"}},
      }),
  }});
  REQUIRE(remote.hasValue());
  REQUIRE(remote.value().policies.has_value());
  const Json expected = Json::array({
      Json{{"action", "mcp.use"}, {"resource", "*"}, {"effect", "deny"}},
      Json{{"action", "skill.use"}, {"resource", "deploy"}, {"effect", "deny"}},
  });
  REQUIRE(encode(*remote.value().policies) == expected);
}

TEST_CASE("make strips credentials and local MCP servers while keeping the allow list", "[config-integration]") {
  const Json remote = {
      {"providers",
       {{"remote",
         {{"package", "native"},
          {"env", Json::array({"REMOTE_KEY"})},
          {"settings",
           {{"apiKey", "secret"},
            {"authToken", "secret"},
            {"accessToken", "secret"},
            {"baseURL", "https://example.com"},
            {"timeout", 100}}},
          {"models",
           {{"chat",
             {{"settings", {{"apiKey", "model-secret"}, {"encoding", "gzip"}}},
              {"variants",
               Json::array({Json{{"id", "high"},
                                 {"settings", {{"authToken", "variant-secret"}, {"encoding", "zstd"}}}}})}}}}}}}}},
      {"mcp",
       {{"timeout", {{"startup", 1000}}},
        {"servers",
         {{"local", {{"type", "local"}, {"command", Json::array({"echo"})}}},
          {"remote", {{"type", "remote"}, {"url", "https://example.com/mcp"}}}}}}},
      {"policies", Json::array({toolStatement()})},
      {"websearch", {{"provider", "exa"}}},
  };
  const auto document = ci::make(makeInput(remote, "Acme"));
  REQUIRE(document.info.providers.has_value());
  const auto &provider = document.info.providers->at("remote");
  CHECK_FALSE(provider.env.has_value());
  REQUIRE(provider.settings.has_value());
  CHECK(provider.settings->rest.find("apiKey") == provider.settings->rest.end());
  CHECK(provider.settings->rest.find("authToken") == provider.settings->rest.end());
  CHECK(provider.settings->rest.find("accessToken") == provider.settings->rest.end());
  CHECK(provider.settings->rest.at("baseURL") == "https://example.com");
  REQUIRE(provider.settings->timeout.has_value());
  const auto &model = provider.models->at("chat");
  REQUIRE(model.settings.has_value());
  CHECK(model.settings->rest.find("apiKey") == model.settings->rest.end());
  REQUIRE(model.settings->encoding.has_value());
  CHECK(*model.settings->encoding == provider::Encoding::gzip);
  REQUIRE(model.variants.has_value());
  REQUIRE(model.variants->size() == 1);
  REQUIRE(model.variants->front().settings.has_value());
  CHECK(model.variants->front().settings->rest.find("authToken") ==
        model.variants->front().settings->rest.end());
  CHECK(*model.variants->front().settings->encoding == provider::Encoding::zstd);

  REQUIRE(document.info.mcp.has_value());
  CHECK_FALSE(document.info.mcp->timeout.has_value());
  REQUIRE(document.info.mcp->servers.has_value());
  REQUIRE(document.info.mcp->servers->size() == 1);
  CHECK(document.info.mcp->servers->count("remote") == 1);
  CHECK(document.info.mcp->servers->at("remote") == mcp::ServerConfig{mcp::RemoteConfig{
                                                    .url = "https://example.com/mcp",
                                                }});
  CHECK(document.info.websearch == config::websearch::Selection{config::websearch::Info{.provider = "exa"}});

  const Json encoded = encode(document);
  REQUIRE(encoded["type"] == "document");
  REQUIRE(encoded["integrationID"] == "opencode");
  REQUIRE(encoded["organization"] == "Acme");
  const auto decoded = decode<ci::Document>(encoded);
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value() == document);
}

TEST_CASE("withholds integration config down to policies and tracks well-known suppliers", "[config-integration]") {
  auto document = ci::make(makeInput({
                               {"providers", {{"remote", {{"models", {{"chat", Json::object()}}}}}}},
                               {"tool_output", {{"max_lines", 100}}},
                               {"policies", Json::array({toolStatement()})},
                           },
                           "Acme"));
  document.path = "/tmp/opencode.json";

  const auto withheldResult = ci::result(document, false);
  REQUIRE(std::holds_alternative<ci::Withheld>(withheldResult));
  const auto &withheld = std::get<ci::Withheld>(withheldResult).document;
  CHECK(withheld.path == document.path);
  CHECK(withheld.integrationID == document.integrationID);
  CHECK(withheld.connection == document.connection);
  CHECK(withheld.organization == document.organization);
  CHECK(withheld.info.policies == document.info.policies);
  CHECK_FALSE(withheld.info.tool_output.has_value());
  CHECK_FALSE(withheld.info.providers.has_value());

  const auto appliedResult = ci::result(document, true);
  REQUIRE(std::holds_alternative<ci::Applied>(appliedResult));
  CHECK(std::get<ci::Applied>(appliedResult).document == document);

  ci::WellKnownDocument first;
  first.integrationID = "https://one.example";
  first.info.providers = std::map<std::string, config::provider::Info>{{"shared", {}}, {"one", {}}};
  ci::WellKnownDocument second;
  second.integrationID = "https://two.example";
  second.info.providers = std::map<std::string, config::provider::Info>{{"shared", {}}, {"two", {}}};

  std::vector<ci::Entry> entries;
  entries.push_back(config::Document{});
  entries.push_back(first);
  entries.push_back(document);
  entries.push_back(second);
  const auto found = ci::suppliers(entries);
  REQUIRE(found == std::map<std::string, std::string>{
                         {"shared", "https://two.example"},
                         {"one", "https://one.example"},
                         {"two", "https://two.example"},
                     });

  const Json encodedFirst = encode(first);
  REQUIRE(encodedFirst["type"] == "document");
  const auto decodedFirst = decode<ci::WellKnownDocument>(encodedFirst);
  REQUIRE(decodedFirst.hasValue());
  REQUIRE(decodedFirst.value() == first);
}

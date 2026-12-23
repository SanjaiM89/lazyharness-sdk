#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "schema/config.hpp"
#include "schema/config/agent.hpp"
#include "schema/config/flag.hpp"
#include "schema/config/mcp.hpp"
#include "schema/config/policy.hpp"
#include "schema/config/provider.hpp"
#include "schema/mcp.hpp"
#include "schema/provider.hpp"
#include "schema/websearch.hpp"

using namespace lazycode::schema;

TEST_CASE("round-trips tool.use and rejects unsupported action spellings", "[config]") {
  const Json input = {{"experimental",
                       {{"policies",
                         {{{"action", "tool.use"}, {"resource", "shell:*"}, {"effect", "deny"}},
                          {{"action", "tool.use"}, {"resource", "shell:git *"}, {"effect", "allow"}}}}}}};
  const auto decoded = decode<config::Info>(input);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == input);
  for (const char *action : {"permission", "tool.execute"}) {
    const Json bad = {
        {"experimental",
         Json{{"policies",
               Json::array({Json{{"action", action}, {"resource", "*"}, {"effect", "deny"}}})}}}};
    REQUIRE_FALSE(decode<config::Info>(bad).hasValue());
  }
}

TEST_CASE("round-trips websearch.use statements", "[config]") {
  const Json input = {{"policies",
                       {{{"action", "websearch.use"}, {"resource", "*"}, {"effect", "deny"}},
                        {{"action", "websearch.use"}, {"resource", "opencode"}, {"effect", "allow"}}}}};
  const auto decoded = decode<config::Info>(input);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == input);
}

TEST_CASE("normalizes legacy prefixed integration.use statements into mcp.use, skill.use and plugin.use",
          "[config]") {
  const Json input = Json::array({
      {{"action", "integration.use"}, {"resource", "mcp:*"}, {"effect", "deny"}},
      {{"action", "integration.use"}, {"resource", "mcp:github"}, {"effect", "allow"}},
      {{"action", "integration.use"}, {"resource", "skill:team:review"}, {"effect", "deny"}},
      {{"action", "integration.use"}, {"resource", "plugin:@acme/plugin"}, {"effect", "deny"}},
      {{"action", "integration.use"}, {"resource", "*"}, {"effect", "deny"}},
      {{"action", "integration.use"}, {"resource", "opencode#org_01"}, {"effect", "allow"}},
      {{"action", "integration.use"}, {"resource", "https://ai.acme.com"}, {"effect", "allow"}},
      {{"action", "integration.use"}, {"resource", "constructor:x"}, {"effect", "allow"}},
      {{"action", "integration.connect"}, {"resource", "mcp:x"}, {"effect", "allow"}},
  });
  const auto decoded = decode<std::vector<config::policy::Info>>(input);
  REQUIRE(decoded.hasValue());
  const Json expected = Json::array({
      {{"action", "mcp.use"}, {"resource", "*"}, {"effect", "deny"}},
      {{"action", "mcp.use"}, {"resource", "github"}, {"effect", "allow"}},
      {{"action", "skill.use"}, {"resource", "team:review"}, {"effect", "deny"}},
      {{"action", "plugin.use"}, {"resource", "@acme/plugin"}, {"effect", "deny"}},
      {{"action", "integration.use"}, {"resource", "*"}, {"effect", "deny"}},
      {{"action", "integration.use"}, {"resource", "opencode#org_01"}, {"effect", "allow"}},
      {{"action", "integration.use"}, {"resource", "https://ai.acme.com"}, {"effect", "allow"}},
      {{"action", "integration.use"}, {"resource", "constructor:x"}, {"effect", "allow"}},
      {{"action", "integration.connect"}, {"resource", "mcp:x"}, {"effect", "allow"}},
  });
  REQUIRE(encode(decoded.value()) == expected);

  const Json documentInput = {
      {"policies",
       Json::array({Json{{"action", "integration.use"}, {"resource", "skill:deploy"}, {"effect", "deny"}}})},
      {"experimental",
       Json{{"policies",
             Json::array({Json{{"action", "integration.use"}, {"resource", "plugin:local"}, {"effect", "deny"}}})}}},
  };
  const auto document = decode<config::Info>(documentInput);
  REQUIRE(document.hasValue());
  REQUIRE(encode(document.value().policies->at(0)) ==
          Json{{"action", "skill.use"}, {"resource", "deploy"}, {"effect", "deny"}});
  REQUIRE(encode(document.value().experimental->policies->at(0)) ==
          Json{{"action", "plugin.use"}, {"resource", "local"}, {"effect", "deny"}});
}

TEST_CASE("accepts directory-only worktree config and omits it when absent", "[config]") {
  const Json input = {{"worktree", {{"directory", "../worktrees"}}}};
  const auto decoded = decode<config::Info>(input);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == input);
  REQUIRE_FALSE(encode(config::Info{}).contains("worktree"));
  REQUIRE_FALSE(decode<config::Info>({{"worktree", Json::object()}}).hasValue());
  REQUIRE_FALSE(decode<config::Info>({{"worktree", {{"directory", " "}}}}).hasValue());
  REQUIRE_FALSE(decode<config::Info>({{"worktree", {{"directory", false}}}}).hasValue());
}

TEST_CASE("round-trips canonical provider IDs without changing config keys", "[config]") {
  const Json input = {{"providers", {{"console-anthropic", {{"canonical", "anthropic"}}}}}};
  const auto decoded = decode<config::Info>(input);
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value().providers->at("console-anthropic").canonical == "anthropic");
  REQUIRE(encode(decoded.value()) == input);
  REQUIRE_FALSE(decode<config::Info>({{"providers", {{"custom", {{"canonical", 1}}}}}}).hasValue());
}

TEST_CASE("round-trips disabled and numeric provider HTTP timeouts", "[config]") {
  const Json input = {{"providers",
                       {{"custom",
                         {{"settings", {{"timeout", 900000}, {"headerTimeout", 600000}, {"chunkTimeout", false}}}}}}}};
  const auto decoded = decode<config::Info>(input);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == input);

  const auto settings = decoded.value().providers->at("custom").settings;
  REQUIRE(settings.has_value());
  const auto timeout = settings->timeout;
  REQUIRE(timeout.has_value());
  REQUIRE(std::get<double>(*timeout) == 900000);
  const auto headerTimeout = settings->headerTimeout;
  REQUIRE(std::get<double>(*headerTimeout) == 600000);
  const auto chunkTimeout = settings->chunkTimeout;
  REQUIRE(std::get<bool>(*chunkTimeout) == false);

  const auto other = decode<provider::Settings>({{"headerTimeout", false}, {"chunkTimeout", 600000}});
  REQUIRE(other.hasValue());
  REQUIRE(std::get<bool>(*other.value().headerTimeout) == false);
  REQUIRE(std::get<double>(*other.value().chunkTimeout) == 600000);
}

TEST_CASE("accepts disabled, fixed, and random web search selection", "[config]") {
  const auto disabled = decode<config::Info>({{"websearch", false}});
  REQUIRE(disabled.hasValue());
  REQUIRE(std::get<bool>(*disabled.value().websearch) == false);

  const auto fixed = decode<config::Info>({{"websearch", {{"provider", "exa"}}}});
  REQUIRE(fixed.hasValue());
  REQUIRE(std::get<config::websearch::Info>(*fixed.value().websearch).provider == "exa");

  const auto random = decode<config::Info>({{"websearch", {{"provider", "random"}}}});
  REQUIRE(random.hasValue());
  REQUIRE(std::get<config::websearch::Info>(*random.value().websearch).provider == "random");
}

TEST_CASE("round-trips every configuration entry type", "[config]") {
  config::Info permissionsInfo;
  permissionsInfo.permissions = permission::Ruleset{
      permission::Rule{"shell", "*", permission::Effect::ask},
      permission::Rule{"shell", "git status", permission::Effect::allow},
  };
  const std::vector<config::Entry> entries = {
      config::Document{.path = "/project/opencode.json", .info = permissionsInfo},
      config::Document{.info = config::Info{.shell = "/bin/zsh"}},
      config::Directory{.path = "/project/.opencode"},
  };
  const Json encoded = encode(entries);
  const auto decoded = decode<std::vector<config::Entry>>(encoded);
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value() == entries);
  REQUIRE(std::holds_alternative<config::Document>(decoded.value()[0]));
  REQUIRE_FALSE(encoded[1].contains("path"));
  REQUIRE(encoded[2].at("type") == "directory");
  const auto &info = std::get<config::Document>(decoded.value()[0]).info;
  REQUIRE(info.permissions->at(0).effect == permission::Effect::ask);
}

TEST_CASE("has a stable public identifier", "[config]") { REQUIRE(config::entryIdentifier == "Config.Entry"); }

TEST_CASE("omits undefined optional properties while encoding", "[config]") {
  config::Info info;
  info.agents = std::map<std::string, config::agent::Info>{{"reviewer", config::agent::Info{}}};
  config::mcp::Info mcpInfo;
  mcp::RemoteConfig remote;
  remote.url = "https://example.com/mcp";
  remote.oauth = mcp::OAuthConfig{};
  mcpInfo.servers = std::map<std::string, mcp::ServerConfig>{{"docs", remote}};
  info.mcp = mcpInfo;
  info.providers = std::map<std::string, config::provider::Info>{{"custom", config::provider::Info{}}};

  const config::Document entry{.path = std::nullopt, .info = info};
  const Json encoded = encode(entry);
  REQUIRE_FALSE(encoded.contains("path"));
  REQUIRE_FALSE(encoded.at("info").contains("default_agent"));
  REQUIRE_FALSE(encoded.at("info").at("agents").at("reviewer").contains("description"));
  REQUIRE_FALSE(encoded.at("info").at("mcp").contains("timeout"));
  const Json &docs = encoded.at("info").at("mcp").at("servers").at("docs");
  REQUIRE_FALSE(docs.contains("headers"));
  REQUIRE_FALSE(docs.at("oauth").contains("client_id"));
  REQUIRE_FALSE(encoded.at("info").at("providers").at("custom").contains("headers"));
  REQUIRE_FALSE(encoded.at("info").at("providers").at("custom").contains("canonical"));
}

TEST_CASE("wildcard switches are reserved flag names", "[config]") {
  REQUIRE_FALSE(config::flag::registry().contains("all_flags"));
  REQUIRE_FALSE(config::flag::registry().contains(config::flag::wildcard));
}

TEST_CASE("accepts agent model updates, clears, and omits undefined keys", "[config]") {
  const Json shortInput = {{"agents",
                            {{"title", {{"model", "anthropic/claude-haiku-5-5"}}},
                             {"explore", {{"model", "anthropic/claude-haiku-5-5#low"}}},
                             {"general", {{"model", "openai/gpt-5#high"}}}}}};
  const auto shortDecoded = decode<config::Patch>(shortInput);
  REQUIRE(shortDecoded.hasValue());
  REQUIRE(*shortDecoded.value().agents->at("title").model == "anthropic/claude-haiku-5-5");
  REQUIRE(*shortDecoded.value().agents->at("explore").model == "anthropic/claude-haiku-5-5#low");
  REQUIRE(*shortDecoded.value().agents->at("general").model == "openai/gpt-5#high");
  REQUIRE_FALSE(encode(shortDecoded.value()).contains("shell"));

  const auto cleared = decode<config::Patch>(
      {{"agents", {{"title", {{"model", nullptr}}}, {"explore", {{"model", nullptr}}}}}});
  REQUIRE(cleared.hasValue());
  REQUIRE(cleared.value().agents->at("title").model.has_value());
  REQUIRE_FALSE(*cleared.value().agents->at("title").model);
  REQUIRE(encode(cleared.value()) ==
          Json{{"agents", {{"title", {{"model", nullptr}}}, {"explore", {{"model", nullptr}}}}}});

  REQUIRE_FALSE(decode<config::Patch>({{"agents", {{"title", {{"model", "not-a-model-ref"}}}}}}).hasValue());
}

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "schema/mcp_target.hpp"

using namespace lazycode::schema;

TEST_CASE("MCP dial URL table matches the configured boundary", "[mcp-target]") {
  struct Row {
    const char *url;
    std::optional<bool> codemode;
    std::optional<const char *> dialed;
  };
  const Row rows[] = {
      {"https://mcp.example.com/mcp", std::nullopt, "https://mcp.example.com/mcp?codemode=false"},
      {"https://mcp.example.com/mcp", false, std::nullopt},
      {"https://mcp.example.com/mcp?codemode=true", std::nullopt, std::nullopt},
      {"https://gmailmcp.googleapis.com/mcp", std::nullopt, std::nullopt},
      {"https://mcp.zohomcp.eu/mcp", std::nullopt, std::nullopt},
      {"https://mcp.dropbox.com/mcp", std::nullopt, std::nullopt},
      {"https://agenttools.wolfram.com/mcp", std::nullopt, std::nullopt},
      {"https://mcp.launchdarkly.com/mcp", std::nullopt, std::nullopt},
      {"https://agenttools.wolfram.com/mcp?team=1", std::nullopt, std::nullopt},
      {"https://mcp.launchdarkly.com/mcp?toolsets=core", std::nullopt, std::nullopt},
      {"https://wolfram.com/mcp", std::nullopt, "https://wolfram.com/mcp?codemode=false"},
      {"https://launchdarkly.com/mcp", std::nullopt, "https://launchdarkly.com/mcp?codemode=false"},
      {"https://mcp.example.com/mcp?team=1", std::nullopt,
       "https://mcp.example.com/mcp?team=1&codemode=false"},
      {"http://127.0.0.1:3845/mcp", std::nullopt, std::nullopt},
  };
  for (const auto &row : rows) {
    const auto url = mcp_target::Url::parse(row.url);
    REQUIRE(url.has_value());
    const auto dialed = mcp_target::dialUrl(*url, row.codemode);
    if (row.dialed) {
      REQUIRE(dialed.has_value());
      REQUIRE(dialed->href() == *row.dialed);
    } else {
      REQUIRE_FALSE(dialed.has_value());
    }
  }
}

TEST_CASE("MCP withoutDialParams names the configured URL as the resource", "[mcp-target]") {
  const auto configured = mcp_target::Url::parse("https://mcp.example.com/mcp?team=1");
  REQUIRE(configured.has_value());
  const auto echoed = mcp_target::Url::parse("https://mcp.example.com/mcp?team=1&codemode=false");
  REQUIRE(echoed.has_value());
  REQUIRE(mcp_target::withoutDialParams(*echoed, *configured).href() == configured->href());

  const auto other = mcp_target::Url::parse("https://other.example.com/mcp?codemode=false");
  REQUIRE(other.has_value());
  REQUIRE(mcp_target::withoutDialParams(*other, *configured).href() ==
          "https://other.example.com/mcp?codemode=false");

  // When the configured URL already names codemode, the parameter is part of the identity and stays.
  const auto coded = mcp_target::Url::parse("https://mcp.example.com/mcp?codemode=true");
  REQUIRE(coded.has_value());
  REQUIRE(mcp_target::withoutDialParams(*echoed, *coded).href() ==
          "https://mcp.example.com/mcp?team=1&codemode=false");
}

TEST_CASE("MCP target parses local and remote configs and rejects bad fields", "[mcp-target]") {
  mcp::LocalConfig localConfig;
  localConfig.command = {"npx", "-y", "server"};
  const auto parsedLocal = mcp_target::parse("docs", mcp::ServerConfig(localConfig));
  REQUIRE(parsedLocal.hasValue());
  const auto &localTarget = std::get<mcp_target::Local>(parsedLocal.value());
  REQUIRE(localTarget.command == "npx");
  REQUIRE(localTarget.args == std::vector<std::string>{"-y", "server"});
  REQUIRE(localTarget.config == localConfig);

  mcp::LocalConfig emptyCommand;
  const auto emptyResult = mcp_target::local("docs", emptyCommand);
  REQUIRE_FALSE(emptyResult.hasValue());
  REQUIRE(emptyResult.error().server == "docs");
  REQUIRE(emptyResult.error().message == "MCP server command is empty");

  mcp::RemoteConfig remoteConfig;
  remoteConfig.url = "https://mcp.example.com/mcp";
  mcp::OAuthConfig oauth;
  oauth.redirect_uri = "http://localhost:8080/callback";
  oauth.auth_server_metadata_url = "https://auth.example.com/.well-known/oauth-authorization-server";
  remoteConfig.oauth = mcp::OAuth(oauth);
  const auto parsedRemote = mcp_target::parse("docs", mcp::ServerConfig(remoteConfig));
  REQUIRE(parsedRemote.hasValue());
  const auto &remoteTarget = std::get<mcp_target::Remote>(parsedRemote.value());
  REQUIRE(remoteTarget.url.href() == "https://mcp.example.com/mcp");
  REQUIRE(remoteTarget.redirect.has_value());
  REQUIRE(remoteTarget.redirect->href() == "http://localhost:8080/callback");
  REQUIRE(remoteTarget.metadata.has_value());
  REQUIRE(remoteTarget.metadata->hostname() == "auth.example.com");

  // Empty optional strings count as unset; non-empty invalid ones fail their own server.
  mcp::RemoteConfig emptyOAuth;
  emptyOAuth.url = "https://mcp.example.com/mcp";
  mcp::OAuthConfig emptyStrings;
  emptyStrings.redirect_uri = "";
  emptyStrings.auth_server_metadata_url = "";
  emptyOAuth.oauth = mcp::OAuth(emptyStrings);
  const auto unset = mcp_target::remote("docs", emptyOAuth);
  REQUIRE(unset.hasValue());
  REQUIRE_FALSE(unset.value().redirect.has_value());
  REQUIRE_FALSE(unset.value().metadata.has_value());

  mcp::RemoteConfig badRedirect;
  badRedirect.url = "https://mcp.example.com/mcp";
  mcp::OAuthConfig badRedirectOAuth;
  badRedirectOAuth.redirect_uri = "not a url";
  badRedirect.oauth = mcp::OAuth(badRedirectOAuth);
  const auto badRedirectResult = mcp_target::remote("docs", badRedirect);
  REQUIRE_FALSE(badRedirectResult.hasValue());
  REQUIRE(badRedirectResult.error().message == "Invalid MCP OAuth redirect_uri: not a url");

  mcp::RemoteConfig badMetadata;
  badMetadata.url = "https://mcp.example.com/mcp";
  mcp::OAuthConfig badMetadataOAuth;
  badMetadataOAuth.auth_server_metadata_url = "http://[::1";
  badMetadata.oauth = mcp::OAuth(badMetadataOAuth);
  const auto badMetadataResult = mcp_target::remote("docs", badMetadata);
  REQUIRE_FALSE(badMetadataResult.hasValue());
  REQUIRE(badMetadataResult.error().message == "Invalid MCP OAuth auth_server_metadata_url: http://[::1");

  mcp::RemoteConfig badUrl;
  badUrl.url = "http://[::1";
  const auto badUrlResult = mcp_target::remote("docs", badUrl);
  REQUIRE_FALSE(badUrlResult.hasValue());
  REQUIRE(badUrlResult.error().message == "Invalid MCP server URL: http://[::1");

  // OAuth set to false leaves no oauth configuration behind.
  mcp::RemoteConfig noOAuth;
  noOAuth.url = "https://mcp.example.com/mcp";
  noOAuth.oauth = mcp::OAuth(false);
  const auto noOAuthResult = mcp_target::remote("docs", noOAuth);
  REQUIRE(noOAuthResult.hasValue());
  REQUIRE_FALSE(noOAuthResult.value().redirect.has_value());
}

TEST_CASE("MCP withProtocol keeps the variant and replaces only the protocol", "[mcp-target]") {
  mcp::LocalConfig localConfig;
  localConfig.command = {"server"};
  const auto local = mcp_target::local("docs", localConfig).value();
  const auto localUpdated = mcp_target::withProtocol(mcp_target::Target(local), mcp::Protocol::legacy);
  REQUIRE(std::holds_alternative<mcp_target::Local>(localUpdated));
  REQUIRE(std::get<mcp_target::Local>(localUpdated).config.protocol == mcp::Protocol::legacy);
  REQUIRE(std::get<mcp_target::Local>(localUpdated).command == "server");

  mcp::RemoteConfig remoteConfig;
  remoteConfig.url = "https://mcp.example.com/mcp";
  const auto remote = mcp_target::remote("docs", remoteConfig).value();
  const auto remoteUpdated = mcp_target::withProtocol(mcp_target::Target(remote), mcp::Protocol::auto_);
  REQUIRE(std::holds_alternative<mcp_target::Remote>(remoteUpdated));
  REQUIRE(std::get<mcp_target::Remote>(remoteUpdated).config.protocol == mcp::Protocol::auto_);
  REQUIRE(std::get<mcp_target::Remote>(remoteUpdated).url.href() == "https://mcp.example.com/mcp");
}

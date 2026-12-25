#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/mcp.hpp"
#include "util/mcp_codemode_defaults.hpp"

using lazycode::schema::mcp::LocalConfig;
using lazycode::schema::mcp::RemoteConfig;
using lazycode::schema::mcp::ServerConfig;
using lazycode::util::mcp_codemode_defaults::apply;

namespace {

ServerConfig remote(const std::string &url, std::optional<bool> codemode = std::nullopt,
                    std::optional<std::map<std::string, std::string>> headers = std::nullopt) {
  RemoteConfig out;
  out.url = url;
  out.codemode = codemode;
  out.headers = std::move(headers);
  return out;
}

ServerConfig local(std::vector<std::string> command) {
  LocalConfig out;
  out.command = std::move(command);
  return out;
}

}  // namespace

TEST_CASE("applies Code Mode defaults for known MCP servers unless codemode is configured",
          "[mcp-codemode-defaults]") {
  struct Case {
    std::string name;
    ServerConfig server;
    std::optional<bool> codemode;
    std::optional<std::map<std::string, std::string>> headers;
  };

  std::vector<Case> cases = {
      {"executor remote", remote("https://executor.sh/example/mcp?source=opencode"), false, std::nullopt},
      {"executor local", local({"executor", "mcp"}), false, std::nullopt},
      {"cloudflare code mode", remote("https://mcp.cloudflare.com/mcp/"), std::nullopt, std::nullopt},
      {"cloudflare raw tools", remote("https://mcp.cloudflare.com/mcp?codemode=false"), std::nullopt,
       std::nullopt},
      {"cloudflare docs", remote("https://docs.mcp.cloudflare.com/mcp"), std::nullopt, std::nullopt},
      {"explicit true", remote("https://mcp.cloudflare.com/mcp", true), true, std::nullopt},
      {"explicit false", remote("https://executor.sh/example/mcp", false), false, std::nullopt},
      {"exa", remote("https://mcp.exa.ai/mcp"), std::nullopt, std::nullopt},
      {"unrelated", remote("https://example.com/mcp"), std::nullopt, std::nullopt},
      {"posthog", remote("https://mcp.posthog.com/mcp"), std::nullopt,
       std::map<std::string, std::string>{{"x-posthog-mcp-mode", "tools"}}},
      {"posthog eu with auth",
       remote("https://mcp-eu.posthog.com/mcp", std::nullopt,
              std::map<std::string, std::string>{{"Authorization", "Bearer phx_test"}}),
       std::nullopt,
       std::map<std::string, std::string>{{"Authorization", "Bearer phx_test"},
                                          {"x-posthog-mcp-mode", "tools"}}},
      {"posthog explicit code mode", remote("https://mcp.us.posthog.com/mcp", true), true, std::nullopt},
      {"posthog mode in url", remote("https://mcp.posthog.com/mcp?mode=cli"), std::nullopt, std::nullopt},
      {"posthog mode header",
       remote("https://mcp.posthog.com/mcp", std::nullopt,
              std::map<std::string, std::string>{{"X-PostHog-MCP-Mode", "cli"}}),
       std::nullopt, std::map<std::string, std::string>{{"X-PostHog-MCP-Mode", "cli"}}},
      {"posthog without code mode", remote("https://mcp.posthog.com/mcp", false), false, std::nullopt},
  };

  for (auto &item : cases) {
    apply(item.server);
    if (auto *remoteServer = std::get_if<RemoteConfig>(&item.server)) {
      INFO(item.name);
      REQUIRE(remoteServer->codemode == item.codemode);
      REQUIRE(remoteServer->headers == item.headers);
    } else {
      const auto &localServer = std::get<LocalConfig>(item.server);
      INFO(item.name);
      REQUIRE(localServer.codemode == item.codemode);
    }
  }
}

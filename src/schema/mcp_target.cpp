#include "schema/mcp_target.hpp"

#include <string_view>
#include <utility>

namespace lazycode::schema::mcp_target {

namespace {

mcp_errors::InvalidConfigError invalid(const std::string &server, std::string message) {
  return mcp_errors::InvalidConfigError{server, std::move(message)};
}

bool endsWith(std::string_view value, std::string_view suffix) {
  return value.size() >= suffix.size() && value.substr(value.size() - suffix.size()) == suffix;
}

bool allHostSuffixChars(std::string_view value) {
  if (value.empty()) return false;
  for (const char c : value) {
    if ((c < 'a' || c > 'z') && c != '.') return false;
  }
  return true;
}

bool isZohoHost(std::string_view host) {
  if (host.substr(0, 8) == "zohomcp.") return allHostSuffixChars(host.substr(8));
  const size_t marker = host.find(".zohomcp.");
  if (marker == std::string_view::npos) return false;
  return allHostSuffixChars(host.substr(marker + 9));
}

bool isLoopbackIpv4(std::string_view host) {
  if (host.substr(0, 4) != "127.") return false;
  size_t groups = 1;
  size_t start = 4;
  while (start <= host.size()) {
    const size_t dot = host.find('.', start);
    const std::string_view part =
        host.substr(start, dot == std::string_view::npos ? std::string_view::npos : dot - start);
    if (part.empty()) return false;
    for (const char c : part) {
      if (c < '0' || c > '9') return false;
    }
    ++groups;
    if (dot == std::string_view::npos) break;
    start = dot + 1;
  }
  return groups == 4;
}

// These servers reject any unknown query parameter and have no Code Mode of
// their own, so adding ?codemode=false only costs a failed request before the
// retry at the configured URL.
bool rejectsUnknownQuery(const Url &url) {
  const std::string &host = url.hostname();
  // Google Workspace MCP (gmailmcp, drivemcp, calendarmcp, ...) returns 404.
  if (endsWith(host, ".googleapis.com")) return true;
  // Zoho MCP gateways (zohomcp.com, zohomcp.eu, ...) return 400.
  if (isZohoHost(host)) return true;
  // Dropbox MCP returns 429, which the configured-URL retry does not cover.
  if (host == "mcp.dropbox.com") return true;
  // Wolfram AgentTools MCP treats any query string as a separate resource and returns 401.
  if (host == "agenttools.wolfram.com") return true;
  // LaunchDarkly's hosted MCP rejects unknown query parameters with 400.
  if (host == "mcp.launchdarkly.com") return true;
  // Loopback servers run on this machine (Figma Desktop's Dev Mode MCP returns 404), so they are not hosted Code
  // Mode servers.
  return host == "localhost" || host == "[::1]" || isLoopbackIpv4(host);
}

}  // namespace

Result<Local, mcp_errors::InvalidConfigError> local(const std::string &server, const mcp::LocalConfig &config) {
  if (config.command.empty()) {
    return Result<Local, mcp_errors::InvalidConfigError>::err(invalid(server, "MCP server command is empty"));
  }
  Local out;
  out.config = config;
  out.command = config.command.front();
  out.args.assign(config.command.begin() + 1, config.command.end());
  return Result<Local, mcp_errors::InvalidConfigError>::ok(std::move(out));
}

Result<Remote, mcp_errors::InvalidConfigError> remote(const std::string &server, const mcp::RemoteConfig &config) {
  const auto url = Url::parse(config.url);
  if (!url) {
    return Result<Remote, mcp_errors::InvalidConfigError>::err(
        invalid(server, "Invalid MCP server URL: " + config.url));
  }
  const mcp::OAuthConfig *oauth = nullptr;
  if (config.oauth && std::holds_alternative<mcp::OAuthConfig>(*config.oauth)) {
    oauth = &std::get<mcp::OAuthConfig>(*config.oauth);
  }
  // An empty value counts as unset, as an unset `{env:VAR}` substitutes one.
  std::optional<Url> redirect;
  if (oauth != nullptr && oauth->redirect_uri && !oauth->redirect_uri->empty()) {
    redirect = Url::parse(*oauth->redirect_uri);
    if (!redirect) {
      return Result<Remote, mcp_errors::InvalidConfigError>::err(
          invalid(server, "Invalid MCP OAuth redirect_uri: " + *oauth->redirect_uri));
    }
  }
  std::optional<Url> metadata;
  if (oauth != nullptr && oauth->auth_server_metadata_url && !oauth->auth_server_metadata_url->empty()) {
    metadata = Url::parse(*oauth->auth_server_metadata_url);
    if (!metadata) {
      return Result<Remote, mcp_errors::InvalidConfigError>::err(
          invalid(server, "Invalid MCP OAuth auth_server_metadata_url: " + *oauth->auth_server_metadata_url));
    }
  }
  Remote out;
  out.config = config;
  out.url = *url;
  out.redirect = std::move(redirect);
  out.metadata = std::move(metadata);
  return Result<Remote, mcp_errors::InvalidConfigError>::ok(std::move(out));
}

Result<Target, mcp_errors::InvalidConfigError> parse(const std::string &server, const mcp::ServerConfig &config) {
  if (const auto *localConfig = std::get_if<mcp::LocalConfig>(&config)) {
    auto result = local(server, *localConfig);
    if (!result) return Result<Target, mcp_errors::InvalidConfigError>::err(std::move(result).error());
    return Result<Target, mcp_errors::InvalidConfigError>::ok(Target(std::move(result).value()));
  }
  auto result = remote(server, std::get<mcp::RemoteConfig>(config));
  if (!result) return Result<Target, mcp_errors::InvalidConfigError>::err(std::move(result).error());
  return Result<Target, mcp_errors::InvalidConfigError>::ok(Target(std::move(result).value()));
}

Target withProtocol(const Target &target, mcp::Protocol protocol) {
  Target out = target;
  std::visit([&](auto &entry) { entry.config.protocol = protocol; }, out);
  return out;
}

std::optional<Url> dialUrl(const Url &url, std::optional<bool> codemode) {
  if (codemode.has_value() && !*codemode) return std::nullopt;
  if (url.hasSearchParam("codemode") || rejectsUnknownQuery(url)) return std::nullopt;
  Url dialed = url;
  dialed.setSearchParam("codemode", "false");
  return dialed;
}

Url withoutDialParams(const Url &resource, const Url &configured) {
  Url result = resource;
  if (result.origin() == configured.origin() && result.pathname() == configured.pathname() &&
      !configured.hasSearchParam("codemode")) {
    result.deleteSearchParam("codemode");
  }
  return result;
}

}  // namespace lazycode::schema::mcp_target

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/mcp.hpp"
#include "schema/mcp_errors.hpp"
#include "util/result.hpp"
#include "util/url.hpp"

namespace lazycode::schema::mcp_target {

using util::Url;

struct Local {
  static constexpr std::string_view type = "local";

  mcp::LocalConfig config;
  std::string command;
  std::vector<std::string> args;

  bool operator==(const Local &) const = default;
};

struct Remote {
  static constexpr std::string_view type = "remote";

  mcp::RemoteConfig config;
  Url url;
  std::optional<Url> redirect;
  std::optional<Url> metadata;

  bool operator==(const Remote &) const = default;
};

// A server's config with the parts that must parse already parsed, so nothing
// past here meets a raw URL or command.
using Target = std::variant<Local, Remote>;

Result<Target, mcp_errors::InvalidConfigError> parse(const std::string &server, const mcp::ServerConfig &config);
Result<Local, mcp_errors::InvalidConfigError> local(const std::string &server, const mcp::LocalConfig &config);
Result<Remote, mcp_errors::InvalidConfigError> remote(const std::string &server, const mcp::RemoteConfig &config);

// Keeps each variant's config paired with its type.
Target withProtocol(const Target &target, mcp::Protocol protocol);

// Servers that bundle their own Code Mode expose raw tools when dialed with
// ?codemode=false, which is what ours wants. Returns the URL to dial with it,
// or nullopt to dial the configured URL as is. The configured URL stays the
// OAuth identity.
std::optional<Url> dialUrl(const Url &url, std::optional<bool> codemode);

// Some servers echo the ?codemode=false a connection dialed with back as their
// protected resource. Drops only that parameter, so a refresh names the same
// resource the login did.
Url withoutDialParams(const Url &resource, const Url &configured);

}  // namespace lazycode::schema::mcp_target

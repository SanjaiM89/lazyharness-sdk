#pragma once

#include <map>
#include <optional>
#include <string>

#include "schema/codec.hpp"
#include "schema/mcp.hpp"

namespace lazycode::schema::config::mcp {

using Timeout = lazycode::schema::mcp::TimeoutConfig;
using Local = lazycode::schema::mcp::LocalConfig;
using OAuth = lazycode::schema::mcp::OAuthConfig;
using Remote = lazycode::schema::mcp::RemoteConfig;
using Server = lazycode::schema::mcp::ServerConfig;
using Protocol = lazycode::schema::mcp::Protocol;

struct Info {
  std::optional<Timeout> timeout;
  std::optional<std::map<std::string, Server>> servers;

  bool operator==(const Info &) const = default;
};

}  // namespace lazycode::schema::config::mcp

namespace lazycode::schema {

template <>
struct Codec<config::mcp::Info> {
  static config::mcp::Info decode(const Json &value);
  static Json encode(const config::mcp::Info &value);
};

}  // namespace lazycode::schema

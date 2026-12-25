#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/mcp.hpp"

namespace lazycode::schema::config_mcp_v1 {

struct Local {
  std::vector<std::string> command;
  std::optional<std::string> cwd;
  std::optional<std::map<std::string, std::string>> environment;
  std::optional<bool> enabled;
  std::optional<bool> codemode;
  std::optional<int64_t> timeout;
  std::optional<mcp::Protocol> protocol;

  bool operator==(const Local &) const = default;
};

struct OAuth {
  std::optional<std::string> clientId;
  std::optional<std::string> clientSecret;
  std::optional<std::string> scope;
  std::optional<int64_t> callbackPort;
  std::optional<std::string> redirectUri;

  bool operator==(const OAuth &) const = default;
};

// Either an OAuth configuration or the literal false.
using OAuthOption = std::variant<OAuth, bool>;

struct Remote {
  std::string url;
  std::optional<bool> enabled;
  std::optional<bool> codemode;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<OAuthOption> oauth;
  std::optional<int64_t> timeout;
  std::optional<mcp::Protocol> protocol;

  bool operator==(const Remote &) const = default;
};

using Info = std::variant<Local, Remote>;

}  // namespace lazycode::schema::config_mcp_v1

namespace lazycode::schema {

template <>
struct Codec<config_mcp_v1::OAuth> {
  static config_mcp_v1::OAuth decode(const Json &value);
  static Json encode(const config_mcp_v1::OAuth &value);
};

template <>
struct Codec<config_mcp_v1::OAuthOption> {
  static config_mcp_v1::OAuthOption decode(const Json &value);
  static Json encode(const config_mcp_v1::OAuthOption &value);
};

template <>
struct Codec<config_mcp_v1::Local> {
  static config_mcp_v1::Local decode(const Json &value);
  static Json encode(const config_mcp_v1::Local &value);
};

template <>
struct Codec<config_mcp_v1::Remote> {
  static config_mcp_v1::Remote decode(const Json &value);
  static Json encode(const config_mcp_v1::Remote &value);
};

template <>
struct Codec<config_mcp_v1::Info> {
  static config_mcp_v1::Info decode(const Json &value);
  static Json encode(const config_mcp_v1::Info &value);
};

}  // namespace lazycode::schema

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::mcp {

struct TimeoutConfig {
  // Maximum time in milliseconds to establish and initialize the server.
  std::optional<int64_t> startup;
  // Maximum time in milliseconds to wait for discovery requests.
  std::optional<int64_t> catalog;
  // Maximum time in milliseconds to wait for tool and prompt execution.
  std::optional<int64_t> execution;

  bool operator==(const TimeoutConfig &) const = default;
};

enum class Protocol { legacy, auto_, revision20260728 };
std::string_view toString(Protocol value);

struct LocalConfig {
  std::vector<std::string> command;  // argv
  std::optional<std::string> cwd;
  std::optional<std::map<std::string, std::string>> environment;
  std::optional<bool> disabled;
  std::optional<bool> codemode;
  std::optional<TimeoutConfig> timeout;
  std::optional<Protocol> protocol;
  std::optional<bool> pool;

  bool operator==(const LocalConfig &) const = default;
};

struct OAuthConfig {
  std::optional<std::string> client_id;
  std::optional<std::string> client_secret;
  std::optional<std::string> scope;
  std::optional<int64_t> callback_port;
  std::optional<std::string> redirect_uri;
  std::optional<std::string> auth_server_metadata_url;

  bool operator==(const OAuthConfig &) const = default;
};

// oauth is an OAuthConfig, or the literal false.
using OAuth = std::variant<OAuthConfig, bool>;

struct RemoteConfig {
  std::string url;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<OAuth> oauth;
  std::optional<std::string> identity;
  std::optional<bool> disabled;
  std::optional<bool> codemode;
  std::optional<TimeoutConfig> timeout;
  std::optional<Protocol> protocol;
  std::optional<bool> pool;

  bool operator==(const RemoteConfig &) const = default;
};

using ServerConfig = std::variant<LocalConfig, RemoteConfig>;

enum class StatusKind { connected, pending, disabled, failed, needsAuth };
std::string_view toString(StatusKind value);

struct Status {
  StatusKind status = StatusKind::pending;
  // Only for failed and needs_auth.
  std::string error;

  bool operator==(const Status &) const = default;
};

enum class SubscriptionStatusKind { pending, active, endedUnavailable, endedTerminated, endedRejected };
std::string_view toString(SubscriptionStatusKind value);

struct SubscriptionError {
  double code = 0;
  std::string message;

  bool operator==(const SubscriptionError &) const = default;
};

struct SubscriptionStatus {
  SubscriptionStatusKind status = SubscriptionStatusKind::pending;
  // Only for the terminated and rejected endings.
  std::optional<SubscriptionError> error;

  bool operator==(const SubscriptionStatus &) const = default;
};

struct Server {
  std::string name;
  Status status;
  // Display title from the connected server's serverInfo.title.
  std::optional<std::string> title;
  // Set for remote servers registered as OAuth integrations.
  std::optional<std::string> integrationID;

  bool operator==(const Server &) const = default;
};

struct Resource {
  std::string server;
  std::string name;
  std::string uri;
  std::optional<std::string> description;
  std::optional<std::string> mimeType;

  bool operator==(const Resource &) const = default;
};

struct ResourceTemplate {
  std::string server;
  std::string name;
  std::string uriTemplate;
  std::optional<std::string> description;
  std::optional<std::string> mimeType;

  bool operator==(const ResourceTemplate &) const = default;
};

struct ResourceCatalog {
  std::vector<Resource> resources;
  std::vector<ResourceTemplate> templates;

  bool operator==(const ResourceCatalog &) const = default;
};

using Meta = std::map<std::string, Json>;

struct TextPart {
  std::string uri;
  std::string text;
  std::optional<std::string> mimeType;
  std::optional<Meta> meta;

  bool operator==(const TextPart &) const = default;
};

struct BlobPart {
  std::string uri;
  std::string blob;
  std::optional<std::string> mimeType;
  std::optional<Meta> meta;

  bool operator==(const BlobPart &) const = default;
};

using ResourceContentPart = std::variant<TextPart, BlobPart>;

struct ResourceContent {
  std::string server;
  std::string uri;
  std::vector<ResourceContentPart> contents;

  bool operator==(const ResourceContent &) const = default;
};

// The MCP Apps extension, which servers check before attaching views.
inline constexpr std::string_view appExtension = "io.modelcontextprotocol/ui";
// The type of an MCP App's view, an HTML document.
inline constexpr std::string_view appMime = "text/html;profile=mcp-app";

// A tool result as an MCP App's view receives it.
struct AppCallResult {
  bool isError = false;
  std::vector<Meta> content;
  std::optional<Json> structuredContent;
  std::optional<Meta> meta;

  bool operator==(const AppCallResult &) const = default;
};

}  // namespace lazycode::schema::mcp

namespace lazycode::schema {

template <>
struct Codec<mcp::TimeoutConfig> {
  static mcp::TimeoutConfig decode(const Json &value);
  static Json encode(const mcp::TimeoutConfig &value);
};

template <>
struct Codec<mcp::Protocol> {
  static mcp::Protocol decode(const Json &value);
  static Json encode(mcp::Protocol value);
};

template <>
struct Codec<mcp::OAuthConfig> {
  static mcp::OAuthConfig decode(const Json &value);
  static Json encode(const mcp::OAuthConfig &value);
};

template <>
struct Codec<mcp::OAuth> {
  static mcp::OAuth decode(const Json &value);
  static Json encode(const mcp::OAuth &value);
};

template <>
struct Codec<mcp::LocalConfig> {
  static mcp::LocalConfig decode(const Json &value);
  static Json encode(const mcp::LocalConfig &value);
};

template <>
struct Codec<mcp::RemoteConfig> {
  static mcp::RemoteConfig decode(const Json &value);
  static Json encode(const mcp::RemoteConfig &value);
};

template <>
struct Codec<mcp::ServerConfig> {
  static mcp::ServerConfig decode(const Json &value);
  static Json encode(const mcp::ServerConfig &value);
};

template <>
struct Codec<mcp::Status> {
  static mcp::Status decode(const Json &value);
  static Json encode(const mcp::Status &value);
};

template <>
struct Codec<mcp::SubscriptionStatus> {
  static mcp::SubscriptionStatus decode(const Json &value);
  static Json encode(const mcp::SubscriptionStatus &value);
};

template <>
struct Codec<mcp::Server> {
  static mcp::Server decode(const Json &value);
  static Json encode(const mcp::Server &value);
};

template <>
struct Codec<mcp::Resource> {
  static mcp::Resource decode(const Json &value);
  static Json encode(const mcp::Resource &value);
};

template <>
struct Codec<mcp::ResourceTemplate> {
  static mcp::ResourceTemplate decode(const Json &value);
  static Json encode(const mcp::ResourceTemplate &value);
};

template <>
struct Codec<mcp::ResourceCatalog> {
  static mcp::ResourceCatalog decode(const Json &value);
  static Json encode(const mcp::ResourceCatalog &value);
};

template <>
struct Codec<mcp::ResourceContentPart> {
  static mcp::ResourceContentPart decode(const Json &value);
  static Json encode(const mcp::ResourceContentPart &value);
};

template <>
struct Codec<mcp::ResourceContent> {
  static mcp::ResourceContent decode(const Json &value);
  static Json encode(const mcp::ResourceContent &value);
};

template <>
struct Codec<mcp::AppCallResult> {
  static mcp::AppCallResult decode(const Json &value);
  static Json encode(const mcp::AppCallResult &value);
};

}  // namespace lazycode::schema

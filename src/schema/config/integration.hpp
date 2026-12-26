#pragma once

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/config.hpp"
#include "schema/connection.hpp"
#include "schema/integration_id.hpp"

namespace lazycode::schema::config::integration {

using IntegrationID = integration_id::IntegrationID;

// The allow-listed keys of a remote config. Only these keys are read before
// decoding, so a newer remote source's other keys, valid or not, can never
// reject the document. It is an allow-list so keys that run programs or loosen
// permissions on this machine stay out.
struct Remote {
  std::optional<std::map<std::string, provider::Info>> providers;
  // The default model, named by a key of providers and that provider's models.
  std::optional<model::Selection> model;
  std::optional<std::string> default_agent;
  std::optional<compaction::Info> compaction;
  std::optional<tool_output::Info> tool_output;
  std::optional<media::Info> media;
  std::optional<warming::Warming> warming;
  // Built-in agent overrides and the workspace's own agents. An agent this
  // version can't parse drops only that agent.
  std::optional<std::map<std::string, agent::Info>> agents;
  std::optional<mcp::Info> mcp;
  std::optional<std::vector<policy::Info>> policies;
  std::optional<websearch::Selection> websearch;

  bool operator==(const Remote &) const = default;
};

// A config document delivered by an integration connection. Config loads it
// right after managed policies, so user and project config override its
// settings while its policies outrank theirs. Its providers authenticate with,
// and only exist for, that connection, under the keys it gives them.
struct Document {
  std::optional<std::string> path;
  Info info;
  IntegrationID integrationID;
  connection::Info connection;
  // Organization behind the connection, named in denials by the document's
  // policies.
  std::optional<std::string> organization;

  bool operator==(const Document &) const = default;
};

// A config document a well-known origin delivers. integrationID is the origin,
// so integration.use decides the providers it defines by the origin rather
// than by provider ID.
struct WellKnownDocument {
  std::optional<std::string> path;
  Info info;
  IntegrationID integrationID;

  bool operator==(const WellKnownDocument &) const = default;
};

struct Applied {
  Document document;

  bool operator==(const Applied &) const = default;
};

struct Withheld {
  Document document;

  bool operator==(const Withheld &) const = default;
};

struct Cleared {
  bool operator==(const Cleared &) const = default;
};

using IntegrationResult = std::variant<Applied, Withheld, Cleared>;

// A config entry including integration-delivered documents.
using Entry = std::variant<config::Document, config::Directory, Document, WellKnownDocument>;

// Decodes the allow-listed keys of a remote config. Fields the upstream schema
// marks lenient drop only their own key; malformed allow-listed non-lenient
// fields and malformed policy statements throw DecodeFailure.
Remote decodeRemote(const Json &value);

// Returns the policy decision alongside the effective document, even when
// withholding changes no fields.
IntegrationResult result(const Document &document, bool allowed);

// The integration whose delivered document last defines each provider.
std::map<std::string, std::string> suppliers(const std::vector<Entry> &entries);

struct MakeInput {
  IntegrationID integrationID;
  connection::Info connection;
  std::optional<std::string> organization;
  Remote info;
};

// Builds an integration document from the allow-listed keys of a remote
// config. A remote source can never load plugins, run commands, loosen
// permissions, or change any other local behavior through config: provider
// credentials/env are stripped, models must belong to the document's own
// providers, agent allow rules are removed, and only remote MCP servers are
// kept.
Document make(const MakeInput &input);

}  // namespace lazycode::schema::config::integration

namespace lazycode::schema {

template <>
struct Codec<config::integration::Remote> {
  static config::integration::Remote decode(const Json &value);
  static Json encode(const config::integration::Remote &value);
};

template <>
struct Codec<config::integration::Document> {
  static config::integration::Document decode(const Json &value);
  static Json encode(const config::integration::Document &value);
};

template <>
struct Codec<config::integration::WellKnownDocument> {
  static config::integration::WellKnownDocument decode(const Json &value);
  static Json encode(const config::integration::WellKnownDocument &value);
};

}  // namespace lazycode::schema

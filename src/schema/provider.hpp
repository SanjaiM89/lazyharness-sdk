#pragma once

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"
#include "schema/model_compatibility.hpp"

namespace lazycode::schema::provider {

using ID = std::string;
namespace ids {
inline constexpr std::string_view opencode = "opencode";
inline constexpr std::string_view anthropic = "anthropic";
inline constexpr std::string_view openai = "openai";
inline constexpr std::string_view google = "google";
inline constexpr std::string_view googleVertex = "google-vertex";
inline constexpr std::string_view githubCopilot = "github-copilot";
inline constexpr std::string_view claudeAgent = "claude-agent";
inline constexpr std::string_view amazonBedrock = "amazon-bedrock";
inline constexpr std::string_view azure = "azure";
inline constexpr std::string_view openrouter = "openrouter";
inline constexpr std::string_view mistral = "mistral";
inline constexpr std::string_view gitlab = "gitlab";
}  // namespace ids

using Package = std::string;

enum class Activation { auto_, enabled, disabled };
std::string_view toString(Activation value);
std::optional<Activation> activationFromString(std::string_view value);

enum class Compaction { summary, native };
std::string_view toString(Compaction value);

enum class Transport { http, websocket };
std::string_view toString(Transport value);

enum class Encoding { zstd, gzip, none };
std::string_view toString(Encoding value);

struct CacheWarmingSettings {
  std::optional<std::string> interval;  // "auto" or a duration
  std::optional<std::string> duration;

  bool operator==(const CacheWarmingSettings &) const = default;
};

// Schema.Boolean or the settings struct.
using CacheWarming = std::variant<bool, CacheWarmingSettings>;

struct Cache {
  std::optional<std::string> ttl;  // e.g. "5m"
  std::optional<CacheWarming> warming;

  bool operator==(const Cache &) const = default;
};

struct Tls {
  std::string cert;
  std::string key;
  std::optional<std::string> passphrase;

  bool operator==(const Tls &) const = default;
};

// Schema.Finite or the literal false.
using Timeout = std::variant<double, bool>;

struct Settings {
  std::optional<Timeout> timeout;
  std::optional<Timeout> headerTimeout;
  std::optional<Timeout> chunkTimeout;
  std::optional<Compaction> compaction;
  std::optional<Cache> cache;
  std::optional<Transport> transport;
  std::optional<Encoding> encoding;
  std::optional<Tls> tls;
  // Provider packages may define arbitrary options.
  std::map<std::string, Json> rest;

  bool operator==(const Settings &) const = default;
};

struct Overlays {
  std::optional<Settings> settings;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<std::map<std::string, Json>> body;
};

struct Request {
  Settings settings;
  std::map<std::string, std::string> headers;
  std::map<std::string, Json> body;

  bool operator==(const Request &) const = default;
};

struct Info {
  ID id;
  std::optional<ID> canonical;
  std::optional<std::string> integrationID;
  std::string name;
  Activation activation = Activation::auto_;
  Package package;
  std::optional<model_compatibility::ProviderCompatibility> compatibility;
  std::optional<Settings> settings;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<std::map<std::string, Json>> body;
  struct Experimental {
    std::optional<std::string> identity;
  };
  std::optional<Experimental> experimental;

  bool operator==(const Info &) const = default;
};

Info empty(const ID &id);

namespace events {

const event::Definition &Updated();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::provider

namespace lazycode::schema {

template <>
struct Codec<provider::Activation> {
  static provider::Activation decode(const Json &value);
  static Json encode(provider::Activation value);
};

template <>
struct Codec<provider::Compaction> {
  static provider::Compaction decode(const Json &value);
  static Json encode(provider::Compaction value);
};

template <>
struct Codec<provider::Transport> {
  static provider::Transport decode(const Json &value);
  static Json encode(provider::Transport value);
};

template <>
struct Codec<provider::Encoding> {
  static provider::Encoding decode(const Json &value);
  static Json encode(provider::Encoding value);
};

template <>
struct Codec<provider::CacheWarming> {
  static provider::CacheWarming decode(const Json &value);
  static Json encode(const provider::CacheWarming &value);
};

template <>
struct Codec<provider::Cache> {
  static provider::Cache decode(const Json &value);
  static Json encode(const provider::Cache &value);
};

template <>
struct Codec<provider::Timeout> {
  static provider::Timeout decode(const Json &value);
  static Json encode(const provider::Timeout &value);
};

template <>
struct Codec<provider::Tls> {
  static provider::Tls decode(const Json &value);
  static Json encode(const provider::Tls &value);
};

template <>
struct Codec<provider::Settings> {
  static provider::Settings decode(const Json &value);
  static Json encode(const provider::Settings &value);
};

template <>
struct Codec<provider::Request> {
  static provider::Request decode(const Json &value);
  static Json encode(const provider::Request &value);
};

template <>
struct Codec<provider::Info> {
  static provider::Info decode(const Json &value);
  static Json encode(const provider::Info &value);
};

}  // namespace lazycode::schema

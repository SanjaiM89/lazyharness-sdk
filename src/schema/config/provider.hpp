#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/model.hpp"
#include "schema/model_compatibility.hpp"
#include "schema/money.hpp"
#include "schema/provider.hpp"
#include "schema/tool.hpp"

namespace lazycode::schema::config::provider {

using Settings = lazycode::schema::provider::Settings;
using ModelSettings = lazycode::schema::model::Settings;

struct Request {
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<std::map<std::string, Json>> body;

  bool operator==(const Request &) const = default;
};

struct Overlays {
  std::optional<Settings> settings;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<std::map<std::string, Json>> body;

  bool operator==(const Overlays &) const = default;
};

struct ModelOverlays {
  std::optional<ModelSettings> settings;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<std::map<std::string, Json>> body;

  bool operator==(const ModelOverlays &) const = default;
};

struct Cache {
  std::optional<money::USDPerMillionTokens> read;
  std::optional<money::USDPerMillionTokens> write;

  bool operator==(const Cache &) const = default;
};

struct CostTier {
  int64_t size = 0;

  bool operator==(const CostTier &) const = default;
};

struct Cost {
  std::optional<CostTier> tier;
  money::USDPerMillionTokens input = 0;
  money::USDPerMillionTokens output = 0;
  std::optional<Cache> cache;

  bool operator==(const Cost &) const = default;
};

struct Limit {
  std::optional<int64_t> context;
  std::optional<int64_t> input;
  std::optional<int64_t> output;

  bool operator==(const Limit &) const = default;
};

struct ReasoningNotSupported {
  bool operator==(const ReasoningNotSupported &) const = default;
};

struct ReasoningSupported {
  std::optional<bool> toggle;
  std::optional<std::vector<std::string>> effort;
  struct Budget {
    std::optional<int64_t> min;
    std::optional<int64_t> max;

    bool operator==(const Budget &) const = default;
  };
  std::optional<Budget> budget;

  bool operator==(const ReasoningSupported &) const = default;
};

using Reasoning = std::variant<ReasoningNotSupported, ReasoningSupported>;

enum class DiscoveryFormat { openai, openrouter, litellm };
std::string_view toString(DiscoveryFormat value);

struct Discovery {
  DiscoveryFormat format = DiscoveryFormat::openai;
  std::optional<std::string> path;

  bool operator==(const Discovery &) const = default;
};

// Partial capabilities: unset fields fall back to the base model's
// capabilities, then the defaults.
struct Capabilities {
  std::optional<bool> tools;
  std::optional<std::vector<tool::FreeformFormat>> freeform;
  std::optional<std::vector<std::string>> input;
  std::optional<std::vector<std::string>> output;
  std::optional<bool> temperature;
  std::optional<Reasoning> reasoning;

  bool operator==(const Capabilities &) const = default;
};

struct VariantSettings {
  std::optional<lazycode::schema::provider::Compaction> compaction;
  std::optional<lazycode::schema::provider::Encoding> encoding;
  std::map<std::string, Json> rest;

  bool operator==(const VariantSettings &) const = default;
};

struct VariantConfig {
  lazycode::schema::model::VariantID id;
  std::optional<VariantSettings> settings;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<std::map<std::string, Json>> body;

  bool operator==(const VariantConfig &) const = default;
};

struct ModelConfig {
  std::optional<lazycode::schema::model::ID> modelID;
  std::optional<lazycode::schema::model::Type> type;
  std::optional<lazycode::schema::model::Family> family;
  std::optional<std::string> name;
  std::optional<std::string> releaseDate;
  std::optional<model_compatibility::Compatibility> compatibility;
  std::optional<std::string> package;
  std::optional<lazycode::schema::model::Realtime> realtime;
  std::optional<ModelSettings> settings;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<std::map<std::string, Json>> body;
  std::optional<Capabilities> capabilities;
  std::optional<std::vector<VariantConfig>> variants;
  std::optional<std::variant<Cost, std::vector<Cost>>> cost;
  std::optional<bool> disabled;
  std::optional<Limit> limit;

  bool operator==(const ModelConfig &) const = default;
};

struct Info {
  std::optional<lazycode::schema::provider::ID> canonical;
  std::optional<std::string> name;
  std::optional<std::vector<std::string>> env;
  std::optional<std::string> package;
  std::optional<model_compatibility::ProviderCompatibility> compatibility;
  std::optional<Settings> settings;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<std::map<std::string, Json>> body;
  std::optional<std::string> identity;
  std::optional<Discovery> discovery;
  std::optional<std::map<std::string, ModelConfig>> models;

  bool operator==(const Info &) const = default;
};

}  // namespace lazycode::schema::config::provider

namespace lazycode::schema {

template <>
struct Codec<config::provider::Request> {
  static config::provider::Request decode(const Json &value);
  static Json encode(const config::provider::Request &value);
};

template <>
struct Codec<config::provider::Cache> {
  static config::provider::Cache decode(const Json &value);
  static Json encode(const config::provider::Cache &value);
};

template <>
struct Codec<config::provider::Cost> {
  static config::provider::Cost decode(const Json &value);
  static Json encode(const config::provider::Cost &value);
};

template <>
struct Codec<config::provider::Limit> {
  static config::provider::Limit decode(const Json &value);
  static Json encode(const config::provider::Limit &value);
};

template <>
struct Codec<config::provider::Reasoning> {
  static config::provider::Reasoning decode(const Json &value);
  static Json encode(const config::provider::Reasoning &value);
};

template <>
struct Codec<config::provider::DiscoveryFormat> {
  static config::provider::DiscoveryFormat decode(const Json &value);
  static Json encode(config::provider::DiscoveryFormat value);
};

template <>
struct Codec<config::provider::Discovery> {
  static config::provider::Discovery decode(const Json &value);
  static Json encode(const config::provider::Discovery &value);
};

template <>
struct Codec<config::provider::Capabilities> {
  static config::provider::Capabilities decode(const Json &value);
  static Json encode(const config::provider::Capabilities &value);
};

template <>
struct Codec<config::provider::VariantSettings> {
  static config::provider::VariantSettings decode(const Json &value);
  static Json encode(const config::provider::VariantSettings &value);
};

template <>
struct Codec<config::provider::VariantConfig> {
  static config::provider::VariantConfig decode(const Json &value);
  static Json encode(const config::provider::VariantConfig &value);
};

template <>
struct Codec<config::provider::ModelConfig> {
  static config::provider::ModelConfig decode(const Json &value);
  static Json encode(const config::provider::ModelConfig &value);
};

template <>
struct Codec<config::provider::Info> {
  static config::provider::Info decode(const Json &value);
  static Json encode(const config::provider::Info &value);
};

}  // namespace lazycode::schema

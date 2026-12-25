#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"
#include "schema/model_compatibility.hpp"
#include "schema/money.hpp"
#include "schema/provider.hpp"
#include "schema/tool.hpp"

namespace lazycode::schema::model {

using ID = std::string;
using VariantID = std::string;
using Family = std::string;

// Open-ended model type; only chat models are offered for sessions.
using Type = std::string;

struct Ref {
  ID id;
  std::string providerID;
  std::optional<VariantID> variant;

  bool operator==(const Ref &) const = default;
};

// Throws std::invalid_argument on a malformed reference.
Ref parseRef(const std::string &input);

// Lenient split used by Model.parse: the first slash separates provider and
// model; no slash yields an empty model id.
struct Parsed {
  std::string providerID;
  ID modelID;

  bool operator==(const Parsed &) const = default;
};

Parsed parse(const std::string &input);

struct Settings {
  std::optional<provider::Compaction> compaction;
  std::optional<provider::Cache> cache;
  std::optional<provider::Encoding> encoding;
  std::map<std::string, Json> rest;

  bool operator==(const Settings &) const = default;
};

struct VariantSettings {
  std::optional<provider::Compaction> compaction;
  std::optional<provider::Encoding> encoding;
  std::map<std::string, Json> rest;

  bool operator==(const VariantSettings &) const = default;
};

struct Overlays {
  std::optional<Settings> settings;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<std::map<std::string, Json>> body;
};

struct Capabilities {
  bool tools = true;
  std::optional<std::vector<tool::FreeformFormat>> freeform;
  std::vector<std::string> input;
  std::vector<std::string> output;
  std::optional<bool> temperature;

  static Capabilities defaults() { return {true, std::nullopt, {"text", "image"}, {"text"}, std::nullopt}; }

  bool operator==(const Capabilities &) const = default;
};

struct CostTier {
  int64_t size = 0;

  bool operator==(const CostTier &) const = default;
};

struct CostCache {
  money::USDPerMillionTokens read = 0;
  money::USDPerMillionTokens write = 0;

  bool operator==(const CostCache &) const = default;
};

struct Cost {
  std::optional<CostTier> tier;
  money::USDPerMillionTokens input = 0;
  money::USDPerMillionTokens output = 0;
  CostCache cache;

  bool operator==(const Cost &) const = default;
};

enum class RealtimeAuth { ephemeral, none, direct };
std::string_view toString(RealtimeAuth value);

enum class RealtimeTransport { webrtc, websocket };
std::string_view toString(RealtimeTransport value);

struct Realtime {
  std::string protocol;
  std::optional<std::vector<RealtimeTransport>> transports;
  std::optional<RealtimeAuth> auth;

  bool operator==(const Realtime &) const = default;
};

struct Variant {
  VariantID id;
  std::optional<VariantSettings> settings;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<std::map<std::string, Json>> body;

  bool operator==(const Variant &) const = default;
};

struct Speed {
  ID base;
  std::string id;
  bool faster = false;

  bool operator==(const Speed &) const = default;
};

struct Promotion {
  double factor = 0;
  std::string until;

  bool operator==(const Promotion &) const = default;
};

struct Info {
  ID id;
  ID modelID;
  std::string providerID;
  std::optional<std::string> canonical;
  std::optional<Type> type;
  std::optional<Family> family;
  std::string name;
  std::optional<model_compatibility::Compatibility> compatibility;
  std::optional<provider::Package> package;
  std::optional<Realtime> realtime;
  std::optional<Settings> settings;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<std::map<std::string, Json>> body;
  Capabilities capabilities;
  std::vector<Variant> variants;
  struct Experimental {
    std::optional<Speed> speed;
    std::optional<Promotion> promotion;
    std::optional<VariantID> defaultVariant;
  };
  std::optional<Experimental> experimental;
  struct Time {
    double released = 0;
  } time;
  std::vector<Cost> cost;
  std::string status;  // alpha | beta | deprecated | active
  bool enabled = true;
  struct Limit {
    int64_t context = 0;
    std::optional<int64_t> input;
    int64_t output = 0;
  } limit;

  bool operator==(const Info &) const = default;
};

Info defaultInfo(std::string_view providerID, const ID &id);

namespace events {

const event::Definition &Updated();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::model

namespace lazycode::schema {

template <>
struct Codec<model::Ref> {
  static model::Ref decode(const Json &value);
  static Json encode(const model::Ref &value);
};

template <>
struct Codec<model::Settings> {
  static model::Settings decode(const Json &value);
  static Json encode(const model::Settings &value);
};

template <>
struct Codec<model::VariantSettings> {
  static model::VariantSettings decode(const Json &value);
  static Json encode(const model::VariantSettings &value);
};

template <>
struct Codec<model::Capabilities> {
  static model::Capabilities decode(const Json &value);
  static Json encode(const model::Capabilities &value);
};

template <>
struct Codec<model::Cost> {
  static model::Cost decode(const Json &value);
  static Json encode(const model::Cost &value);
};

template <>
struct Codec<model::RealtimeAuth> {
  static model::RealtimeAuth decode(const Json &value);
  static Json encode(model::RealtimeAuth value);
};

template <>
struct Codec<model::RealtimeTransport> {
  static model::RealtimeTransport decode(const Json &value);
  static Json encode(model::RealtimeTransport value);
};

template <>
struct Codec<model::Realtime> {
  static model::Realtime decode(const Json &value);
  static Json encode(const model::Realtime &value);
};

template <>
struct Codec<model::Variant> {
  static model::Variant decode(const Json &value);
  static Json encode(const model::Variant &value);
};

template <>
struct Codec<model::Speed> {
  static model::Speed decode(const Json &value);
  static Json encode(const model::Speed &value);
};

template <>
struct Codec<model::Promotion> {
  static model::Promotion decode(const Json &value);
  static Json encode(const model::Promotion &value);
};

template <>
struct Codec<model::Info> {
  static model::Info decode(const Json &value);
  static Json encode(const model::Info &value);
};

}  // namespace lazycode::schema

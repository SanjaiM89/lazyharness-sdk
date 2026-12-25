#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::config_provider_v1 {

enum class ModelStatus { alpha, beta, deprecated, active };
std::string_view toString(ModelStatus value);
std::optional<ModelStatus> modelStatusFromString(std::string_view value);

enum class Modality { text, audio, image, video, pdf };
std::string_view toString(Modality value);
std::optional<Modality> modalityFromString(std::string_view value);

struct InterleavedField {
  std::string field;

  bool operator==(const InterleavedField &) const = default;
};

using Interleaved = std::variant<bool, std::string, InterleavedField>;

struct Over200k {
  double input = 0;
  double output = 0;
  std::optional<double> cache_read;
  std::optional<double> cache_write;

  bool operator==(const Over200k &) const = default;
};

struct Cost {
  double input = 0;
  double output = 0;
  std::optional<double> cache_read;
  std::optional<double> cache_write;
  std::optional<Over200k> context_over_200k;

  bool operator==(const Cost &) const = default;
};

struct Limit {
  std::optional<double> context;
  std::optional<double> input;
  std::optional<double> output;

  bool operator==(const Limit &) const = default;
};

struct Modalities {
  std::optional<std::vector<Modality>> input;
  std::optional<std::vector<Modality>> output;

  bool operator==(const Modalities &) const = default;
};

struct Provider {
  std::optional<std::string> npm;
  std::optional<std::string> api;

  bool operator==(const Provider &) const = default;
};

struct Variant {
  std::optional<bool> disabled;
  std::map<std::string, Json> rest;

  bool operator==(const Variant &) const = default;
};

struct Model {
  std::optional<std::string> id;
  std::optional<std::string> name;
  std::optional<std::string> family;
  std::optional<std::string> release_date;
  std::optional<bool> attachment;
  std::optional<bool> reasoning;
  std::optional<bool> temperature;
  std::optional<bool> tool_call;
  std::optional<Interleaved> interleaved;
  std::optional<Cost> cost;
  std::optional<Limit> limit;
  std::optional<Modalities> modalities;
  std::optional<bool> experimental;
  std::optional<ModelStatus> status;
  std::optional<Provider> provider;
  std::optional<std::map<std::string, Json>> options;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<std::map<std::string, Variant>> variants;

  bool operator==(const Model &) const = default;
};

// A positive integer, or false to disable the timeout.
using TimeoutOption = std::variant<int64_t, bool>;

struct Options {
  std::optional<std::string> apiKey;
  std::optional<std::string> baseURL;
  std::optional<std::string> enterpriseUrl;
  std::optional<bool> setCacheKey;
  std::optional<TimeoutOption> timeout;
  std::optional<TimeoutOption> headerTimeout;
  std::optional<int64_t> chunkTimeout;
  std::map<std::string, Json> rest;

  bool operator==(const Options &) const = default;
};

struct Info {
  std::optional<std::string> api;
  std::optional<std::string> name;
  std::optional<std::vector<std::string>> env;
  std::optional<std::string> id;
  std::optional<std::string> npm;
  std::optional<std::vector<std::string>> whitelist;
  std::optional<std::vector<std::string>> blacklist;
  std::optional<Options> options;
  std::optional<std::map<std::string, Model>> models;

  bool operator==(const Info &) const = default;
};

}  // namespace lazycode::schema::config_provider_v1

namespace lazycode::schema {

template <>
struct Codec<config_provider_v1::ModelStatus> {
  static config_provider_v1::ModelStatus decode(const Json &value);
  static Json encode(config_provider_v1::ModelStatus value);
};

template <>
struct Codec<config_provider_v1::Modality> {
  static config_provider_v1::Modality decode(const Json &value);
  static Json encode(config_provider_v1::Modality value);
};

template <>
struct Codec<config_provider_v1::Interleaved> {
  static config_provider_v1::Interleaved decode(const Json &value);
  static Json encode(const config_provider_v1::Interleaved &value);
};

template <>
struct Codec<config_provider_v1::Over200k> {
  static config_provider_v1::Over200k decode(const Json &value);
  static Json encode(const config_provider_v1::Over200k &value);
};

template <>
struct Codec<config_provider_v1::Cost> {
  static config_provider_v1::Cost decode(const Json &value);
  static Json encode(const config_provider_v1::Cost &value);
};

template <>
struct Codec<config_provider_v1::Limit> {
  static config_provider_v1::Limit decode(const Json &value);
  static Json encode(const config_provider_v1::Limit &value);
};

template <>
struct Codec<config_provider_v1::Modalities> {
  static config_provider_v1::Modalities decode(const Json &value);
  static Json encode(const config_provider_v1::Modalities &value);
};

template <>
struct Codec<config_provider_v1::Provider> {
  static config_provider_v1::Provider decode(const Json &value);
  static Json encode(const config_provider_v1::Provider &value);
};

template <>
struct Codec<config_provider_v1::Variant> {
  static config_provider_v1::Variant decode(const Json &value);
  static Json encode(const config_provider_v1::Variant &value);
};

template <>
struct Codec<config_provider_v1::Model> {
  static config_provider_v1::Model decode(const Json &value);
  static Json encode(const config_provider_v1::Model &value);
};

template <>
struct Codec<config_provider_v1::TimeoutOption> {
  static config_provider_v1::TimeoutOption decode(const Json &value);
  static Json encode(const config_provider_v1::TimeoutOption &value);
};

template <>
struct Codec<config_provider_v1::Options> {
  static config_provider_v1::Options decode(const Json &value);
  static Json encode(const config_provider_v1::Options &value);
};

template <>
struct Codec<config_provider_v1::Info> {
  static config_provider_v1::Info decode(const Json &value);
  static Json encode(const config_provider_v1::Info &value);
};

}  // namespace lazycode::schema

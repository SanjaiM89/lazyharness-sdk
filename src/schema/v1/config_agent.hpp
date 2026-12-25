#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "schema/agent.hpp"
#include "schema/codec.hpp"
#include "schema/v1/config_permission.hpp"

namespace lazycode::schema::config_agent_v1 {

using OrderedJson = nlohmann::ordered_json;

struct Info {
  std::optional<std::string> model;
  std::optional<std::string> variant;
  std::optional<double> temperature;
  std::optional<double> top_p;
  std::optional<std::string> prompt;
  std::optional<std::vector<std::pair<std::string, bool>>> tools;
  std::optional<bool> disable;
  std::optional<std::string> description;
  std::optional<agent::Mode> mode;
  std::optional<bool> hidden;
  // Always present after normalization; unknown legacy keys are folded in.
  std::optional<std::map<std::string, Json>> options;
  std::optional<std::string> color;
  std::optional<int64_t> steps;
  std::optional<int64_t> maxSteps;
  std::optional<config_permission_v1::Info> permission;
  // Fields outside the schema, including "name", retained like StructWithRest.
  std::map<std::string, Json> rest;

  bool operator==(const Info &) const = default;
};

bool isValidColor(std::string_view value);

// Decoding normalizes the legacy agent: unknown keys fold into options, tools
// convert to permission rules while preserving source order, and maxSteps
// falls back to steps.
Info decode(const OrderedJson &value);
Info decode(const Json &value);
Json encode(const Info &value);

}  // namespace lazycode::schema::config_agent_v1

namespace lazycode::schema {

template <>
struct Codec<config_agent_v1::Info> {
  static config_agent_v1::Info decode(const Json &value);
  static Json encode(const config_agent_v1::Info &value);
};

}  // namespace lazycode::schema

#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "schema/codec.hpp"

namespace lazycode::schema::rpc {

// Schemas travel as opaque descriptors here; concrete callers supply their
// own types.
using ValueSchema = Json;

using ErrorMap = std::map<std::string, ValueSchema>;

struct Method {
  ValueSchema input;
  ValueSchema output;
  std::optional<ErrorMap> errors;

  bool operator==(const Method &) const = default;
};

struct EventDefinition {
  ValueSchema schema;

  bool operator==(const EventDefinition &) const = default;
};

struct Definition {
  std::string id;
  std::map<std::string, Method> methods;
  std::map<std::string, EventDefinition> events;

  bool operator==(const Definition &) const = default;
};

// The error names the transport itself uses; handler error maps may not.
inline constexpr std::array<std::string_view, 5> systemErrors = {
    "rpc.unavailable", "rpc.method_not_found", "rpc.invalid_input", "rpc.invalid_output", "rpc.internal",
};

// Throws std::invalid_argument when a method error name starts with "rpc.".
Definition define(Definition definition);

struct Failure {
  std::string type;
  std::string message;
  std::optional<Json> data;

  bool operator==(const Failure &) const = default;
};

}  // namespace lazycode::schema::rpc

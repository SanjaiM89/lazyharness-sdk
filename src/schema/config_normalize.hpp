#pragma once

#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "schema/codec.hpp"

namespace lazycode::schema::config_normalize {

using OrderedJson = nlohmann::ordered_json;

enum class DiagnosticKind { conflict, invalid, removed, unsupported };
std::string_view toString(DiagnosticKind value);

struct Diagnostic {
  DiagnosticKind kind = DiagnosticKind::invalid;
  std::vector<std::string> path;
  std::string message;

  bool operator==(const Diagnostic &) const = default;
};

struct Outcome {
  bool normalized = false;
  OrderedJson encoded = OrderedJson::object();
  std::vector<Diagnostic> diagnostics;
};

Outcome normalize(const OrderedJson &input);
Outcome normalize(const Json &input);

}  // namespace lazycode::schema::config_normalize
